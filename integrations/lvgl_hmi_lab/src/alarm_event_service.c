#define _POSIX_C_SOURCE 200809L

#include "alarm_event_service.h"

#include "alarm_video_recorder.h"
#include "v4l2_camera.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define EVENT_QUEUE_CAPACITY 8u
#define EVENT_PATH_CAPACITY 384u
#define EVENT_CAMERA_DEVICE_CAPACITY 128u
#define ALARM_VIDEO_FPS 5u
#define ALARM_VIDEO_DURATION_SECONDS 10u
#define ALARM_VIDEO_FRAME_COUNT \
    (ALARM_VIDEO_FPS * ALARM_VIDEO_DURATION_SECONDS)
#define ALARM_VIDEO_MAX_FILES 20u
#define ALARM_AUDIO_DEVICE "plughw:CARD=Camera,DEV=0"

typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t wakeup;
    pthread_t thread;
    bool running;
    bool stop_requested;
    alarm_event_t queue[EVENT_QUEUE_CAPACITY];
    size_t head;
    size_t tail;
    size_t count;
    unsigned int next_event_id;
    char directory[EVENT_PATH_CAPACITY];
    char camera_device[EVENT_CAMERA_DEVICE_CAPACITY];
    int camera_width;
    int camera_height;
} alarm_event_service_t;

static alarm_event_service_t service = {
    .lock = PTHREAD_MUTEX_INITIALIZER,
    .wakeup = PTHREAD_COND_INITIALIZER
};
static bool cleanup_registered;

static bool create_directory_tree(const char *directory)
{
    size_t length = strlen(directory);
    if(length == 0u || length >= EVENT_PATH_CAPACITY) {
        return false;
    }

    char path[EVENT_PATH_CAPACITY];
    memcpy(path, directory, length + 1u);

    for(size_t i = 1u; i <= length; ++i) {
        if(path[i] != '/' && path[i] != '\0') {
            continue;
        }

        char saved = path[i];
        path[i] = '\0';
        if(mkdir(path, 0755) != 0 && errno != EEXIST) {
            return false;
        }
        path[i] = saved;
    }
    return true;
}

static bool pop_event(alarm_event_t *event, unsigned int *event_id)
{
    pthread_mutex_lock(&service.lock);
    while(service.count == 0u && !service.stop_requested) {
        pthread_cond_wait(&service.wakeup, &service.lock);
    }

    if(service.count == 0u && service.stop_requested) {
        pthread_mutex_unlock(&service.lock);
        return false;
    }

    *event = service.queue[service.head];
    service.head = (service.head + 1u) % EVENT_QUEUE_CAPACITY;
    service.count--;
    *event_id = service.next_event_id++;
    pthread_mutex_unlock(&service.lock);
    return true;
}

static void save_event(const alarm_event_t *event, unsigned int event_id)
{
    time_t now = time(NULL);
    struct tm local_time;
    if(localtime_r(&now, &local_time) == NULL) {
        memset(&local_time, 0, sizeof(local_time));
    }

    char timestamp[32];
    strftime(timestamp, sizeof(timestamp), "%Y-%m-%d_%H-%M-%S", &local_time);

    char snapshot_name[96];
    snprintf(snapshot_name, sizeof(snapshot_name),
             "alarm-%s-%04u.ppm", timestamp, event_id);

    char snapshot_path[EVENT_PATH_CAPACITY];
    snprintf(snapshot_path, sizeof(snapshot_path),
             "%s/%s", service.directory, snapshot_name);

    bool snapshot_ok = v4l2_camera_save_snapshot_ppm(
        service.camera_device,
        service.camera_width,
        service.camera_height,
        snapshot_path);
    char snapshot_status[256];
    snprintf(snapshot_status,
             sizeof(snapshot_status),
             "%s",
             snapshot_ok ? "ok" : v4l2_camera_last_error());

    char video_name[96] = {0};
    int video_name_length = snprintf(video_name,
                                     sizeof(video_name),
                                     "alarm-%s-%04u.mkv",
                                     timestamp,
                                     event_id);

    char video_temporary_path[EVENT_PATH_CAPACITY] = {0};
    char video_final_path[EVENT_PATH_CAPACITY] = {0};
    int temporary_path_length = -1;
    int final_path_length = -1;
    if(video_name_length > 0
       && (size_t)video_name_length < sizeof(video_name)) {
        temporary_path_length = snprintf(video_temporary_path,
                                         sizeof(video_temporary_path),
                                         "%s/%s.part",
                                         service.directory,
                                         video_name);
        final_path_length = snprintf(video_final_path,
                                     sizeof(video_final_path),
                                     "%s/%s",
                                     service.directory,
                                     video_name);
    }

    alarm_recording_result_t recording_result = {
        .video_result = ALARM_VIDEO_INVALID_ARGUMENT,
        .audio_result = ALARM_AUDIO_NOT_ATTEMPTED
    };
    if(video_name_length > 0
       && (size_t)video_name_length < sizeof(video_name)
       && temporary_path_length > 0
       && (size_t)temporary_path_length < sizeof(video_temporary_path)
       && final_path_length > 0
       && (size_t)final_path_length < sizeof(video_final_path)) {
        /*
         * 录像在事件后台线程内同步完成。model/LVGL 主线程只负责投递事件，
         * 因此 10 秒编码和磁盘收尾不会冻结界面或阻塞串口状态更新。
         */
        recording_result = alarm_video_record(service.directory,
                                              service.camera_device,
                                              ALARM_AUDIO_DEVICE,
                                              service.camera_width,
                                              service.camera_height,
                                              ALARM_VIDEO_FPS,
                                              ALARM_VIDEO_FRAME_COUNT,
                                              video_temporary_path,
                                              video_final_path);
    }

    if(recording_result.video_result == ALARM_VIDEO_OK) {
        /* 旧 AVI 与新 MKV 共用同一保留上限，升级后不会让历史录像无限占用存储空间。 */
        alarm_video_prune_oldest(
            service.directory, ALARM_VIDEO_MAX_FILES);
    }

    bool audio_included = recording_result.video_result == ALARM_VIDEO_OK
                       && recording_result.audio_result == ALARM_AUDIO_OK;

    char log_path[EVENT_PATH_CAPACITY];
    snprintf(log_path, sizeof(log_path), "%s/events.log", service.directory);
    FILE *log = fopen(log_path, "a");
    if(log != NULL) {
        fprintf(log,
                "%s ALARM temp=%d.%dC threshold=%d.%dC light=%u "
                "mode=%s buzzer=%u faults=0x%04X snapshot=%s result=%s "
                "video=%s video_result=%s audio=%u audio_result=%s\n",
                timestamp,
                event->temperature_x10 / 10,
                abs(event->temperature_x10 % 10),
                event->threshold_x10 / 10,
                abs(event->threshold_x10 % 10),
                (unsigned int)event->light_adc,
                event->mode_auto ? "AUTO" : "MANUAL",
                (unsigned int)event->buzzer_active,
                (unsigned int)event->fault_flags,
                snapshot_name,
                snapshot_ok ? "OK" : "FAIL",
                recording_result.video_result == ALARM_VIDEO_OK
                    ? video_name : "NONE",
                alarm_video_result_name(recording_result.video_result),
                audio_included ? 1u : 0u,
                alarm_audio_result_name(recording_result.audio_result));
        fclose(log);
    }

    printf("alarm event saved: %s snapshot=%s video=%s audio=%s\n",
           snapshot_name,
           snapshot_status,
           alarm_video_result_name(recording_result.video_result),
           alarm_audio_result_name(recording_result.audio_result));
    fflush(stdout);
}

static void *event_worker(void *context)
{
    (void)context;
    alarm_event_t event;
    unsigned int event_id;

    while(pop_event(&event, &event_id)) {
        save_event(&event, event_id);
    }
    return NULL;
}

bool alarm_event_service_init(const char *directory,
                              const char *camera_device,
                              int camera_width,
                              int camera_height)
{
    if(directory == NULL || camera_device == NULL
       || camera_width <= 0 || camera_height <= 0
       || strlen(directory) >= sizeof(service.directory)
       || strlen(camera_device) >= sizeof(service.camera_device)) {
        return false;
    }

    pthread_mutex_lock(&service.lock);
    if(service.running) {
        pthread_mutex_unlock(&service.lock);
        return true;
    }
    pthread_mutex_unlock(&service.lock);

    if(!create_directory_tree(directory)) {
        return false;
    }

    pthread_mutex_lock(&service.lock);
    memcpy(service.directory, directory, strlen(directory) + 1u);
    memcpy(service.camera_device,
           camera_device,
           strlen(camera_device) + 1u);
    service.camera_width = camera_width;
    service.camera_height = camera_height;
    service.stop_requested = false;
    service.head = 0u;
    service.tail = 0u;
    service.count = 0u;
    service.next_event_id = 1u;

    int result = pthread_create(&service.thread, NULL, event_worker, NULL);
    if(result == 0) {
        service.running = true;
    }
    pthread_mutex_unlock(&service.lock);

    if(result != 0) {
        return false;
    }
    if(!cleanup_registered) {
        atexit(alarm_event_service_shutdown);
        cleanup_registered = true;
    }
    return true;
}

void alarm_event_service_shutdown(void)
{
    pthread_mutex_lock(&service.lock);
    if(!service.running) {
        pthread_mutex_unlock(&service.lock);
        return;
    }
    service.stop_requested = true;
    pthread_cond_broadcast(&service.wakeup);
    pthread_t thread = service.thread;
    pthread_mutex_unlock(&service.lock);

    pthread_join(thread, NULL);

    pthread_mutex_lock(&service.lock);
    service.running = false;
    pthread_mutex_unlock(&service.lock);
}

bool alarm_event_service_record(const alarm_event_t *event)
{
    if(event == NULL) {
        return false;
    }

    pthread_mutex_lock(&service.lock);
    if(!service.running || service.stop_requested
       || service.count == EVENT_QUEUE_CAPACITY) {
        pthread_mutex_unlock(&service.lock);
        return false;
    }

    service.queue[service.tail] = *event;
    service.tail = (service.tail + 1u) % EVENT_QUEUE_CAPACITY;
    service.count++;
    pthread_cond_signal(&service.wakeup);
    pthread_mutex_unlock(&service.lock);
    return true;
}
