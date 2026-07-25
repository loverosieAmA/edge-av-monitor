#define _POSIX_C_SOURCE 200809L

#include "recording_service.h"

#include "event_log.h"
#include "recording_encoder.h"

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#define RECORDING_PATH_CAPACITY 512u
#define RECORDING_DEVICE_CAPACITY 128u
#define RECORDING_MIN_FREE_BYTES (100ull * 1024ull * 1024ull)

typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t wakeup;
    pthread_t thread;
    bool running;
    bool stop_requested;
    bool cleanup_registered;

    char directory[RECORDING_PATH_CAPACITY];
    char event_log_path[RECORDING_PATH_CAPACITY];
    char camera_device[RECORDING_DEVICE_CAPACITY];
    char audio_device[RECORDING_DEVICE_CAPACITY];
    int width;
    int height;
    unsigned int fps;
    unsigned int manual_limit_seconds;
    unsigned int alarm_duration_seconds;
    size_t maximum_files;

    recording_state_t state;
    unsigned int active_reasons;
    unsigned int reason_history;
    bool manual_deadline_set;
    struct timespec session_started;
    struct timespec manual_deadline;
    struct timespec alarm_deadline;
    uint64_t session_id;
    uint64_t next_session_id;
    unsigned int next_file_sequence;
    char filename[RECORDING_FILENAME_CAPACITY];
    char temporary_path[RECORDING_PATH_CAPACITY];
    char final_path[RECORDING_PATH_CAPACITY];

    recording_result_t last_result;
    recording_audio_result_t last_audio_result;
    recording_completion_t last_completion;
} recording_service_t;

static recording_service_t service = {
    .lock = PTHREAD_MUTEX_INITIALIZER,
    .wakeup = PTHREAD_COND_INITIALIZER,
    .state = RECORDING_STATE_IDLE,
    .last_result = RECORDING_RESULT_NONE,
    .last_audio_result = RECORDING_AUDIO_NOT_ATTEMPTED
};

static struct timespec monotonic_now(void)
{
    struct timespec now = {0};
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return now;
}

static struct timespec realtime_now(void)
{
    struct timespec now = {0};
    (void)clock_gettime(CLOCK_REALTIME, &now);
    return now;
}

static struct timespec add_seconds(struct timespec value,
                                   unsigned int seconds)
{
    value.tv_sec += (time_t)seconds;
    return value;
}

static bool deadline_reached(struct timespec now, struct timespec deadline)
{
    return now.tv_sec > deadline.tv_sec
        || (now.tv_sec == deadline.tv_sec && now.tv_nsec >= deadline.tv_nsec);
}

static unsigned int elapsed_seconds(struct timespec start,
                                    struct timespec end)
{
    time_t seconds = end.tv_sec - start.tv_sec;
    if(end.tv_nsec < start.tv_nsec) {
        seconds--;
    }
    if(seconds <= 0) {
        return 0u;
    }
    if((uint64_t)seconds > (uint64_t)UINT_MAX) {
        return UINT_MAX;
    }
    return (unsigned int)seconds;
}

static unsigned int seconds_remaining(struct timespec now,
                                      struct timespec deadline)
{
    if(deadline_reached(now, deadline)) {
        return 0u;
    }

    time_t seconds = deadline.tv_sec - now.tv_sec;
    if(deadline.tv_nsec > now.tv_nsec) {
        seconds++;
    }
    if((uint64_t)seconds > (uint64_t)UINT_MAX) {
        return UINT_MAX;
    }
    return (unsigned int)seconds;
}

static bool copy_text(char *destination,
                      size_t capacity,
                      const char *source)
{
    if(destination == NULL || source == NULL) {
        return false;
    }
    size_t length = strlen(source);
    if(length >= capacity) {
        return false;
    }
    memcpy(destination, source, length + 1u);
    return true;
}

static bool create_directory_tree(const char *directory)
{
    size_t length = strlen(directory);
    if(length == 0u || length >= RECORDING_PATH_CAPACITY) {
        return false;
    }

    char path[RECORDING_PATH_CAPACITY];
    memcpy(path, directory, length + 1u);
    for(size_t index = 1u; index <= length; ++index) {
        if(path[index] != '/' && path[index] != '\0') {
            continue;
        }
        char saved = path[index];
        path[index] = '\0';
        if(mkdir(path, 0755) != 0 && errno != EEXIST) {
            return false;
        }
        path[index] = saved;
    }
    return true;
}

static bool has_suffix(const char *name, const char *suffix)
{
    size_t name_length = strlen(name);
    size_t suffix_length = strlen(suffix);
    return name_length > suffix_length
        && strcmp(name + name_length - suffix_length, suffix) == 0;
}

static bool is_recording_file(const char *name)
{
    bool known_prefix = strncmp(name, "alarm-", 6u) == 0
                     || strncmp(name, "manual-", 7u) == 0;
    return known_prefix
        && (has_suffix(name, ".avi") || has_suffix(name, ".mkv"));
}

static unsigned int parse_file_sequence(const char *name)
{
    const char *dash = strrchr(name, '-');
    const char *dot = strrchr(name, '.');
    if(dash == NULL || dot == NULL || dash + 1 >= dot) {
        return 0u;
    }

    char number[32];
    size_t length = (size_t)(dot - (dash + 1));
    if(length == 0u || length >= sizeof(number)) {
        return 0u;
    }
    memcpy(number, dash + 1, length);
    number[length] = '\0';

    char *end = NULL;
    unsigned long value = strtoul(number, &end, 10);
    if(end == number || *end != '\0' || value > UINT_MAX) {
        return 0u;
    }
    return (unsigned int)value;
}

static unsigned int find_highest_file_sequence(const char *directory)
{
    DIR *stream = opendir(directory);
    if(stream == NULL) {
        return 0u;
    }

    unsigned int highest = 0u;
    struct dirent *entry;
    while((entry = readdir(stream)) != NULL) {
        if(!is_recording_file(entry->d_name)) {
            continue;
        }
        unsigned int value = parse_file_sequence(entry->d_name);
        if(value > highest) {
            highest = value;
        }
    }
    closedir(stream);
    return highest;
}

static bool has_recording_space(const char *directory)
{
    struct statvfs filesystem;
    if(statvfs(directory, &filesystem) != 0) {
        return false;
    }
    uint64_t available = (uint64_t)filesystem.f_bavail
                       * (uint64_t)filesystem.f_frsize;
    return available >= RECORDING_MIN_FREE_BYTES;
}

static void prune_oldest_recordings(const char *directory,
                                    size_t maximum_files)
{
    for(;;) {
        DIR *stream = opendir(directory);
        if(stream == NULL) {
            return;
        }

        size_t count = 0u;
        bool oldest_set = false;
        time_t oldest_time = 0;
        char oldest_name[RECORDING_FILENAME_CAPACITY] = {0};
        struct dirent *entry;
        while((entry = readdir(stream)) != NULL) {
            if(!is_recording_file(entry->d_name)) {
                continue;
            }

            char path[RECORDING_PATH_CAPACITY];
            int length = snprintf(path,
                                  sizeof(path),
                                  "%s/%s",
                                  directory,
                                  entry->d_name);
            struct stat file_stat;
            if(length <= 0 || (size_t)length >= sizeof(path)
               || stat(path, &file_stat) != 0
               || !S_ISREG(file_stat.st_mode)) {
                continue;
            }

            count++;
            if(!oldest_set || file_stat.st_mtime < oldest_time
               || (file_stat.st_mtime == oldest_time
                   && strcmp(entry->d_name, oldest_name) < 0)) {
                if(copy_text(oldest_name,
                             sizeof(oldest_name),
                             entry->d_name)) {
                    oldest_time = file_stat.st_mtime;
                    oldest_set = true;
                }
            }
        }
        closedir(stream);

        if(count <= maximum_files || !oldest_set) {
            return;
        }

        char oldest_path[RECORDING_PATH_CAPACITY];
        int length = snprintf(oldest_path,
                              sizeof(oldest_path),
                              "%s/%s",
                              directory,
                              oldest_name);
        if(length <= 0 || (size_t)length >= sizeof(oldest_path)
           || unlink(oldest_path) != 0) {
            return;
        }
    }
}

static recording_result_t map_encoder_result(
    recording_encoder_result_t result)
{
    switch(result) {
        case RECORDING_ENCODER_OK: return RECORDING_RESULT_OK;
        case RECORDING_ENCODER_INVALID_ARGUMENT:
            return RECORDING_RESULT_INVALID_ARGUMENT;
        case RECORDING_ENCODER_ALLOC_FAILED:
            return RECORDING_RESULT_ALLOC_FAILED;
        case RECORDING_ENCODER_PIPE_FAILED:
            return RECORDING_RESULT_PIPE_FAILED;
        case RECORDING_ENCODER_FORK_FAILED:
            return RECORDING_RESULT_FORK_FAILED;
        case RECORDING_ENCODER_FFMPEG_START_FAILED:
            return RECORDING_RESULT_FFMPEG_START_FAILED;
        case RECORDING_ENCODER_CAPTURE_FAILED:
            return RECORDING_RESULT_CAPTURE_FAILED;
        case RECORDING_ENCODER_WRITE_FAILED:
            return RECORDING_RESULT_WRITE_FAILED;
        case RECORDING_ENCODER_PROCESS_FAILED:
            return RECORDING_RESULT_ENCODER_FAILED;
        case RECORDING_ENCODER_RENAME_FAILED:
            return RECORDING_RESULT_RENAME_FAILED;
        default: return RECORDING_RESULT_ENCODER_FAILED;
    }
}

static void refresh_reasons_locked(struct timespec now)
{
    if((service.active_reasons & RECORDING_REASON_MANUAL) != 0u
       && service.manual_deadline_set
       && deadline_reached(now, service.manual_deadline)) {
        service.active_reasons &= ~RECORDING_REASON_MANUAL;
    }
    if((service.active_reasons & RECORDING_REASON_ALARM) != 0u
       && deadline_reached(now, service.alarm_deadline)) {
        service.active_reasons &= ~RECORDING_REASON_ALARM;
    }
}

static bool encoder_should_continue(void *context)
{
    (void)context;
    pthread_mutex_lock(&service.lock);
    struct timespec now = monotonic_now();
    refresh_reasons_locked(now);
    if(service.stop_requested) {
        service.active_reasons = RECORDING_REASON_NONE;
    }
    bool keep_recording = service.active_reasons != RECORDING_REASON_NONE;
    if(!keep_recording) {
        service.state = RECORDING_STATE_FINALIZING;
    }
    pthread_mutex_unlock(&service.lock);
    return keep_recording;
}

static bool build_session_paths_locked(const char *prefix)
{
    time_t wall_time = time(NULL);
    struct tm local_time;
    if(localtime_r(&wall_time, &local_time) == NULL) {
        return false;
    }

    char timestamp[32];
    if(strftime(timestamp,
                sizeof(timestamp),
                "%Y-%m-%d_%H-%M-%S",
                &local_time) == 0u) {
        return false;
    }

    service.next_file_sequence++;
    if(service.next_file_sequence == 0u) {
        service.next_file_sequence = 1u;
    }
    int name_length = snprintf(service.filename,
                               sizeof(service.filename),
                               "%s-%s-%04u.mkv",
                               prefix,
                               timestamp,
                               service.next_file_sequence);
    if(name_length <= 0
       || (size_t)name_length >= sizeof(service.filename)) {
        return false;
    }

    int final_length = snprintf(service.final_path,
                                sizeof(service.final_path),
                                "%s/%s",
                                service.directory,
                                service.filename);
    int temporary_length = snprintf(service.temporary_path,
                                    sizeof(service.temporary_path),
                                    "%s.part",
                                    service.final_path);
    return final_length > 0
        && (size_t)final_length < sizeof(service.final_path)
        && temporary_length > 0
        && (size_t)temporary_length < sizeof(service.temporary_path);
}

static recording_result_t create_session_locked(const char *prefix,
                                                unsigned int reason)
{
    if(!build_session_paths_locked(prefix)) {
        return RECORDING_RESULT_INVALID_ARGUMENT;
    }

    service.next_session_id++;
    if(service.next_session_id == 0u) {
        service.next_session_id = 1u;
    }
    service.session_id = service.next_session_id;
    service.active_reasons = reason;
    service.reason_history = reason;
    service.session_started = monotonic_now();
    service.manual_deadline_set = false;
    if((reason & RECORDING_REASON_MANUAL) != 0u) {
        service.manual_deadline = add_seconds(
            service.session_started, service.manual_limit_seconds);
        service.manual_deadline_set = true;
    }
    if((reason & RECORDING_REASON_ALARM) != 0u) {
        service.alarm_deadline = add_seconds(
            service.session_started, service.alarm_duration_seconds);
    }
    service.last_result = RECORDING_RESULT_NONE;
    service.last_audio_result = RECORDING_AUDIO_NOT_ATTEMPTED;
    service.state = RECORDING_STATE_STARTING;
    pthread_cond_broadcast(&service.wakeup);
    return RECORDING_RESULT_OK;
}

static const char *reason_name(unsigned int reasons)
{
    if(reasons == (RECORDING_REASON_MANUAL | RECORDING_REASON_ALARM)) {
        return "MANUAL+ALARM";
    }
    if((reasons & RECORDING_REASON_MANUAL) != 0u) {
        return "MANUAL";
    }
    if((reasons & RECORDING_REASON_ALARM) != 0u) {
        return "ALARM";
    }
    return "NONE";
}

static bool append_completion_log(const recording_completion_t *completion)
{
    time_t wall_time = time(NULL);
    struct tm local_time;
    if(localtime_r(&wall_time, &local_time) == NULL) {
        return false;
    }

    char timestamp[32];
    if(strftime(timestamp,
                sizeof(timestamp),
                "%Y-%m-%d_%H-%M-%S",
                &local_time) == 0u) {
        return false;
    }

    bool video_ok = completion->video_result == RECORDING_RESULT_OK;
    bool audio_ok = completion->audio_result == RECORDING_AUDIO_OK;
    char line[512];
    int length = snprintf(
        line,
        sizeof(line),
        "%s RECORDING reason=%s video=%s video_result=%s "
        "audio=%u audio_result=%s duration=%u",
        timestamp,
        reason_name(completion->reason_history),
        video_ok ? completion->filename : "NONE",
        recording_result_name(completion->video_result),
        audio_ok ? 1u : 0u,
        recording_audio_result_name(completion->audio_result),
        completion->duration_seconds);
    return length > 0 && (size_t)length < sizeof(line)
        && event_log_append_line(service.event_log_path, line);
}

static void publish_completion(recording_result_t video_result,
                               recording_audio_result_t audio_result)
{
    pthread_mutex_lock(&service.lock);
    service.state = RECORDING_STATE_FINALIZING;
    recording_completion_t completion = {
        .session_id = service.session_id,
        .reason_history = service.reason_history,
        .duration_seconds = elapsed_seconds(service.session_started,
                                            monotonic_now()),
        .video_result = video_result,
        .audio_result = audio_result
    };
    (void)copy_text(completion.filename,
                    sizeof(completion.filename),
                    service.filename);
    pthread_mutex_unlock(&service.lock);

    if(video_result == RECORDING_RESULT_OK) {
        prune_oldest_recordings(service.directory, service.maximum_files);
    }
    bool log_ok = append_completion_log(&completion);

    pthread_mutex_lock(&service.lock);
    service.last_completion = completion;
    service.last_result = log_ok
        ? video_result : RECORDING_RESULT_LOG_FAILED;
    service.last_audio_result = audio_result;
    service.active_reasons = RECORDING_REASON_NONE;
    service.state = RECORDING_STATE_IDLE;
    pthread_cond_broadcast(&service.wakeup);
    pthread_mutex_unlock(&service.lock);
}

static void run_current_session(void)
{
    if(!has_recording_space(service.directory)) {
        publish_completion(RECORDING_RESULT_NO_SPACE,
                           RECORDING_AUDIO_NOT_ATTEMPTED);
        return;
    }

    pthread_mutex_lock(&service.lock);
    service.state = RECORDING_STATE_RECORDING;
    pthread_mutex_unlock(&service.lock);

    recording_encoder_config_t config = {
        .camera_device = service.camera_device,
        .audio_device = service.audio_device,
        .width = service.width,
        .height = service.height,
        .fps = service.fps,
        .temporary_path = service.temporary_path,
        .final_path = service.final_path,
        .include_audio = true,
        .should_continue = encoder_should_continue,
        .continue_context = NULL
    };

    recording_encoder_result_t encoder_result = recording_encoder_run(&config);
    recording_audio_result_t audio_result = RECORDING_AUDIO_NOT_ATTEMPTED;
    if(encoder_result == RECORDING_ENCODER_OK) {
        audio_result = RECORDING_AUDIO_OK;
    } else if(encoder_result == RECORDING_ENCODER_WRITE_FAILED
              || encoder_result == RECORDING_ENCODER_PROCESS_FAILED) {
        if(encoder_should_continue(NULL)) {
            config.include_audio = false;
            encoder_result = recording_encoder_run(&config);
            audio_result = encoder_result == RECORDING_ENCODER_OK
                ? RECORDING_AUDIO_FALLBACK_NO_AUDIO
                : RECORDING_AUDIO_FAILED;
        } else {
            audio_result = RECORDING_AUDIO_FAILED;
        }
    }

    publish_completion(map_encoder_result(encoder_result), audio_result);
}

static void *recording_worker(void *context)
{
    (void)context;
    for(;;) {
        pthread_mutex_lock(&service.lock);
        while(service.state != RECORDING_STATE_STARTING
              && !service.stop_requested) {
            pthread_cond_wait(&service.wakeup, &service.lock);
        }
        bool should_exit = service.stop_requested
                        && service.state != RECORDING_STATE_STARTING;
        pthread_mutex_unlock(&service.lock);
        if(should_exit) {
            break;
        }

        run_current_session();
    }
    return NULL;
}

bool recording_service_init(const char *directory,
                            const char *event_log_path,
                            const char *camera_device,
                            const char *audio_device,
                            int width,
                            int height,
                            unsigned int fps,
                            unsigned int manual_limit_seconds,
                            unsigned int alarm_duration_seconds,
                            size_t maximum_files)
{
    if(directory == NULL || event_log_path == NULL
       || camera_device == NULL || audio_device == NULL
       || width <= 0 || height <= 0 || fps == 0u
       || manual_limit_seconds == 0u || alarm_duration_seconds == 0u
       || maximum_files == 0u) {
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
    bool copied = copy_text(service.directory,
                            sizeof(service.directory),
                            directory)
               && copy_text(service.event_log_path,
                            sizeof(service.event_log_path),
                            event_log_path)
               && copy_text(service.camera_device,
                            sizeof(service.camera_device),
                            camera_device)
               && copy_text(service.audio_device,
                            sizeof(service.audio_device),
                            audio_device);
    if(!copied) {
        pthread_mutex_unlock(&service.lock);
        return false;
    }

    service.width = width;
    service.height = height;
    service.fps = fps;
    service.manual_limit_seconds = manual_limit_seconds;
    service.alarm_duration_seconds = alarm_duration_seconds;
    service.maximum_files = maximum_files;
    service.next_file_sequence = find_highest_file_sequence(directory);
    service.stop_requested = false;
    service.state = RECORDING_STATE_IDLE;
    service.active_reasons = RECORDING_REASON_NONE;
    service.last_result = RECORDING_RESULT_NONE;
    service.last_audio_result = RECORDING_AUDIO_NOT_ATTEMPTED;

    int result = pthread_create(&service.thread,
                                NULL,
                                recording_worker,
                                NULL);
    if(result == 0) {
        service.running = true;
    }
    pthread_mutex_unlock(&service.lock);

    if(result != 0) {
        return false;
    }
    if(!service.cleanup_registered) {
        atexit(recording_service_shutdown);
        service.cleanup_registered = true;
    }
    return true;
}

void recording_service_shutdown(void)
{
    pthread_mutex_lock(&service.lock);
    if(!service.running) {
        pthread_mutex_unlock(&service.lock);
        return;
    }
    service.stop_requested = true;
    service.active_reasons = RECORDING_REASON_NONE;
    pthread_cond_broadcast(&service.wakeup);
    pthread_t thread = service.thread;
    pthread_mutex_unlock(&service.lock);

    pthread_join(thread, NULL);

    pthread_mutex_lock(&service.lock);
    service.running = false;
    pthread_cond_broadcast(&service.wakeup);
    pthread_mutex_unlock(&service.lock);
}

recording_result_t recording_service_start_manual(void)
{
    pthread_mutex_lock(&service.lock);
    recording_result_t result = RECORDING_RESULT_OK;
    if(!service.running) {
        result = RECORDING_RESULT_NOT_RUNNING;
    } else if(service.stop_requested) {
        result = RECORDING_RESULT_SHUTTING_DOWN;
    } else if(service.state == RECORDING_STATE_IDLE) {
        result = create_session_locked("manual", RECORDING_REASON_MANUAL);
    } else if(service.state == RECORDING_STATE_FINALIZING) {
        result = RECORDING_RESULT_BUSY;
    } else if((service.active_reasons & RECORDING_REASON_MANUAL) != 0u) {
        result = RECORDING_RESULT_OK;
    } else {
        struct timespec now = monotonic_now();
        if(service.manual_deadline_set
           && deadline_reached(now, service.manual_deadline)) {
            result = RECORDING_RESULT_BUSY;
        } else {
            if(!service.manual_deadline_set) {
                service.manual_deadline = add_seconds(
                    now, service.manual_limit_seconds);
                service.manual_deadline_set = true;
            }
            service.active_reasons |= RECORDING_REASON_MANUAL;
            service.reason_history |= RECORDING_REASON_MANUAL;
        }
    }
    pthread_mutex_unlock(&service.lock);
    return result;
}

recording_result_t recording_service_stop_manual(void)
{
    pthread_mutex_lock(&service.lock);
    recording_result_t result = RECORDING_RESULT_OK;
    if(!service.running) {
        result = RECORDING_RESULT_NOT_RUNNING;
    } else if(service.stop_requested) {
        result = RECORDING_RESULT_SHUTTING_DOWN;
    } else if((service.active_reasons & RECORDING_REASON_MANUAL) == 0u) {
        result = RECORDING_RESULT_NOT_ACTIVE;
    } else {
        service.active_reasons &= ~RECORDING_REASON_MANUAL;
    }
    pthread_mutex_unlock(&service.lock);
    return result;
}

recording_result_t recording_service_trigger_alarm(
    recording_alarm_request_t *request)
{
    if(request == NULL) {
        return RECORDING_RESULT_INVALID_ARGUMENT;
    }
    memset(request, 0, sizeof(*request));

    pthread_mutex_lock(&service.lock);
    recording_result_t result = RECORDING_RESULT_OK;
    if(!service.running) {
        result = RECORDING_RESULT_NOT_RUNNING;
    } else if(service.stop_requested) {
        result = RECORDING_RESULT_SHUTTING_DOWN;
    } else if(service.state == RECORDING_STATE_IDLE) {
        result = create_session_locked("alarm", RECORDING_REASON_ALARM);
        request->joined_existing = false;
    } else if(service.state == RECORDING_STATE_FINALIZING) {
        result = RECORDING_RESULT_BUSY;
    } else {
        struct timespec now = monotonic_now();
        service.alarm_deadline = add_seconds(
            now, service.alarm_duration_seconds);
        service.active_reasons |= RECORDING_REASON_ALARM;
        service.reason_history |= RECORDING_REASON_ALARM;
        request->joined_existing = true;
    }

    request->result = result;
    if(result == RECORDING_RESULT_OK) {
        request->session_id = service.session_id;
        (void)copy_text(request->filename,
                        sizeof(request->filename),
                        service.filename);
    }
    pthread_mutex_unlock(&service.lock);
    return result;
}

void recording_service_get_status(recording_status_t *status)
{
    if(status == NULL) {
        return;
    }

    pthread_mutex_lock(&service.lock);
    memset(status, 0, sizeof(*status));
    status->state = service.state;
    status->active_reasons = service.active_reasons;
    status->reason_history = service.reason_history;
    status->session_id = service.session_id;
    status->last_result = service.last_result;
    status->last_audio_result = service.last_audio_result;
    (void)copy_text(status->filename,
                    sizeof(status->filename),
                    service.filename);
    if(service.state != RECORDING_STATE_IDLE) {
        struct timespec now = monotonic_now();
        status->elapsed_seconds = elapsed_seconds(service.session_started, now);
        if((service.active_reasons & RECORDING_REASON_ALARM) != 0u) {
            status->alarm_seconds_remaining = seconds_remaining(
                now, service.alarm_deadline);
        }
    }
    pthread_mutex_unlock(&service.lock);
}

bool recording_service_wait_for_session(
    uint64_t session_id,
    unsigned int timeout_seconds,
    recording_completion_t *completion)
{
    if(session_id == 0u || timeout_seconds == 0u || completion == NULL) {
        return false;
    }

    struct timespec deadline = add_seconds(realtime_now(), timeout_seconds);
    pthread_mutex_lock(&service.lock);
    while(service.last_completion.session_id != session_id
          && service.running) {
        int result = pthread_cond_timedwait(&service.wakeup,
                                            &service.lock,
                                            &deadline);
        if(result == ETIMEDOUT) {
            break;
        }
        if(result != 0 && result != EINTR) {
            break;
        }
    }

    bool completed = service.last_completion.session_id == session_id;
    if(completed) {
        *completion = service.last_completion;
    }
    pthread_mutex_unlock(&service.lock);
    return completed;
}

const char *recording_result_name(recording_result_t result)
{
    switch(result) {
        case RECORDING_RESULT_NONE: return "NONE";
        case RECORDING_RESULT_OK: return "OK";
        case RECORDING_RESULT_INVALID_ARGUMENT: return "INVALID_ARGUMENT";
        case RECORDING_RESULT_NOT_RUNNING: return "NOT_RUNNING";
        case RECORDING_RESULT_NOT_ACTIVE: return "NOT_ACTIVE";
        case RECORDING_RESULT_BUSY: return "BUSY";
        case RECORDING_RESULT_SHUTTING_DOWN: return "SHUTTING_DOWN";
        case RECORDING_RESULT_NO_SPACE: return "NO_SPACE";
        case RECORDING_RESULT_ALLOC_FAILED: return "ALLOC_FAILED";
        case RECORDING_RESULT_PIPE_FAILED: return "PIPE_FAILED";
        case RECORDING_RESULT_FORK_FAILED: return "FORK_FAILED";
        case RECORDING_RESULT_FFMPEG_START_FAILED:
            return "FFMPEG_START_FAIL";
        case RECORDING_RESULT_CAPTURE_FAILED: return "CAPTURE_FAILED";
        case RECORDING_RESULT_WRITE_FAILED: return "WRITE_FAILED";
        case RECORDING_RESULT_ENCODER_FAILED: return "ENCODER_FAILED";
        case RECORDING_RESULT_RENAME_FAILED: return "RENAME_FAILED";
        case RECORDING_RESULT_LOG_FAILED: return "LOG_FAILED";
        default: return "UNKNOWN";
    }
}

const char *recording_audio_result_name(recording_audio_result_t result)
{
    switch(result) {
        case RECORDING_AUDIO_NOT_ATTEMPTED: return "NOT_ATTEMPTED";
        case RECORDING_AUDIO_OK: return "OK";
        case RECORDING_AUDIO_FALLBACK_NO_AUDIO:
            return "FALLBACK_NO_AUDIO";
        case RECORDING_AUDIO_FAILED: return "FAILED";
        default: return "UNKNOWN";
    }
}
