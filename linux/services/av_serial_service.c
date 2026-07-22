#include "av_serial_service.h"

#include "av_protocol.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define AV_SERIAL_READ_TIMEOUT_MS 50u
#define AV_SERIAL_OFFLINE_TIMEOUT_MS 3000u
#define AV_SERIAL_RECONNECT_DELAY_MS 100u
#define AV_SERIAL_STOP_CHECK_MS 20u

typedef struct {
    uint8_t type;
    uint16_t payload_length;
    uint8_t payload[AV_PROTOCOL_MAX_PAYLOAD];
} av_serial_command_t;

struct av_serial_service {
    av_state_store_t *state_store;
    av_serial_transport_t transport;
    pthread_t thread;
    pthread_mutex_t lock;
    bool running;
    bool stop_requested;
    bool connected;
    uint8_t next_sequence;
    uint64_t last_telemetry_ms;
    av_protocol_parser_t parser;
    av_serial_command_t commands[AV_SERIAL_COMMAND_QUEUE_CAPACITY];
    size_t command_head;
    size_t command_tail;
    size_t command_count;
};

static bool transport_is_valid(const av_serial_transport_t *transport)
{
    return transport != NULL
        && transport->open != NULL
        && transport->close != NULL
        && transport->read != NULL
        && transport->write != NULL
        && transport->now_ms != NULL
        && transport->sleep_ms != NULL;
}

static bool service_should_stop(av_serial_service_t *service)
{
    pthread_mutex_lock(&service->lock);
    bool stop_requested = service->stop_requested;
    pthread_mutex_unlock(&service->lock);
    return stop_requested;
}

static void service_sleep_interruptibly(av_serial_service_t *service,
                                        uint32_t milliseconds)
{
    uint32_t remaining = milliseconds;
    while(remaining != 0u && !service_should_stop(service)) {
        uint32_t part = remaining < AV_SERIAL_STOP_CHECK_MS
            ? remaining
            : AV_SERIAL_STOP_CHECK_MS;
        service->transport.sleep_ms(service->transport.context, part);
        remaining -= part;
    }
}

static void service_set_disconnected(av_serial_service_t *service)
{
    if(service->connected) {
        /* 文件描述符只在工作线程内关闭，避免 UI 线程与 read/write 竞态。 */
        service->transport.close(service->transport.context);
        service->connected = false;
    }
    av_state_store_set_stm32_offline(service->state_store);
}

static void service_handle_frame(const av_frame_t *frame, void *context)
{
    av_serial_service_t *service = context;
    if(frame->type != (uint8_t)AV_MSG_TELEMETRY) {
        return;
    }

    av_telemetry_t telemetry;
    if(!av_telemetry_unpack(frame->payload,
                            frame->payload_length,
                            &telemetry)) {
        /* 长度或字段非法时保留上一份状态，坏帧不能污染 UI 可见数据。 */
        return;
    }

    uint64_t now_ms = service->transport.now_ms(service->transport.context);
    service->last_telemetry_ms = now_ms;
    av_state_store_publish_telemetry(service->state_store, &telemetry, now_ms);
}

static bool service_peek_command(av_serial_service_t *service,
                                 av_serial_command_t *command)
{
    pthread_mutex_lock(&service->lock);
    bool available = service->command_count != 0u;
    if(available) {
        *command = service->commands[service->command_head];
    }
    pthread_mutex_unlock(&service->lock);
    return available;
}

static void service_pop_command(av_serial_service_t *service)
{
    pthread_mutex_lock(&service->lock);
    if(service->command_count != 0u) {
        service->command_head =
            (service->command_head + 1u) % AV_SERIAL_COMMAND_QUEUE_CAPACITY;
        service->command_count--;
    }
    pthread_mutex_unlock(&service->lock);
}

static bool service_send_one_command(av_serial_service_t *service)
{
    av_serial_command_t command;
    if(!service_peek_command(service, &command)) {
        return true;
    }

    uint8_t frame[AV_PROTOCOL_MAX_FRAME_SIZE];
    size_t frame_length = av_protocol_encode(
        command.type,
        service->next_sequence,
        command.payload,
        command.payload_length,
        frame,
        sizeof(frame));
    if(frame_length == 0u) {
        return false;
    }

    int written = service->transport.write(
        service->transport.context, frame, frame_length);
    if(written != (int)frame_length) {
        /* 发送失败时不出队；重连后仍会发送同一条命令。 */
        return false;
    }

    service_pop_command(service);
    service->next_sequence++;
    return true;
}

static void *service_worker(void *context)
{
    av_serial_service_t *service = context;

    while(!service_should_stop(service)) {
        if(!service->connected) {
            if(!service->transport.open(service->transport.context)) {
                av_state_store_set_stm32_offline(service->state_store);
                service_sleep_interruptibly(
                    service, AV_SERIAL_RECONNECT_DELAY_MS);
                continue;
            }

            /* 每次重连都丢弃旧的半帧，不能把两次物理连接的数据拼成一帧。 */
            av_protocol_parser_init(&service->parser);
            service->connected = true;
            service->last_telemetry_ms =
                service->transport.now_ms(service->transport.context);
        }

        if(!service_send_one_command(service)) {
            service_set_disconnected(service);
            service_sleep_interruptibly(service, AV_SERIAL_RECONNECT_DELAY_MS);
            continue;
        }

        uint8_t input[128];
        int received = service->transport.read(
            service->transport.context,
            input,
            sizeof(input),
            AV_SERIAL_READ_TIMEOUT_MS);
        if(received < 0) {
            service_set_disconnected(service);
            service_sleep_interruptibly(service, AV_SERIAL_RECONNECT_DELAY_MS);
            continue;
        }

        if(received > 0) {
            av_protocol_parser_feed(
                &service->parser,
                input,
                (size_t)received,
                service_handle_frame,
                service);
        }

        uint64_t now_ms = service->transport.now_ms(service->transport.context);
        if(now_ms - service->last_telemetry_ms > AV_SERIAL_OFFLINE_TIMEOUT_MS) {
            /* 端口仍可打开不代表 STM32 正常，只有持续合法遥测才算在线。 */
            av_state_store_set_stm32_offline(service->state_store);
        }
    }

    service_set_disconnected(service);
    return NULL;
}

static bool service_enqueue(av_serial_service_t *service,
                            uint8_t type,
                            const uint8_t *payload,
                            uint16_t payload_length)
{
    if(service == NULL || payload_length > AV_PROTOCOL_MAX_PAYLOAD
       || (payload_length != 0u && payload == NULL)) {
        return false;
    }

    pthread_mutex_lock(&service->lock);
    if(service->command_count == AV_SERIAL_COMMAND_QUEUE_CAPACITY) {
        /* 忙状态必须显式返回给调用者，不能静默覆盖旧命令。 */
        pthread_mutex_unlock(&service->lock);
        return false;
    }

    av_serial_command_t *command = &service->commands[service->command_tail];
    command->type = type;
    command->payload_length = payload_length;
    if(payload_length != 0u) {
        memcpy(command->payload, payload, payload_length);
    }
    service->command_tail =
        (service->command_tail + 1u) % AV_SERIAL_COMMAND_QUEUE_CAPACITY;
    service->command_count++;
    pthread_mutex_unlock(&service->lock);
    return true;
}

av_serial_service_t *av_serial_service_create(
    av_state_store_t *state_store,
    const av_serial_transport_t *transport)
{
    if(state_store == NULL || !transport_is_valid(transport)) {
        return NULL;
    }

    av_serial_service_t *service = calloc(1u, sizeof(*service));
    if(service == NULL) {
        return NULL;
    }

    if(pthread_mutex_init(&service->lock, NULL) != 0) {
        free(service);
        return NULL;
    }

    service->state_store = state_store;
    service->transport = *transport;
    av_protocol_parser_init(&service->parser);
    return service;
}

void av_serial_service_destroy(av_serial_service_t *service)
{
    if(service == NULL) {
        return;
    }

    /* stop 会 join，确保释放队列和锁之前工作线程已经彻底退出。 */
    av_serial_service_stop(service);
    pthread_mutex_destroy(&service->lock);
    free(service);
}

bool av_serial_service_start(av_serial_service_t *service)
{
    if(service == NULL) {
        return false;
    }

    pthread_mutex_lock(&service->lock);
    if(service->running) {
        pthread_mutex_unlock(&service->lock);
        return true;
    }
    service->stop_requested = false;
    int result = pthread_create(&service->thread, NULL, service_worker, service);
    if(result == 0) {
        service->running = true;
    }
    pthread_mutex_unlock(&service->lock);
    return result == 0;
}

void av_serial_service_stop(av_serial_service_t *service)
{
    if(service == NULL) {
        return;
    }

    pthread_mutex_lock(&service->lock);
    if(!service->running) {
        pthread_mutex_unlock(&service->lock);
        return;
    }
    service->stop_requested = true;
    pthread_t thread = service->thread;
    pthread_mutex_unlock(&service->lock);

    pthread_join(thread, NULL);

    pthread_mutex_lock(&service->lock);
    service->running = false;
    pthread_mutex_unlock(&service->lock);
}

bool av_serial_service_set_mode(av_serial_service_t *service, av_mode_t mode)
{
    uint8_t payload[1];
    uint16_t payload_length = 0u;
    if(!av_mode_pack(mode, payload, sizeof(payload), &payload_length)) {
        return false;
    }
    return service_enqueue(
        service, (uint8_t)AV_MSG_SET_MODE, payload, payload_length);
}

bool av_serial_service_set_buzzer(av_serial_service_t *service, bool enabled)
{
    uint8_t payload[1];
    uint16_t payload_length = 0u;
    if(!av_buzzer_pack(enabled, payload, sizeof(payload), &payload_length)) {
        return false;
    }
    return service_enqueue(
        service, (uint8_t)AV_MSG_SET_BUZZER, payload, payload_length);
}

bool av_serial_service_set_threshold(av_serial_service_t *service,
                                     int16_t threshold_x10)
{
    uint8_t payload[2];
    uint16_t payload_length = 0u;
    if(!av_threshold_pack(
           threshold_x10, payload, sizeof(payload), &payload_length)) {
        return false;
    }
    return service_enqueue(
        service, (uint8_t)AV_MSG_SET_THRESHOLD, payload, payload_length);
}
