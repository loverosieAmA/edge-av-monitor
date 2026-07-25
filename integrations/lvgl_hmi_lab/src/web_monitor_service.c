#define _POSIX_C_SOURCE 200809L

#include "web_monitor_service.h"

#include "recording_catalog.h"
#include "serial_comm.h"
#include "v4l2_camera.h"
#include "web_monitor_page.h"
#include "web_recording_api.h"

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
#define WEB_TARGET_CAPACITY 512u
#define WEB_CAMERA_DEVICE_CAPACITY 128u
#define WEB_DOWNLOAD_QUEUE_CAPACITY 2u
#define WEB_DOWNLOAD_CHUNK_SIZE (64u * 1024u)
#define WEB_SNAPSHOT_WIDTH 640
#define WEB_SNAPSHOT_HEIGHT 360
#define WEB_SNAPSHOT_PIXELS (WEB_SNAPSHOT_WIDTH * WEB_SNAPSHOT_HEIGHT)

typedef struct {
    int client_fd;
    int file_fd;
    uint64_t size_bytes;
    char filename[RECORDING_CATALOG_NAME_CAPACITY];
} web_download_job_t;

typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t download_wakeup;
    pthread_t thread;
    pthread_t download_thread;
    bool running;
    bool download_running;
    bool stop_requested;
    int listener_fd;
    uint16_t port;
    char camera_device[WEB_CAMERA_DEVICE_CAPACITY];
    int camera_width;
    int camera_height;
    web_download_job_t download_queue[WEB_DOWNLOAD_QUEUE_CAPACITY];
    size_t download_head;
    size_t download_tail;
    size_t download_count;
} web_monitor_service_t;

static web_monitor_service_t service = {
    .lock = PTHREAD_MUTEX_INITIALIZER,
    .download_wakeup = PTHREAD_COND_INITIALIZER,
    .listener_fd = -1
};
static bool cleanup_registered;
static uint16_t web_snapshot_pixels[WEB_SNAPSHOT_PIXELS];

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
        (void)send_all(fd, body, body_length);
    }
}

static void send_text_error(int fd, const char *status, const char *message)
{
    send_response(fd,
                  status,
                  "text/plain; charset=utf-8",
                  message,
                  strlen(message));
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
        send_text_error(fd, "500 Internal Server Error", "state unavailable");
        return;
    }
    send_response(fd,
                  "200 OK",
                  "application/json; charset=utf-8",
                  json,
                  (size_t)length);
}

static void send_recordings_json(int fd, const char *target)
{
    recording_filter_t filter;
    unsigned int page_number = 0u;
    if(!web_recording_parse_list_target(target, &filter, &page_number)) {
        send_text_error(fd, "400 Bad Request", "invalid recording query");
        return;
    }

    recording_catalog_page_t page;
    recording_catalog_result_t result = recording_catalog_get_page(
        filter, page_number, &page);
    if(result == RECORDING_CATALOG_INVALID) {
        send_text_error(fd, "400 Bad Request", "invalid recording query");
        return;
    }
    if(result != RECORDING_CATALOG_OK) {
        send_text_error(fd,
                        "503 Service Unavailable",
                        "recording catalog unavailable");
        return;
    }

    char json[WEB_RECORDING_JSON_CAPACITY];
    size_t length = 0u;
    if(!web_recording_format_page_json(&page, json, &length)) {
        send_text_error(fd,
                        "500 Internal Server Error",
                        "recording response too large");
        return;
    }
    send_response(fd,
                  "200 OK",
                  "application/json; charset=utf-8",
                  json,
                  length);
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
        send_text_error(fd, "503 Service Unavailable", "camera unavailable");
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

static bool enqueue_download(int client_fd,
                             int file_fd,
                             uint64_t size_bytes,
                             const char *filename)
{
    pthread_mutex_lock(&service.lock);
    if(service.stop_requested
       || service.download_count == WEB_DOWNLOAD_QUEUE_CAPACITY) {
        pthread_mutex_unlock(&service.lock);
        return false;
    }
    web_download_job_t *job = &service.download_queue[service.download_tail];
    memset(job, 0, sizeof(*job));
    job->client_fd = client_fd;
    job->file_fd = file_fd;
    job->size_bytes = size_bytes;
    size_t length = strlen(filename);
    if(length >= sizeof(job->filename)) {
        pthread_mutex_unlock(&service.lock);
        return false;
    }
    memcpy(job->filename, filename, length + 1u);
    service.download_tail =
        (service.download_tail + 1u) % WEB_DOWNLOAD_QUEUE_CAPACITY;
    service.download_count++;
    pthread_cond_signal(&service.download_wakeup);
    pthread_mutex_unlock(&service.lock);
    return true;
}

static bool dequeue_download(web_download_job_t *job)
{
    pthread_mutex_lock(&service.lock);
    while(service.download_count == 0u && !service.stop_requested) {
        pthread_cond_wait(&service.download_wakeup, &service.lock);
    }
    if(service.download_count == 0u && service.stop_requested) {
        pthread_mutex_unlock(&service.lock);
        return false;
    }
    *job = service.download_queue[service.download_head];
    service.download_head =
        (service.download_head + 1u) % WEB_DOWNLOAD_QUEUE_CAPACITY;
    service.download_count--;
    pthread_mutex_unlock(&service.lock);
    return true;
}

static void stream_download(const web_download_job_t *job)
{
    struct timeval timeout = {.tv_sec = 10, .tv_usec = 0};
    (void)setsockopt(job->client_fd,
                     SOL_SOCKET,
                     SO_SNDTIMEO,
                     &timeout,
                     sizeof(timeout));

    char header[512];
    int header_length = snprintf(
        header,
        sizeof(header),
        "HTTP/1.1 200 OK\r\nContent-Type: video/x-matroska\r\n"
        "Content-Disposition: attachment; filename=\"%s\"\r\n"
        "Content-Length: %llu\r\nCache-Control: no-store\r\n"
        "Connection: close\r\n\r\n",
        job->filename,
        (unsigned long long)job->size_bytes);
    if(header_length <= 0 || (size_t)header_length >= sizeof(header)
       || !send_all(job->client_fd, header, (size_t)header_length)) {
        return;
    }

    unsigned char buffer[WEB_DOWNLOAD_CHUNK_SIZE];
    uint64_t remaining = job->size_bytes;
    while(remaining > 0u && !should_stop()) {
        size_t wanted = remaining < sizeof(buffer)
            ? (size_t)remaining
            : sizeof(buffer);
        ssize_t received = read(job->file_fd, buffer, wanted);
        if(received < 0 && errno == EINTR) {
            continue;
        }
        if(received <= 0
           || !send_all(job->client_fd, buffer, (size_t)received)) {
            break;
        }
        remaining -= (uint64_t)received;
    }
}

static void *download_worker(void *context)
{
    (void)context;
    web_download_job_t job;
    while(dequeue_download(&job)) {
        stream_download(&job);
        close(job.file_fd);
        close(job.client_fd);
    }
    return NULL;
}

static bool handle_download(int client_fd, const char *target)
{
    char filename[RECORDING_CATALOG_NAME_CAPACITY];
    if(!web_recording_parse_download_target(target, filename)) {
        send_text_error(client_fd, "400 Bad Request", "invalid recording name");
        return false;
    }

    int file_fd = -1;
    uint64_t size_bytes = 0u;
    recording_catalog_result_t result = recording_catalog_open_download(
        filename, &file_fd, &size_bytes);
    if(result == RECORDING_CATALOG_INVALID) {
        send_text_error(client_fd, "400 Bad Request", "invalid recording name");
        return false;
    }
    if(result == RECORDING_CATALOG_NOT_FOUND) {
        send_text_error(client_fd, "404 Not Found", "recording not found");
        return false;
    }
    if(result != RECORDING_CATALOG_OK) {
        send_text_error(client_fd,
                        "503 Service Unavailable",
                        "recording catalog unavailable");
        return false;
    }
    if(!enqueue_download(client_fd, file_fd, size_bytes, filename)) {
        close(file_fd);
        send_text_error(client_fd,
                        "503 Service Unavailable",
                        "download queue full");
        return false;
    }
    return true;
}

static bool handle_client(int client_fd)
{
    struct timeval timeout = {.tv_sec = 2, .tv_usec = 0};
    (void)setsockopt(client_fd,
                     SOL_SOCKET,
                     SO_RCVTIMEO,
                     &timeout,
                     sizeof(timeout));
    (void)setsockopt(client_fd,
                     SOL_SOCKET,
                     SO_SNDTIMEO,
                     &timeout,
                     sizeof(timeout));

    char request[WEB_REQUEST_CAPACITY];
    ssize_t received = recv(client_fd, request, sizeof(request) - 1u, 0);
    if(received <= 0) {
        return false;
    }
    request[received] = '\0';

    char *line_end = strstr(request, "\r\n");
    if(line_end == NULL) {
        send_text_error(client_fd, "400 Bad Request", "malformed request");
        return false;
    }
    *line_end = '\0';

    char method[8];
    char target[WEB_TARGET_CAPACITY];
    char version[16];
    char extra;
    if(sscanf(request, "%7s %511s %15s %c",
              method,
              target,
              version,
              &extra) != 3
       || (strcmp(version, "HTTP/1.1") != 0
           && strcmp(version, "HTTP/1.0") != 0)) {
        send_text_error(client_fd, "400 Bad Request", "malformed request");
        return false;
    }
    if(strcmp(method, "GET") != 0) {
        send_text_error(client_fd, "405 Method Not Allowed", "GET required");
        return false;
    }

    if(strcmp(target, "/api/state") == 0) {
        send_state_json(client_fd);
    } else if(strcmp(target, "/snapshot.bmp") == 0
              || strncmp(target, "/snapshot.bmp?", 14u) == 0) {
        send_snapshot_bmp(client_fd);
    } else if(strncmp(target, "/api/recordings", 15u) == 0) {
        send_recordings_json(client_fd, target);
    } else if(strncmp(target, "/recordings/", 12u) == 0) {
        return handle_download(client_fd, target);
    } else if(strcmp(target, "/") == 0) {
        send_response(client_fd,
                      "200 OK",
                      "text/html; charset=utf-8",
                      web_monitor_page,
                      web_monitor_page_length);
    } else {
        send_text_error(client_fd, "404 Not Found", "not found");
    }
    return false;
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
        bool transferred = handle_client(client_fd);
        if(!transferred) {
            close(client_fd);
        }
    }

    close(service.listener_fd);
    pthread_mutex_lock(&service.lock);
    service.listener_fd = -1;
    pthread_mutex_unlock(&service.lock);
    return NULL;
}

static int create_listener(uint16_t port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if(fd < 0) {
        return -1;
    }

    int reuse = 1;
    (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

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

static void close_queued_downloads_locked(void)
{
    while(service.download_count > 0u) {
        web_download_job_t *job =
            &service.download_queue[service.download_head];
        close(job->file_fd);
        close(job->client_fd);
        service.download_head =
            (service.download_head + 1u) % WEB_DOWNLOAD_QUEUE_CAPACITY;
        service.download_count--;
    }
}

bool web_monitor_service_init(uint16_t port,
                              const char *camera_device,
                              int camera_width,
                              int camera_height,
                              const char *recording_directory,
                              const char *event_log_path)
{
    if(port == 0u || camera_device == NULL || recording_directory == NULL
       || event_log_path == NULL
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

    if(!recording_catalog_init(recording_directory, event_log_path)) {
        return false;
    }
    int listener_fd = create_listener(port);
    if(listener_fd < 0) {
        recording_catalog_shutdown();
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
    service.download_head = 0u;
    service.download_tail = 0u;
    service.download_count = 0u;
    pthread_mutex_unlock(&service.lock);

    int download_result = pthread_create(&service.download_thread,
                                         NULL,
                                         download_worker,
                                         NULL);
    if(download_result != 0) {
        close(listener_fd);
        service.listener_fd = -1;
        recording_catalog_shutdown();
        return false;
    }
    pthread_mutex_lock(&service.lock);
    service.download_running = true;
    pthread_mutex_unlock(&service.lock);

    int web_result = pthread_create(&service.thread, NULL, web_worker, NULL);
    if(web_result != 0) {
        pthread_mutex_lock(&service.lock);
        service.stop_requested = true;
        pthread_cond_broadcast(&service.download_wakeup);
        pthread_mutex_unlock(&service.lock);
        pthread_join(service.download_thread, NULL);
        pthread_mutex_lock(&service.lock);
        service.download_running = false;
        pthread_mutex_unlock(&service.lock);
        close(listener_fd);
        service.listener_fd = -1;
        recording_catalog_shutdown();
        return false;
    }
    pthread_mutex_lock(&service.lock);
    service.running = true;
    pthread_mutex_unlock(&service.lock);

    if(!cleanup_registered) {
        atexit(web_monitor_service_shutdown);
        cleanup_registered = true;
    }
    return true;
}

void web_monitor_service_shutdown(void)
{
    pthread_mutex_lock(&service.lock);
    if(!service.running && !service.download_running) {
        pthread_mutex_unlock(&service.lock);
        return;
    }
    service.stop_requested = true;
    close_queued_downloads_locked();
    pthread_cond_broadcast(&service.download_wakeup);
    pthread_t thread = service.thread;
    pthread_t download_thread = service.download_thread;
    bool join_web = service.running;
    bool join_download = service.download_running;
    pthread_mutex_unlock(&service.lock);

    if(join_web) {
        pthread_join(thread, NULL);
    }
    if(join_download) {
        pthread_join(download_thread, NULL);
    }

    pthread_mutex_lock(&service.lock);
    service.running = false;
    service.download_running = false;
    pthread_mutex_unlock(&service.lock);
    recording_catalog_shutdown();
}
