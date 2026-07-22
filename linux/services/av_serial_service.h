#ifndef AV_SERIAL_SERVICE_H
#define AV_SERIAL_SERVICE_H

#include "av_state_store.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define AV_SERIAL_COMMAND_QUEUE_CAPACITY 32u

typedef struct av_serial_service av_serial_service_t;

/*
 * 适配器只负责具体设备 I/O，串口服务负责线程、协议和重连策略。
 * context 的所有权仍属于调用方，并且必须比 av_serial_service_t 活得更久。
 * read 返回正数表示字节数，0 表示超时，负数表示连接已经失效；它必须在
 * timeout_ms 内返回，否则 stop() 无法及时 join 工作线程。
 */
typedef struct {
    void *context;
    bool (*open)(void *context);
    void (*close)(void *context);
    int (*read)(void *context,
                uint8_t *buffer,
                size_t capacity,
                uint32_t timeout_ms);
    int (*write)(void *context, const uint8_t *data, size_t length);
    uint64_t (*now_ms)(void *context);
    void (*sleep_ms)(void *context, uint32_t milliseconds);
} av_serial_transport_t;

av_serial_service_t *av_serial_service_create(
    av_state_store_t *state_store,
    const av_serial_transport_t *transport);
/* destroy 会先 stop；调用方随后才能销毁 state_store 和 transport context。 */
void av_serial_service_destroy(av_serial_service_t *service);

bool av_serial_service_start(av_serial_service_t *service);
void av_serial_service_stop(av_serial_service_t *service);

bool av_serial_service_set_mode(av_serial_service_t *service, av_mode_t mode);
bool av_serial_service_set_buzzer(av_serial_service_t *service, bool enabled);
bool av_serial_service_set_threshold(av_serial_service_t *service,
                                     int16_t threshold_x10);

#endif
