#define _POSIX_C_SOURCE 200809L

#include "av_messages.h"
#include "av_protocol.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pty.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    int master_fd;
    uint8_t tx_sequence;
    av_telemetry_t telemetry;
} simulator_t;

static volatile sig_atomic_t stop_requested = 0;

static void handle_signal(int signal_number)
{
    (void)signal_number;
    stop_requested = 1;
}

static uint64_t monotonic_ms(void)
{
    struct timespec now;
    if(clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        return 0u;
    }
    return (uint64_t)now.tv_sec * 1000u
        + (uint64_t)now.tv_nsec / 1000000u;
}

static bool write_frame(int fd,
                        uint8_t type,
                        uint8_t sequence,
                        const uint8_t *payload,
                        uint16_t payload_length)
{
    uint8_t frame[AV_PROTOCOL_MAX_FRAME_SIZE];
    size_t frame_length = av_protocol_encode(
        type, sequence, payload, payload_length, frame, sizeof(frame));
    if(frame_length == 0u) {
        return false;
    }

    size_t offset = 0u;
    while(offset < frame_length) {
        ssize_t written = write(fd, &frame[offset], frame_length - offset);
        if(written > 0) {
            offset += (size_t)written;
            continue;
        }
        if(written < 0 && errno == EINTR) {
            continue;
        }
        return false;
    }
    return true;
}

static void send_ack(simulator_t *simulator,
                     uint8_t acknowledged_sequence,
                     av_ack_status_t status)
{
    av_ack_t ack = {
        .acknowledged_sequence = acknowledged_sequence,
        .status = status
    };
    uint8_t payload[AV_ACK_PAYLOAD_SIZE];
    uint16_t payload_length = 0u;
    if(av_ack_pack(&ack, payload, sizeof(payload), &payload_length)) {
        write_frame(simulator->master_fd,
                    (uint8_t)AV_MSG_ACK,
                    simulator->tx_sequence++,
                    payload,
                    payload_length);
    }
}

static void handle_command(const av_frame_t *frame, void *context)
{
    simulator_t *simulator = context;
    av_ack_status_t status = AV_ACK_OK;

    if(frame->type == (uint8_t)AV_MSG_SET_MODE) {
        av_mode_t mode;
        if(av_mode_unpack(frame->payload, frame->payload_length, &mode)) {
            simulator->telemetry.mode = mode;
            if(mode == AV_MODE_AUTO) {
                simulator->telemetry.buzzer_active =
                    simulator->telemetry.alarm_active;
            }
        } else {
            status = AV_ACK_INVALID_VALUE;
        }
    } else if(frame->type == (uint8_t)AV_MSG_SET_BUZZER) {
        bool enabled = false;
        if(!av_buzzer_unpack(
               frame->payload, frame->payload_length, &enabled)) {
            status = AV_ACK_INVALID_VALUE;
        } else if(simulator->telemetry.mode != AV_MODE_MANUAL) {
            status = AV_ACK_INVALID_STATE;
        } else {
            simulator->telemetry.buzzer_active = enabled;
        }
    } else if(frame->type == (uint8_t)AV_MSG_SET_THRESHOLD) {
        int16_t threshold = 0;
        if(av_threshold_unpack(
               frame->payload, frame->payload_length, &threshold)) {
            simulator->telemetry.threshold_x10 = threshold;
        } else {
            status = AV_ACK_INVALID_VALUE;
        }
    } else {
        status = AV_ACK_INVALID_COMMAND;
    }

    printf("SIM COMMAND type=0x%02X seq=%u status=%u\n",
           (unsigned int)frame->type,
           (unsigned int)frame->sequence,
           (unsigned int)status);
    fflush(stdout);
    send_ack(simulator, frame->sequence, status);
}

static void send_telemetry(simulator_t *simulator, uint64_t elapsed_ms)
{
    simulator->telemetry.uptime_ms = (uint32_t)elapsed_ms;
    if(simulator->telemetry.mode == AV_MODE_AUTO) {
        simulator->telemetry.alarm_active =
            simulator->telemetry.temperature_x10
            >= simulator->telemetry.threshold_x10;
        simulator->telemetry.buzzer_active =
            simulator->telemetry.alarm_active;
    }

    uint8_t payload[AV_TELEMETRY_PAYLOAD_SIZE];
    uint16_t payload_length = 0u;
    if(av_telemetry_pack(
           &simulator->telemetry,
           payload,
           sizeof(payload),
           &payload_length)) {
        write_frame(simulator->master_fd,
                    (uint8_t)AV_MSG_TELEMETRY,
                    simulator->tx_sequence++,
                    payload,
                    payload_length);
    }
}

int main(void)
{
    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    int master_fd = -1;
    int slave_fd = -1;
    char slave_name[128] = {0};
    if(openpty(&master_fd, &slave_fd, slave_name, NULL, NULL) != 0) {
        perror("openpty");
        return EXIT_FAILURE;
    }
    close(slave_fd);

    int flags = fcntl(master_fd, F_GETFL, 0);
    if(flags < 0 || fcntl(master_fd, F_SETFL, flags | O_NONBLOCK) != 0) {
        perror("fcntl");
        close(master_fd);
        return EXIT_FAILURE;
    }

    printf("PTY=%s\n", slave_name);
    fflush(stdout);

    simulator_t simulator = {
        .master_fd = master_fd,
        .telemetry = {
            .temperature_x10 = 325,
            .light_adc = 3990u,
            .temperature_adc = 1718u,
            .threshold_x10 = 330,
            .mode = AV_MODE_AUTO
        }
    };
    av_protocol_parser_t parser;
    av_protocol_parser_init(&parser);

    uint64_t started_ms = monotonic_ms();
    uint64_t next_telemetry_ms = started_ms;
    while(!stop_requested) {
        uint64_t now_ms = monotonic_ms();
        if(now_ms >= next_telemetry_ms) {
            send_telemetry(&simulator, now_ms - started_ms);
            next_telemetry_ms = now_ms + 500u;
        }

        struct pollfd input = {.fd = master_fd, .events = POLLIN};
        int ready = poll(&input, 1u, 50);
        if(ready > 0 && (input.revents & POLLIN) != 0) {
            uint8_t data[128];
            ssize_t count = read(master_fd, data, sizeof(data));
            if(count > 0) {
                av_protocol_parser_feed(
                    &parser,
                    data,
                    (size_t)count,
                    handle_command,
                    &simulator);
            }
        }
    }

    close(master_fd);
    return EXIT_SUCCESS;
}
