#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE

#include "av_posix_serial.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define AV_POSIX_DEVICE_CAPACITY 256u
#define AV_POSIX_WRITE_TIMEOUT_MS 200u

struct av_posix_serial {
    int fd;
    speed_t speed;
    char device[AV_POSIX_DEVICE_CAPACITY];
};

static bool baudrate_to_speed(uint32_t baudrate, speed_t *speed)
{
    if(speed == NULL) {
        return false;
    }

    switch(baudrate) {
        case 9600u:
            *speed = B9600;
            return true;
        case 19200u:
            *speed = B19200;
            return true;
        case 38400u:
            *speed = B38400;
            return true;
        case 57600u:
            *speed = B57600;
            return true;
        case 115200u:
            *speed = B115200;
            return true;
        default:
            return false;
    }
}

static bool configure_port(int fd, speed_t speed)
{
    struct termios options;
    if(tcgetattr(fd, &options) != 0) {
        return false;
    }

    /*
     * 二进制协议要求串口透明传输：禁止行编辑、回显和字符转换，并固定为
     * 8 数据位、无校验、1 停止位、无硬件流控（115200/8N1）。
     */
    cfmakeraw(&options);
    options.c_cflag &= (tcflag_t)~(PARENB | CSTOPB | CSIZE);
    options.c_cflag |= (tcflag_t)(CS8 | CLOCAL | CREAD);
#ifdef CRTSCTS
    options.c_cflag &= (tcflag_t)~CRTSCTS;
#endif
    options.c_cc[VMIN] = 0;
    options.c_cc[VTIME] = 0;

    if(cfsetispeed(&options, speed) != 0
       || cfsetospeed(&options, speed) != 0) {
        return false;
    }
    if(tcsetattr(fd, TCSANOW, &options) != 0) {
        return false;
    }
    return tcflush(fd, TCIOFLUSH) == 0;
}

static bool transport_open(void *context)
{
    av_posix_serial_t *serial = context;
    if(serial == NULL) {
        return false;
    }
    if(serial->fd >= 0) {
        return true;
    }

    int fd = open(serial->device,
                  O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if(fd < 0) {
        return false;
    }
    if(!configure_port(fd, serial->speed)) {
        close(fd);
        return false;
    }

    /* fd 从此只由串口工作线程使用和关闭。 */
    serial->fd = fd;
    return true;
}

static void transport_close(void *context)
{
    av_posix_serial_t *serial = context;
    if(serial == NULL || serial->fd < 0) {
        return;
    }

    int fd = serial->fd;
    serial->fd = -1;
    close(fd);
}

static int wait_for_event(int fd, short events, uint32_t timeout_ms)
{
    if(timeout_ms > (uint32_t)INT_MAX) {
        return -1;
    }

    struct pollfd descriptor = {
        .fd = fd,
        .events = events,
        .revents = 0
    };

    int result;
    do {
        result = poll(&descriptor, 1u, (int)timeout_ms);
    } while(result < 0 && errno == EINTR);

    if(result <= 0) {
        return result;
    }
    if((descriptor.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
        /* HUP/EIO 表示 CH340 已拔出，让上层关闭 fd 并进入重连。 */
        return -1;
    }
    return (descriptor.revents & events) != 0 ? 1 : 0;
}

static int transport_read(void *context,
                          uint8_t *buffer,
                          size_t capacity,
                          uint32_t timeout_ms)
{
    av_posix_serial_t *serial = context;
    if(serial == NULL || serial->fd < 0 || buffer == NULL
       || capacity == 0u || capacity > (size_t)INT_MAX) {
        return -1;
    }

    int ready = wait_for_event(serial->fd, POLLIN, timeout_ms);
    if(ready <= 0) {
        return ready;
    }

    ssize_t count;
    do {
        count = read(serial->fd, buffer, capacity);
    } while(count < 0 && errno == EINTR);

    if(count > 0) {
        return (int)count;
    }
    if(count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        return 0;
    }
    /* read==0 是终端 EOF，也按断线处理。 */
    return -1;
}

static int transport_write(void *context,
                           const uint8_t *data,
                           size_t length)
{
    av_posix_serial_t *serial = context;
    if(serial == NULL || serial->fd < 0 || data == NULL
       || length == 0u || length > (size_t)INT_MAX) {
        return -1;
    }

    size_t offset = 0u;
    while(offset < length) {
        ssize_t count = write(serial->fd, &data[offset], length - offset);
        if(count > 0) {
            offset += (size_t)count;
            continue;
        }
        if(count < 0 && errno == EINTR) {
            continue;
        }
        if(count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            if(wait_for_event(
                   serial->fd, POLLOUT, AV_POSIX_WRITE_TIMEOUT_MS) > 0) {
                continue;
            }
        }

        /* 部分帧不能当成成功；上层保留命令，重连后重新发送完整帧。 */
        return -1;
    }
    return (int)offset;
}

static uint64_t transport_now_ms(void *context)
{
    (void)context;
    struct timespec now;
    if(clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        return 0u;
    }
    return (uint64_t)now.tv_sec * 1000u
        + (uint64_t)now.tv_nsec / 1000000u;
}

static void transport_sleep_ms(void *context, uint32_t milliseconds)
{
    (void)context;
    struct timespec remaining = {
        .tv_sec = (time_t)(milliseconds / 1000u),
        .tv_nsec = (long)(milliseconds % 1000u) * 1000000L
    };
    while(nanosleep(&remaining, &remaining) != 0 && errno == EINTR) {
        /* 被信号打断时只睡完剩余时间，避免重连节奏越来越快。 */
    }
}

av_posix_serial_t *av_posix_serial_create(const char *device,
                                          uint32_t baudrate)
{
    if(device == NULL || device[0] == '\0') {
        return NULL;
    }

    size_t device_length = strlen(device);
    if(device_length >= AV_POSIX_DEVICE_CAPACITY) {
        return NULL;
    }

    speed_t speed;
    if(!baudrate_to_speed(baudrate, &speed)) {
        return NULL;
    }

    av_posix_serial_t *serial = calloc(1u, sizeof(*serial));
    if(serial == NULL) {
        return NULL;
    }

    serial->fd = -1;
    serial->speed = speed;
    memcpy(serial->device, device, device_length + 1u);
    return serial;
}

void av_posix_serial_destroy(av_posix_serial_t *serial)
{
    if(serial == NULL) {
        return;
    }

    /* 正常路径已由串口线程关闭；这里兜底避免启动失败时泄漏 fd。 */
    transport_close(serial);
    free(serial);
}

av_serial_transport_t av_posix_serial_make_transport(
    av_posix_serial_t *serial)
{
    av_serial_transport_t transport = {0};
    if(serial == NULL) {
        return transport;
    }

    transport.context = serial;
    transport.open = transport_open;
    transport.close = transport_close;
    transport.read = transport_read;
    transport.write = transport_write;
    transport.now_ms = transport_now_ms;
    transport.sleep_ms = transport_sleep_ms;
    return transport;
}
