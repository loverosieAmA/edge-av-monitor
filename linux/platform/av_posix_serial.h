#ifndef AV_POSIX_SERIAL_H
#define AV_POSIX_SERIAL_H

#include "av_serial_service.h"

#include <stdint.h>

typedef struct av_posix_serial av_posix_serial_t;

/*
 * 创建对象时只保存设备路径和波特率，真正的 open/termios 配置由串口工作
 * 线程执行。这样文件描述符从打开、使用到关闭始终属于同一个线程。
 */
av_posix_serial_t *av_posix_serial_create(const char *device,
                                          uint32_t baudrate);

/* 必须先销毁使用该适配器的 av_serial_service_t，再销毁本对象。 */
void av_posix_serial_destroy(av_posix_serial_t *serial);

/* 返回值中的 context 指向 serial，因此 serial 的生命周期必须更长。 */
av_serial_transport_t av_posix_serial_make_transport(
    av_posix_serial_t *serial);

#endif
