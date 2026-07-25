#define _POSIX_C_SOURCE 200809L

#include "time_sync_service.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool valid_server_name(const char *name, size_t length)
{
    if(length == 0u || length >= TIME_SYNC_SERVER_CAPACITY
       || name[0] == '.' || name[length - 1u] == '.'
       || name[0] == '-' || name[length - 1u] == '-') {
        return false;
    }
    size_t label_length = 0u;
    for(size_t i = 0u; i < length; ++i) {
        unsigned char character = (unsigned char)name[i];
        if(character == '.') {
            if(label_length == 0u || label_length > 63u
               || name[i - 1u] == '-') {
                return false;
            }
            label_length = 0u;
            continue;
        }
        if(!isalnum(character) && character != '-') {
            return false;
        }
        if(label_length == 0u && character == '-') {
            return false;
        }
        label_length++;
    }
    return label_length > 0u && label_length <= 63u;
}

bool time_sync_parse_servers(
    const char *value,
    char servers[TIME_SYNC_MAX_SERVERS][TIME_SYNC_SERVER_CAPACITY],
    size_t *count)
{
    static const char defaults[] = "ntp.aliyun.com pool.ntp.org";
    if(servers == NULL || count == NULL) {
        return false;
    }
    const char *cursor = value == NULL ? defaults : value;
    if(cursor[0] == '\0') {
        return false;
    }

    size_t server_count = 0u;
    while(*cursor != '\0') {
        while(*cursor != '\0' && isspace((unsigned char)*cursor)) {
            ++cursor;
        }
        if(*cursor == '\0') {
            break;
        }
        const char *start = cursor;
        while(*cursor != '\0' && !isspace((unsigned char)*cursor)) {
            ++cursor;
        }
        size_t length = (size_t)(cursor - start);
        if(server_count >= TIME_SYNC_MAX_SERVERS
           || !valid_server_name(start, length)) {
            return false;
        }
        memcpy(servers[server_count], start, length);
        servers[server_count][length] = '\0';
        server_count++;
    }
    if(server_count == 0u) {
        return false;
    }
    *count = server_count;
    return true;
}

unsigned int time_sync_retry_delay(unsigned int failure_count)
{
    static const unsigned int delays[] = {15u, 60u, 300u, 1800u, 3600u};
    size_t index = failure_count;
    if(index >= sizeof(delays) / sizeof(delays[0])) {
        index = sizeof(delays) / sizeof(delays[0]) - 1u;
    }
    return delays[index];
}

#ifdef _WIN32

bool time_sync_service_init(void)
{
    return false;
}

void time_sync_service_shutdown(void)
{
}

#else

#include "recording_service.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define TIME_SYNC_COMMAND_TIMEOUT_SECONDS 15u

typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t wakeup;
    pthread_t thread;
    bool running;
    bool stop_requested;
    pid_t child_pid;
} time_sync_service_t;

static time_sync_service_t service = {
    .lock = PTHREAD_MUTEX_INITIALIZER,
    .wakeup = PTHREAD_COND_INITIALIZER,
    .child_pid = -1
};
static bool cleanup_registered;

static struct timespec clock_now(clockid_t clock_id)
{
    struct timespec value = {0};
    (void)clock_gettime(clock_id, &value);
    return value;
}

static bool deadline_reached(struct timespec now, struct timespec deadline)
{
    return now.tv_sec > deadline.tv_sec
        || (now.tv_sec == deadline.tv_sec && now.tv_nsec >= deadline.tv_nsec);
}

static bool stop_requested(void)
{
    pthread_mutex_lock(&service.lock);
    bool stop = service.stop_requested;
    pthread_mutex_unlock(&service.lock);
    return stop;
}

static bool wait_seconds_interruptible(unsigned int seconds)
{
    struct timespec deadline = clock_now(CLOCK_REALTIME);
    deadline.tv_sec += (time_t)seconds;
    pthread_mutex_lock(&service.lock);
    while(!service.stop_requested) {
        int result = pthread_cond_timedwait(&service.wakeup,
                                            &service.lock,
                                            &deadline);
        if(result == ETIMEDOUT) {
            break;
        }
        if(result != 0 && result != EINTR) {
            service.stop_requested = true;
            break;
        }
    }
    bool completed = !service.stop_requested;
    pthread_mutex_unlock(&service.lock);
    return completed;
}

static bool run_command(char *const arguments[])
{
    pid_t child = fork();
    if(child < 0) {
        return false;
    }
    if(child == 0) {
        int null_fd = open("/dev/null", O_WRONLY);
        if(null_fd < 0
           || dup2(null_fd, STDOUT_FILENO) < 0
           || dup2(null_fd, STDERR_FILENO) < 0) {
            _exit(126);
        }
        if(null_fd > STDERR_FILENO) {
            close(null_fd);
        }
        execvp(arguments[0], arguments);
        _exit(127);
    }

    pthread_mutex_lock(&service.lock);
    service.child_pid = child;
    pthread_mutex_unlock(&service.lock);

    struct timespec deadline = clock_now(CLOCK_MONOTONIC);
    deadline.tv_sec += TIME_SYNC_COMMAND_TIMEOUT_SECONDS;
    int status = 0;
    bool exited = false;
    while(!stop_requested()) {
        pid_t result = waitpid(child, &status, WNOHANG);
        if(result == child) {
            exited = true;
            break;
        }
        if(result < 0 && errno != EINTR) {
            break;
        }
        if(deadline_reached(clock_now(CLOCK_MONOTONIC), deadline)) {
            break;
        }
        struct timespec pause = {.tv_sec = 0, .tv_nsec = 100000000L};
        (void)nanosleep(&pause, NULL);
    }

    if(!exited) {
        (void)kill(child, SIGTERM);
        struct timespec grace = {.tv_sec = 0, .tv_nsec = 200000000L};
        (void)nanosleep(&grace, NULL);
        pid_t result = waitpid(child, &status, WNOHANG);
        if(result != child) {
            (void)kill(child, SIGKILL);
            while(waitpid(child, &status, 0) < 0 && errno == EINTR) {
            }
        }
    }

    pthread_mutex_lock(&service.lock);
    if(service.child_pid == child) {
        service.child_pid = -1;
    }
    pthread_mutex_unlock(&service.lock);
    return exited && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static bool recording_is_idle(void)
{
    recording_status_t status;
    recording_service_get_status(&status);
    return status.state == RECORDING_STATE_IDLE;
}

static void *time_sync_worker(void *context)
{
    (void)context;
    char servers[TIME_SYNC_MAX_SERVERS][TIME_SYNC_SERVER_CAPACITY];
    size_t count = 0u;
    const char *configured = getenv("EDGE_NTP_SERVERS");
    if(!time_sync_parse_servers(configured, servers, &count)) {
        printf("time sync: invalid EDGE_NTP_SERVERS, using defaults\n");
        if(!time_sync_parse_servers(NULL, servers, &count)) {
            return NULL;
        }
    }

    unsigned int failures = 0u;
    while(!stop_requested()) {
        if(!recording_is_idle()) {
            if(!wait_seconds_interruptible(15u)) {
                break;
            }
            continue;
        }

        char *arguments[TIME_SYNC_MAX_SERVERS + 2u];
        arguments[0] = (char *)"ntpdate";
        for(size_t i = 0u; i < count; ++i) {
            arguments[i + 1u] = servers[i];
        }
        arguments[count + 1u] = NULL;
        bool ntp_ok = run_command(arguments);
        bool rtc_ok = false;
        if(ntp_ok && !stop_requested()) {
            char *hwclock_arguments[] = {(char *)"hwclock", (char *)"-w", NULL};
            rtc_ok = run_command(hwclock_arguments);
        }
        if(ntp_ok && rtc_ok) {
            printf("time sync: NTP updated and RTC saved\n");
            fflush(stdout);
            break;
        }

        unsigned int delay = time_sync_retry_delay(failures);
        if(failures < 4u) {
            failures++;
        }
        printf("time sync: attempt failed, retry in %u seconds\n", delay);
        fflush(stdout);
        if(!wait_seconds_interruptible(delay)) {
            break;
        }
    }
    return NULL;
}

bool time_sync_service_init(void)
{
    pthread_mutex_lock(&service.lock);
    if(service.running) {
        pthread_mutex_unlock(&service.lock);
        return true;
    }
    service.stop_requested = false;
    service.child_pid = -1;
    int result = pthread_create(&service.thread, NULL, time_sync_worker, NULL);
    if(result == 0) {
        service.running = true;
    }
    pthread_mutex_unlock(&service.lock);
    if(result != 0) {
        return false;
    }
    if(!cleanup_registered) {
        atexit(time_sync_service_shutdown);
        cleanup_registered = true;
    }
    return true;
}

void time_sync_service_shutdown(void)
{
    pthread_mutex_lock(&service.lock);
    if(!service.running) {
        pthread_mutex_unlock(&service.lock);
        return;
    }
    service.stop_requested = true;
    pid_t child = service.child_pid;
    if(child > 0) {
        (void)kill(child, SIGTERM);
    }
    pthread_cond_broadcast(&service.wakeup);
    pthread_t thread = service.thread;
    pthread_mutex_unlock(&service.lock);

    pthread_join(thread, NULL);

    pthread_mutex_lock(&service.lock);
    service.running = false;
    service.child_pid = -1;
    pthread_mutex_unlock(&service.lock);
}

#endif
