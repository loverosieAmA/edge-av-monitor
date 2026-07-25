#define _POSIX_C_SOURCE 200809L

#include "recording_encoder.h"

#include "v4l2_camera.h"

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define RECORDING_ENCODER_MAX_CHILD_FDS 1024L

static pthread_once_t sigpipe_once = PTHREAD_ONCE_INIT;

static void ignore_sigpipe(void)
{
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = SIG_IGN;
    sigemptyset(&action.sa_mask);

    /* FFmpeg 提前退出时把 SIGPIPE 转换为可收尾的 EPIPE。 */
    (void)sigaction(SIGPIPE, &action, NULL);
}

static bool write_all(int fd, const void *data, size_t length)
{
    const unsigned char *bytes = data;
    size_t offset = 0u;

    while(offset < length) {
        ssize_t written = write(fd, bytes + offset, length - offset);
        if(written > 0) {
            offset += (size_t)written;
            continue;
        }
        if(written < 0 && errno == EINTR) {
            continue;
        }
        return false;
    }
    return true;
}

static void sleep_frame_interval(unsigned int fps)
{
    uint64_t nanoseconds = 1000000000ull / (uint64_t)fps;
    struct timespec delay = {
        .tv_sec = (time_t)(nanoseconds / 1000000000ull),
        .tv_nsec = (long)(nanoseconds % 1000000000ull)
    };

    while(nanosleep(&delay, &delay) != 0 && errno == EINTR) {
    }
}

static int wait_for_encoder(pid_t child)
{
    int status = 0;
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while(waited < 0 && errno == EINTR);

    return waited == child ? status : -1;
}

static pid_t start_encoder(const recording_encoder_config_t *config,
                           int *write_fd)
{
    int frame_pipe[2];
    if(pipe(frame_pipe) != 0) {
        return (pid_t)-1;
    }

    char size_text[32];
    char fps_text[16];
    if(snprintf(size_text,
                sizeof(size_text),
                "%dx%d",
                config->width,
                config->height) <= 0
       || snprintf(fps_text, sizeof(fps_text), "%u", config->fps) <= 0) {
        close(frame_pipe[0]);
        close(frame_pipe[1]);
        return (pid_t)-1;
    }

    long maximum_fd = sysconf(_SC_OPEN_MAX);
    if(maximum_fd < 0L || maximum_fd > RECORDING_ENCODER_MAX_CHILD_FDS) {
        maximum_fd = RECORDING_ENCODER_MAX_CHILD_FDS;
    }

    pid_t child = fork();
    if(child < 0) {
        close(frame_pipe[0]);
        close(frame_pipe[1]);
        return (pid_t)-2;
    }

    if(child == 0) {
        close(frame_pipe[1]);
        if(dup2(frame_pipe[0], STDIN_FILENO) < 0) {
            _exit(126);
        }
        close(frame_pipe[0]);

        /* fork 会复制串口、摄像头和 Web fd，exec 前只保留标准流。 */
        for(int fd = STDERR_FILENO + 1; (long)fd < maximum_fd; ++fd) {
            close(fd);
        }

        if(config->include_audio) {
            execlp("ffmpeg",
                   "ffmpeg",
                   "-hide_banner",
                   "-loglevel",
                   "error",
                   "-f",
                   "rawvideo",
                   "-pixel_format",
                   "rgb565le",
                   "-video_size",
                   size_text,
                   "-framerate",
                   fps_text,
                   "-i",
                   "pipe:0",
                   "-f",
                   "alsa",
                   "-ac",
                   "1",
                   "-ar",
                   "16000",
                   "-i",
                   config->audio_device,
                   "-map",
                   "0:v:0",
                   "-map",
                   "1:a:0",
                   "-c:v",
                   "mjpeg",
                   "-q:v",
                   "5",
                   "-pix_fmt",
                   "yuvj422p",
                   "-c:a",
                   "pcm_s16le",
                   "-shortest",
                   "-f",
                   "matroska",
                   "-y",
                   config->temporary_path,
                   (char *)NULL);
        } else {
            execlp("ffmpeg",
                   "ffmpeg",
                   "-hide_banner",
                   "-loglevel",
                   "error",
                   "-f",
                   "rawvideo",
                   "-pixel_format",
                   "rgb565le",
                   "-video_size",
                   size_text,
                   "-framerate",
                   fps_text,
                   "-i",
                   "pipe:0",
                   "-map",
                   "0:v:0",
                   "-an",
                   "-c:v",
                   "mjpeg",
                   "-q:v",
                   "5",
                   "-pix_fmt",
                   "yuvj422p",
                   "-f",
                   "matroska",
                   "-y",
                   config->temporary_path,
                   (char *)NULL);
        }
        _exit(127);
    }

    close(frame_pipe[0]);
    *write_fd = frame_pipe[1];
    return child;
}

static bool valid_config(const recording_encoder_config_t *config)
{
    if(config == NULL || config->camera_device == NULL
       || config->temporary_path == NULL || config->final_path == NULL
       || config->should_continue == NULL || config->width <= 0
       || config->height <= 0 || config->fps == 0u
       || (config->include_audio && config->audio_device == NULL)) {
        return false;
    }
    if((size_t)config->width > SIZE_MAX / (size_t)config->height) {
        return false;
    }
    size_t pixels = (size_t)config->width * (size_t)config->height;
    return pixels <= SIZE_MAX / sizeof(uint16_t);
}

recording_encoder_result_t recording_encoder_run(
    const recording_encoder_config_t *config)
{
    if(!valid_config(config)) {
        return RECORDING_ENCODER_INVALID_ARGUMENT;
    }

    (void)unlink(config->temporary_path);
    size_t pixel_count = (size_t)config->width * (size_t)config->height;
    uint16_t *frame = malloc(pixel_count * sizeof(*frame));
    if(frame == NULL) {
        return RECORDING_ENCODER_ALLOC_FAILED;
    }

    (void)pthread_once(&sigpipe_once, ignore_sigpipe);
    int encoder_fd = -1;
    pid_t encoder = start_encoder(config, &encoder_fd);
    if(encoder == (pid_t)-1) {
        free(frame);
        return RECORDING_ENCODER_PIPE_FAILED;
    }
    if(encoder == (pid_t)-2) {
        free(frame);
        return RECORDING_ENCODER_FORK_FAILED;
    }

    recording_encoder_result_t result = RECORDING_ENCODER_OK;
    size_t frame_bytes = pixel_count * sizeof(*frame);
    while(config->should_continue(config->continue_context)) {
        if(!v4l2_camera_capture_snapshot_rgb565(config->camera_device,
                                                config->width,
                                                config->height,
                                                frame)) {
            result = RECORDING_ENCODER_CAPTURE_FAILED;
            break;
        }
        if(!write_all(encoder_fd, frame, frame_bytes)) {
            result = RECORDING_ENCODER_WRITE_FAILED;
            break;
        }
        sleep_frame_interval(config->fps);
    }

    close(encoder_fd);
    int encoder_status = wait_for_encoder(encoder);
    free(frame);

    if(encoder_status >= 0 && WIFEXITED(encoder_status)
       && WEXITSTATUS(encoder_status) == 127) {
        result = RECORDING_ENCODER_FFMPEG_START_FAILED;
    } else if(result == RECORDING_ENCODER_OK
              && (encoder_status < 0 || !WIFEXITED(encoder_status)
                  || WEXITSTATUS(encoder_status) != 0)) {
        result = RECORDING_ENCODER_PROCESS_FAILED;
    }

    if(result != RECORDING_ENCODER_OK) {
        (void)unlink(config->temporary_path);
        return result;
    }
    if(rename(config->temporary_path, config->final_path) != 0) {
        (void)unlink(config->temporary_path);
        return RECORDING_ENCODER_RENAME_FAILED;
    }
    return RECORDING_ENCODER_OK;
}
