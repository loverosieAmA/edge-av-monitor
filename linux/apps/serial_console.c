#define _POSIX_C_SOURCE 200809L

#include "av_console_commands.h"
#include "av_posix_serial.h"
#include "av_serial_service.h"
#include "av_state_store.h"

#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static volatile sig_atomic_t stop_requested = 0;

static void handle_signal(int signal_number)
{
    (void)signal_number;
    stop_requested = 1;
}

static void print_x10(int16_t value)
{
    int expanded = value;
    int magnitude = expanded < 0 ? -expanded : expanded;
    if(expanded < 0) {
        putchar('-');
    }
    printf("%d.%d", magnitude / 10, magnitude % 10);
}

static void print_snapshot(const av_state_snapshot_t *snapshot)
{
    const av_telemetry_t *telemetry = &snapshot->telemetry;
    printf("TELEMETRY uptime=%lu temp=",
           (unsigned long)telemetry->uptime_ms);
    print_x10(telemetry->temperature_x10);
    printf(" light=%u temp_adc=%u threshold=",
           (unsigned int)telemetry->light_adc,
           (unsigned int)telemetry->temperature_adc);
    print_x10(telemetry->threshold_x10);
    printf(" mode=%s alarm=%u buzzer=%u faults=0x%04X\n",
           telemetry->mode == AV_MODE_AUTO ? "auto" : "manual",
           telemetry->alarm_active ? 1u : 0u,
           telemetry->buzzer_active ? 1u : 0u,
           (unsigned int)telemetry->fault_flags);
    fflush(stdout);
}

static bool queue_command(av_serial_service_t *service,
                          const av_console_command_t *command)
{
    switch(command->type) {
        case AV_CONSOLE_COMMAND_BUZZER:
            return av_serial_service_set_buzzer(
                service, command->value.buzzer_enabled);
        case AV_CONSOLE_COMMAND_MODE:
            return av_serial_service_set_mode(service, command->value.mode);
        case AV_CONSOLE_COMMAND_THRESHOLD:
            return av_serial_service_set_threshold(
                service, command->value.threshold_x10);
        case AV_CONSOLE_COMMAND_QUIT:
            stop_requested = 1;
            return true;
        case AV_CONSOLE_COMMAND_NONE:
        default:
            return false;
    }
}

static void process_stdin(av_serial_service_t *service)
{
    char line[128];
    if(fgets(line, sizeof(line), stdin) == NULL) {
        stop_requested = 1;
        return;
    }

    av_console_command_t command;
    if(!av_console_parse_command(line, &command)) {
        fprintf(stderr, "INVALID COMMAND\n");
        return;
    }
    if(!queue_command(service, &command)) {
        fprintf(stderr, "COMMAND QUEUE FULL\n");
        return;
    }

    if(command.type != AV_CONSOLE_COMMAND_QUIT) {
        printf("QUEUED %s", line);
        if(line[0] != '\0') {
            size_t length = 0u;
            while(line[length] != '\0') {
                length++;
            }
            if(length != 0u && line[length - 1u] != '\n') {
                putchar('\n');
            }
        }
        fflush(stdout);
    }
}

int main(int argc, char **argv)
{
    if(argc > 2) {
        fprintf(stderr, "usage: %s [serial-device]\n", argv[0]);
        return EXIT_FAILURE;
    }
    const char *device = argc == 2 ? argv[1] : "/dev/ttyUSB0";

    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    av_state_store_t *state_store = av_state_store_create();
    av_posix_serial_t *posix_serial =
        av_posix_serial_create(device, 115200u);
    if(state_store == NULL || posix_serial == NULL) {
        fprintf(stderr, "serial console initialization failed\n");
        av_posix_serial_destroy(posix_serial);
        av_state_store_destroy(state_store);
        return EXIT_FAILURE;
    }

    av_serial_transport_t transport =
        av_posix_serial_make_transport(posix_serial);
    av_serial_service_t *service =
        av_serial_service_create(state_store, &transport);
    if(service == NULL || !av_serial_service_start(service)) {
        fprintf(stderr, "serial service start failed\n");
        av_serial_service_destroy(service);
        av_posix_serial_destroy(posix_serial);
        av_state_store_destroy(state_store);
        return EXIT_FAILURE;
    }

    printf("SERIAL device=%s baud=115200\n", device);
    printf("COMMANDS: buzzer on|off, mode auto|manual, "
           "threshold 200..800, quit\n");
    fflush(stdout);

    uint64_t displayed_generation = 0u;
    bool reported_online = false;
    while(!stop_requested) {
        av_state_snapshot_t snapshot;
        if(av_state_store_get_snapshot(state_store, &snapshot)) {
            if(snapshot.stm32_online != reported_online) {
                printf("STM32 %s\n",
                       snapshot.stm32_online ? "ONLINE" : "OFFLINE");
                fflush(stdout);
                reported_online = snapshot.stm32_online;
            }
            if(snapshot.telemetry_generation != displayed_generation) {
                print_snapshot(&snapshot);
                displayed_generation = snapshot.telemetry_generation;
            }
        }

        struct pollfd input = {.fd = STDIN_FILENO, .events = POLLIN};
        int ready = poll(&input, 1u, 100);
        if(ready > 0 && (input.revents & POLLIN) != 0) {
            process_stdin(service);
        } else if(ready < 0) {
            stop_requested = 1;
        }
    }

    /*
     * 先停止并回收串口线程，再释放其引用的适配器和状态仓库；反序会造成
     * 工作线程访问已经释放的 context 或互斥锁。
     */
    av_serial_service_destroy(service);
    av_posix_serial_destroy(posix_serial);
    av_state_store_destroy(state_store);
    return EXIT_SUCCESS;
}
