#define _POSIX_C_SOURCE 200809L

#include "web_monitor_service.h"

#include "serial_comm.h"
#include "v4l2_camera.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#define WEB_REQUEST_CAPACITY 2048u
#define WEB_CAMERA_DEVICE_CAPACITY 128u
#define WEB_SNAPSHOT_WIDTH 640
#define WEB_SNAPSHOT_HEIGHT 360
#define WEB_SNAPSHOT_PIXELS (WEB_SNAPSHOT_WIDTH * WEB_SNAPSHOT_HEIGHT)

typedef struct {
    pthread_mutex_t lock;
    pthread_t thread;
    bool running;
    bool stop_requested;
    int listener_fd;
    uint16_t port;
    char camera_device[WEB_CAMERA_DEVICE_CAPACITY];
    int camera_width;
    int camera_height;
} web_monitor_service_t;

static web_monitor_service_t service = {
    .lock = PTHREAD_MUTEX_INITIALIZER,
    .listener_fd = -1
};
static bool cleanup_registered;
static uint16_t web_snapshot_pixels[WEB_SNAPSHOT_PIXELS];

static const char monitor_page[] =
    "<!doctype html><html lang=\"zh-CN\"><head>"
    "<meta charset=\"utf-8\"><meta name=\"viewport\" "
    "content=\"width=device-width,initial-scale=1\">"
    "<title>工业视频监控台</title><style>"
    ":root{color-scheme:dark;font-family:Arial,'Microsoft YaHei',sans-serif}"
    "*{box-sizing:border-box}body{margin:0;background:#0b0f14;color:#e8eef5}"
    "header{height:60px;padding:0 24px;border-bottom:1px solid #29333d;"
    "display:flex;align-items:center;justify-content:space-between;background:#10161d}"
    "h1{font-size:22px;margin:0;letter-spacing:0}main{max-width:1100px;margin:0 auto;"
    "padding:22px}#online{font-weight:700}.ok{color:#38d996}.bad{color:#ff6b6b}"
    ".metrics{display:grid;grid-template-columns:repeat(4,minmax(150px,1fr));gap:12px}"
    ".metric{border:1px solid #2c3945;border-radius:6px;padding:14px;background:#121a22}"
    ".metric span{display:block;color:#91a0ad;font-size:13px;margin-bottom:8px}"
    ".metric strong{font-size:24px}section.video{margin-top:18px}h2{font-size:16px;"
    "margin:0 0 10px;color:#b9c6d2}img{display:block;width:100%;aspect-ratio:16/9;"
    "object-fit:contain;background:#000;border:1px solid #2c3945;border-radius:6px}"
    "footer{margin-top:12px;color:#71808d;font-size:12px}"
    "@media(max-width:700px){header{padding:0 14px}main{padding:14px}.metrics{"
    "grid-template-columns:repeat(2,minmax(120px,1fr))}.metric strong{font-size:20px}}"
    "</style></head><body><header><h1>工业视频监控台</h1>"
    "<div id=\"online\" class=\"bad\">STM32 OFFLINE</div></header><main>"
    "<section class=\"metrics\">"
    "<div class=\"metric\"><span>外部温度</span><strong id=\"temp\">--</strong></div>"
    "<div class=\"metric\"><span>光照强度</span><strong id=\"light\">--</strong></div>"
    "<div class=\"metric\"><span>工作模式</span><strong id=\"mode\">--</strong></div>"
    "<div class=\"metric\"><span>温度阈值</span><strong id=\"threshold\">--</strong></div>"
    "<div class=\"metric\"><span>蜂鸣器</span><strong id=\"buzzer\">--</strong></div>"
    "<div class=\"metric\"><span>报警状态</span><strong id=\"alarm\">--</strong></div>"
    "<div class=\"metric\"><span>故障码</span><strong id=\"faults\">--</strong></div>"
    "<div class=\"metric\"><span>STM32 Uptime</span><strong id=\"uptime\">--</strong></div>"
    "</section><section class=\"video\"><h2>实时画面</h2>"
    "<img id=\"camera\" alt=\"camera\"></section>"
    "<footer id=\"updated\">--</footer></main><script>"
    "const $=id=>document.getElementById(id);"
    "async function refresh(){try{const r=await fetch('/api/state',{cache:'no-store'});"
    "const s=await r.json();$('online').textContent=s.online?'STM32 ONLINE':'STM32 OFFLINE';"
    "$('online').className=s.online?'ok':'bad';$('temp').textContent=s.temp+' C';"
    "$('light').textContent=s.light;$('mode').textContent=s.mode;"
    "$('threshold').textContent=s.threshold+' C';$('buzzer').textContent=s.buzzer?'ON':'OFF';"
    "$('alarm').textContent=s.alarm?'ACTIVE':'NORMAL';$('faults').textContent=s.faults;"
    "$('uptime').textContent=Math.floor(s.uptime_ms/1000)+' s';"
    "$('updated').textContent='Updated '+new Date().toLocaleTimeString();}catch(e){"
    "$('online').textContent='SERVICE OFFLINE';$('online').className='bad';}"
    "$('camera').src='/snapshot.bmp?t='+Date.now();}refresh();setInterval(refresh,1000);"
    "</script></body></html>";

static bool should_stop(void)
{
    pthread_mutex_lock(&service.lock);
    bool stop = service.stop_requested;
    pthread_mutex_unlock(&service.lock);
    return stop;
}

static bool send_all(int fd, const void *data, size_t length)
{
    const unsigned char *bytes = data;
    size_t offset = 0u;
    while(offset < length) {
        ssize_t sent = send(fd,
                            bytes + offset,
                            length - offset,
                            MSG_NOSIGNAL);
        if(sent > 0) {
            offset += (size_t)sent;
            continue;
        }
        if(sent < 0 && errno == EINTR) {
            continue;
        }
        return false;
    }
    return true;
}

static void send_response(int fd,
                          const char *status,
                          const char *content_type,
                          const void *body,
                          size_t body_length)
{
    char header[384];
    int header_length = snprintf(
        header,
        sizeof(header),
        "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %lu\r\n"
        "Cache-Control: no-store\r\nConnection: close\r\n\r\n",
        status,
        content_type,
        (unsigned long)body_length);
    if(header_length <= 0 || (size_t)header_length >= sizeof(header)) {
        return;
    }
    if(send_all(fd, header, (size_t)header_length) && body_length != 0u) {
        send_all(fd, body, body_length);
    }
}

static void send_state_json(int fd)
{
    serial_data_t data = {0};
    bool available = serial_comm_get_latest(&data);
    int temperature_x10 = available
        ? (int)(data.ext_temp * 10.0f + (data.ext_temp >= 0.0f ? 0.5f : -0.5f))
        : 0;

    char json[512];
    int length = snprintf(
        json,
        sizeof(json),
        "{\"online\":%s,\"temp\":\"%d.%d\",\"light\":%d,"
        "\"mode\":\"%s\",\"threshold\":\"%d.%d\","
        "\"buzzer\":%s,\"alarm\":%s,\"faults\":\"0x%04X\","
        "\"uptime_ms\":%lu}",
        available && data.online ? "true" : "false",
        temperature_x10 / 10,
        abs(temperature_x10 % 10),
        available ? data.light : 0,
        available && data.mode ? "AUTO" : "MANUAL",
        available ? data.threshold_x10 / 10 : 0,
        available ? abs(data.threshold_x10 % 10) : 0,
        available && data.buzzer ? "true" : "false",
        available && data.alarm ? "true" : "false",
        available ? (unsigned int)data.fault_flags : 0u,
        available ? (unsigned long)data.uptime_ms : 0ul);
    if(length < 0 || (size_t)length >= sizeof(json)) {
        send_response(fd, "500 Internal Server Error", "text/plain", NULL, 0u);
        return;
    }
    send_response(fd,
                  "200 OK",
                  "application/json; charset=utf-8",
                  json,
                  (size_t)length);
}

static void put_u16_le(unsigned char *output, unsigned int value)
{
    output[0] = (unsigned char)(value & 0xFFu);
    output[1] = (unsigned char)((value >> 8) & 0xFFu);
}

static void put_u32_le(unsigned char *output, unsigned long value)
{
    output[0] = (unsigned char)(value & 0xFFul);
    output[1] = (unsigned char)((value >> 8) & 0xFFul);
    output[2] = (unsigned char)((value >> 16) & 0xFFul);
    output[3] = (unsigned char)((value >> 24) & 0xFFul);
}

static void send_snapshot_bmp(int fd)
{
    if(service.camera_width != WEB_SNAPSHOT_WIDTH
       || service.camera_height != WEB_SNAPSHOT_HEIGHT
       || !v4l2_camera_capture_snapshot_rgb565(
           service.camera_device,
           service.camera_width,
           service.camera_height,
           web_snapshot_pixels)) {
        static const char unavailable[] = "camera unavailable";
        send_response(fd,
                      "503 Service Unavailable",
                      "text/plain",
                      unavailable,
                      sizeof(unavailable) - 1u);
        return;
    }

    const unsigned long row_size = WEB_SNAPSHOT_WIDTH * 3ul;
    const unsigned long pixel_bytes = row_size * WEB_SNAPSHOT_HEIGHT;
    const unsigned long file_size = 54ul + pixel_bytes;
    char http_header[256];
    int http_length = snprintf(
        http_header,
        sizeof(http_header),
        "HTTP/1.1 200 OK\r\nContent-Type: image/bmp\r\n"
        "Content-Length: %lu\r\nCache-Control: no-store\r\n"
        "Connection: close\r\n\r\n",
        file_size);
    if(http_length <= 0 || (size_t)http_length >= sizeof(http_header)
       || !send_all(fd, http_header, (size_t)http_length)) {
        return;
    }

    unsigned char bitmap_header[54] = {0};
    bitmap_header[0] = 'B';
    bitmap_header[1] = 'M';
    put_u32_le(&bitmap_header[2], file_size);
    put_u32_le(&bitmap_header[10], 54ul);
    put_u32_le(&bitmap_header[14], 40ul);
    put_u32_le(&bitmap_header[18], WEB_SNAPSHOT_WIDTH);
    put_u32_le(&bitmap_header[22], WEB_SNAPSHOT_HEIGHT);
    put_u16_le(&bitmap_header[26], 1u);
    put_u16_le(&bitmap_header[28], 24u);
    put_u32_le(&bitmap_header[34], pixel_bytes);
    if(!send_all(fd, bitmap_header, sizeof(bitmap_header))) {
        return;
    }

    unsigned char row[WEB_SNAPSHOT_WIDTH * 3];
    for(int y = WEB_SNAPSHOT_HEIGHT - 1; y >= 0; --y) {
        for(int x = 0; x < WEB_SNAPSHOT_WIDTH; ++x) {
            uint16_t pixel = web_snapshot_pixels[y * WEB_SNAPSHOT_WIDTH + x];
            row[x * 3] =
                (unsigned char)((pixel & 0x1Fu) * 255u / 31u);
            row[x * 3 + 1] =
                (unsigned char)(((pixel >> 5) & 0x3Fu) * 255u / 63u);
            row[x * 3 + 2] =
                (unsigned char)(((pixel >> 11) & 0x1Fu) * 255u / 31u);
        }
        if(!send_all(fd, row, sizeof(row))) {
            return;
        }
    }
}

static void handle_client(int client_fd)
{
    struct timeval timeout = {.tv_sec = 2, .tv_usec = 0};
    setsockopt(client_fd,
               SOL_SOCKET,
               SO_RCVTIMEO,
               &timeout,
               sizeof(timeout));
    setsockopt(client_fd,
               SOL_SOCKET,
               SO_SNDTIMEO,
               &timeout,
               sizeof(timeout));

    char request[WEB_REQUEST_CAPACITY];
    ssize_t received = recv(client_fd, request, sizeof(request) - 1u, 0);
    if(received <= 0) {
        return;
    }
    request[received] = '\0';

    if(strncmp(request, "GET /api/state ", 15u) == 0) {
        send_state_json(client_fd);
    } else if(strncmp(request, "GET /snapshot.bmp", 17u) == 0) {
        send_snapshot_bmp(client_fd);
    } else if(strncmp(request, "GET / ", 6u) == 0) {
        send_response(client_fd,
                      "200 OK",
                      "text/html; charset=utf-8",
                      monitor_page,
                      sizeof(monitor_page) - 1u);
    } else {
        static const char not_found[] = "not found";
        send_response(client_fd,
                      "404 Not Found",
                      "text/plain",
                      not_found,
                      sizeof(not_found) - 1u);
    }
}

static void *web_worker(void *context)
{
    (void)context;
    while(!should_stop()) {
        struct pollfd descriptor = {
            .fd = service.listener_fd,
            .events = POLLIN,
            .revents = 0
        };
        int ready = poll(&descriptor, 1u, 250);
        if(ready < 0) {
            if(errno == EINTR) {
                continue;
            }
            break;
        }
        if(ready == 0 || (descriptor.revents & POLLIN) == 0) {
            continue;
        }

        int client_fd = accept(service.listener_fd, NULL, NULL);
        if(client_fd < 0) {
            if(errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            break;
        }
        handle_client(client_fd);
        close(client_fd);
    }

    close(service.listener_fd);
    service.listener_fd = -1;
    return NULL;
}

static int create_listener(uint16_t port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if(fd < 0) {
        return -1;
    }

    int reuse = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    int flags = fcntl(fd, F_GETFL, 0);
    if(flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) != 0) {
        close(fd);
        return -1;
    }

    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port);

    if(bind(fd, (struct sockaddr *)&address, sizeof(address)) != 0
       || listen(fd, 4) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

bool web_monitor_service_init(uint16_t port,
                              const char *camera_device,
                              int camera_width,
                              int camera_height)
{
    if(port == 0u || camera_device == NULL
       || strlen(camera_device) >= sizeof(service.camera_device)
       || camera_width != WEB_SNAPSHOT_WIDTH
       || camera_height != WEB_SNAPSHOT_HEIGHT) {
        return false;
    }

    pthread_mutex_lock(&service.lock);
    if(service.running) {
        pthread_mutex_unlock(&service.lock);
        return true;
    }
    pthread_mutex_unlock(&service.lock);

    int listener_fd = create_listener(port);
    if(listener_fd < 0) {
        return false;
    }

    pthread_mutex_lock(&service.lock);
    service.listener_fd = listener_fd;
    service.port = port;
    memcpy(service.camera_device,
           camera_device,
           strlen(camera_device) + 1u);
    service.camera_width = camera_width;
    service.camera_height = camera_height;
    service.stop_requested = false;

    int result = pthread_create(&service.thread, NULL, web_worker, NULL);
    if(result == 0) {
        service.running = true;
    }
    pthread_mutex_unlock(&service.lock);

    if(result != 0) {
        close(listener_fd);
        service.listener_fd = -1;
        return false;
    }
    if(!cleanup_registered) {
        atexit(web_monitor_service_shutdown);
        cleanup_registered = true;
    }
    return true;
}

void web_monitor_service_shutdown(void)
{
    pthread_mutex_lock(&service.lock);
    if(!service.running) {
        pthread_mutex_unlock(&service.lock);
        return;
    }
    service.stop_requested = true;
    pthread_t thread = service.thread;
    pthread_mutex_unlock(&service.lock);

    pthread_join(thread, NULL);

    pthread_mutex_lock(&service.lock);
    service.running = false;
    pthread_mutex_unlock(&service.lock);
}
