#define _POSIX_C_SOURCE 200809L

#include "alarm_video_recorder.h"

#include "v4l2_camera.h"

#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define ALARM_VIDEO_MIN_FREE_BYTES (100ull * 1024ull * 1024ull)
#define ALARM_VIDEO_PATH_CAPACITY 512u
#define ALARM_VIDEO_MAX_CHILD_FDS 1024L

static pthread_once_t sigpipe_once = PTHREAD_ONCE_INIT;

static void ignore_sigpipe(void)
{
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = SIG_IGN;
    sigemptyset(&action.sa_mask);

    /*
     * FFmpeg 若提前退出，继续写管道会产生 SIGPIPE。监控程序不能因为一次
     * 录像失败整体退出，因此把它转换成 write() 返回 EPIPE，由本模块收尾。
     */
    (void)sigaction(SIGPIPE, &action, NULL);
}

static bool has_recording_space(const char *directory)
{
    struct statvfs filesystem;
    if(statvfs(directory, &filesystem) != 0) {
        return false;
    }

    uint64_t available = (uint64_t)filesystem.f_bavail
                       * (uint64_t)filesystem.f_frsize;
    return available >= ALARM_VIDEO_MIN_FREE_BYTES;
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

static alarm_video_result_t finish_failed_attempt(
    const char *temporary_path,
    alarm_video_result_t result)
{
    /*
     * .part 只表示“编码器仍可能写入”的临时状态。无论失败发生在取帧、管道还是
     * FFmpeg 收尾阶段，都不能把残缺文件留给日志页面或人工下载时误认为有效录像。
     */
    (void)unlink(temporary_path);
    return result;
}

static pid_t start_encoder(int *write_fd,
                           const char *temporary_path,
                           const char *audio_device,
                           int width,
                           int height,
                           unsigned int fps,
                           bool include_audio)
{
    int frame_pipe[2];
    if(pipe(frame_pipe) != 0) {
        return (pid_t)-1;
    }

    char size_text[32];
    char fps_text[16];
    if(snprintf(size_text, sizeof(size_text), "%dx%d", width, height) <= 0
       || snprintf(fps_text, sizeof(fps_text), "%u", fps) <= 0) {
        close(frame_pipe[0]);
        close(frame_pipe[1]);
        return (pid_t)-1;
    }

    long maximum_fd = sysconf(_SC_OPEN_MAX);
    if(maximum_fd < 0L || maximum_fd > ALARM_VIDEO_MAX_CHILD_FDS) {
        maximum_fd = ALARM_VIDEO_MAX_CHILD_FDS;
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

        /*
         * fork 会复制串口、摄像头和 Web socket。子进程只需要标准输入，必须在
         * exec 前关闭其他描述符，否则 FFmpeg 可能延长这些设备的生命周期。
         */
        for(int fd = STDERR_FILENO + 1; (long)fd < maximum_fd; ++fd) {
            close(fd);
        }

        if(include_audio) {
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
                   audio_device,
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
                   temporary_path,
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
                   temporary_path,
                   (char *)NULL);
        }
        _exit(127);
    }

    close(frame_pipe[0]);
    *write_fd = frame_pipe[1];
    return child;
}

static alarm_video_result_t record_attempt(const char *camera_device,
                                           const char *audio_device,
                                           int width,
                                           int height,
                                           unsigned int fps,
                                           unsigned int frame_count,
                                           const char *temporary_path,
                                           const char *final_path,
                                           bool include_audio)
{
    (void)unlink(temporary_path);

    size_t pixel_count = (size_t)width * (size_t)height;
    uint16_t *frame = malloc(pixel_count * sizeof(*frame));
    if(frame == NULL) {
        return ALARM_VIDEO_ALLOC_FAILED;
    }

    (void)pthread_once(&sigpipe_once, ignore_sigpipe);

    int encoder_fd = -1;
    pid_t encoder = start_encoder(
        &encoder_fd,
        temporary_path,
        audio_device,
        width,
        height,
        fps,
        include_audio);
    if(encoder == (pid_t)-1) {
        free(frame);
        return ALARM_VIDEO_PIPE_FAILED;
    }
    if(encoder == (pid_t)-2) {
        free(frame);
        return ALARM_VIDEO_FORK_FAILED;
    }

    alarm_video_result_t result = ALARM_VIDEO_OK;
    size_t frame_bytes = pixel_count * sizeof(*frame);

    for(unsigned int index = 0u; index < frame_count; ++index) {
        if(!v4l2_camera_capture_snapshot_rgb565(
               camera_device, width, height, frame)) {
            result = ALARM_VIDEO_CAPTURE_FAILED;
            break;
        }

        /* 摄像头接口返回时已经释放设备锁，较慢的管道写入不会阻塞其他取帧者。 */
        if(!write_all(encoder_fd, frame, frame_bytes)) {
            result = ALARM_VIDEO_WRITE_FAILED;
            break;
        }

        if(index + 1u < frame_count) {
            sleep_frame_interval(fps);
        }
    }

    close(encoder_fd);
    int encoder_status = wait_for_encoder(encoder);
    free(frame);

    if(encoder_status >= 0 && WIFEXITED(encoder_status)
       && WEXITSTATUS(encoder_status) == 127) {
        return finish_failed_attempt(
            temporary_path, ALARM_VIDEO_FFMPEG_START_FAILED);
    }
    if(result != ALARM_VIDEO_OK) {
        return finish_failed_attempt(temporary_path, result);
    }
    if(encoder_status < 0 || !WIFEXITED(encoder_status)
       || WEXITSTATUS(encoder_status) != 0) {
        return finish_failed_attempt(
            temporary_path, ALARM_VIDEO_ENCODER_FAILED);
    }
    if(rename(temporary_path, final_path) != 0) {
        return finish_failed_attempt(
            temporary_path, ALARM_VIDEO_RENAME_FAILED);
    }
    return ALARM_VIDEO_OK;
}

alarm_recording_result_t alarm_video_record(const char *directory,
                                            const char *camera_device,
                                            const char *audio_device,
                                            int width,
                                            int height,
                                            unsigned int fps,
                                            unsigned int frame_count,
                                            const char *temporary_path,
                                            const char *final_path)
{
    alarm_recording_result_t result = {
        .video_result = ALARM_VIDEO_INVALID_ARGUMENT,
        .audio_result = ALARM_AUDIO_NOT_ATTEMPTED
    };

    if(directory == NULL || camera_device == NULL || audio_device == NULL
       || temporary_path == NULL || final_path == NULL
       || width <= 0 || height <= 0 || fps == 0u || frame_count == 0u) {
        return result;
    }
    if((size_t)width > SIZE_MAX / (size_t)height) {
        return result;
    }
    size_t pixel_count = (size_t)width * (size_t)height;
    if(pixel_count > SIZE_MAX / sizeof(uint16_t)) {
        return result;
    }
    if(!has_recording_space(directory)) {
        result.video_result = ALARM_VIDEO_NO_SPACE;
        return result;
    }

    result.video_result = record_attempt(camera_device,
                                         audio_device,
                                         width,
                                         height,
                                         fps,
                                         frame_count,
                                         temporary_path,
                                         final_path,
                                         true);
    if(result.video_result == ALARM_VIDEO_OK) {
        result.audio_result = ALARM_AUDIO_OK;
        return result;
    }

    if(result.video_result != ALARM_VIDEO_WRITE_FAILED
       && result.video_result != ALARM_VIDEO_ENCODER_FAILED) {
        return result;
    }

    /*
     * ALSA 打开失败或录音中途掉线都会让 FFmpeg 提前退出。只对这类编码路径
     * 失败重新采集，确保麦克风故障不会让报警视频整体消失。
     */
    result.video_result = record_attempt(camera_device,
                                         audio_device,
                                         width,
                                         height,
                                         fps,
                                         frame_count,
                                         temporary_path,
                                         final_path,
                                         false);
    result.audio_result = result.video_result == ALARM_VIDEO_OK
        ? ALARM_AUDIO_FALLBACK_NO_AUDIO
        : ALARM_AUDIO_FAILED;
    return result;
}

const char *alarm_video_result_name(alarm_video_result_t result)
{
    switch(result) {
        case ALARM_VIDEO_OK: return "OK";
        case ALARM_VIDEO_INVALID_ARGUMENT: return "INVALID_ARGUMENT";
        case ALARM_VIDEO_NO_SPACE: return "NO_SPACE";
        case ALARM_VIDEO_ALLOC_FAILED: return "ALLOC_FAILED";
        case ALARM_VIDEO_PIPE_FAILED: return "PIPE_FAILED";
        case ALARM_VIDEO_FORK_FAILED: return "FORK_FAILED";
        case ALARM_VIDEO_FFMPEG_START_FAILED: return "FFMPEG_START_FAIL";
        case ALARM_VIDEO_CAPTURE_FAILED: return "CAPTURE_FAILED";
        case ALARM_VIDEO_WRITE_FAILED: return "WRITE_FAILED";
        case ALARM_VIDEO_ENCODER_FAILED: return "ENCODER_FAILED";
        case ALARM_VIDEO_RENAME_FAILED: return "RENAME_FAILED";
        default: return "UNKNOWN";
    }
}

const char *alarm_audio_result_name(alarm_audio_result_t result)
{
    switch(result) {
        case ALARM_AUDIO_OK: return "OK";
        case ALARM_AUDIO_NOT_ATTEMPTED: return "NOT_ATTEMPTED";
        case ALARM_AUDIO_FALLBACK_NO_AUDIO: return "FALLBACK_NO_AUDIO";
        case ALARM_AUDIO_FAILED: return "FAILED";
        default: return "UNKNOWN";
    }
}

static bool has_suffix(const char *name, const char *suffix)
{
    size_t name_length = strlen(name);
    size_t suffix_length = strlen(suffix);

    return name_length > suffix_length
        && strcmp(name + name_length - suffix_length, suffix) == 0;
}

static bool is_alarm_recording(const char *name)
{
    static const char prefix[] = "alarm-";

    return strncmp(name, prefix, sizeof(prefix) - 1u) == 0
        && (has_suffix(name, ".avi") || has_suffix(name, ".mkv"));
}

void alarm_video_prune_oldest(const char *directory, size_t maximum_files)
{
    if(directory == NULL) {
        return;
    }

    for(;;) {
        DIR *stream = opendir(directory);
        if(stream == NULL) {
            return;
        }

        size_t count = 0u;
        char oldest[ALARM_VIDEO_PATH_CAPACITY] = {0};
        struct dirent *entry;
        while((entry = readdir(stream)) != NULL) {
            if(!is_alarm_recording(entry->d_name)) {
                continue;
            }
            count++;
            if(oldest[0] == '\0' || strcmp(entry->d_name, oldest) < 0) {
                int length = snprintf(oldest, sizeof(oldest), "%s", entry->d_name);
                if(length < 0 || (size_t)length >= sizeof(oldest)) {
                    oldest[0] = '\0';
                }
            }
        }
        closedir(stream);

        if(count <= maximum_files || oldest[0] == '\0') {
            return;
        }

        char oldest_path[ALARM_VIDEO_PATH_CAPACITY];
        int length = snprintf(
            oldest_path, sizeof(oldest_path), "%s/%s", directory, oldest);
        if(length < 0 || (size_t)length >= sizeof(oldest_path)
           || unlink(oldest_path) != 0) {
            return;
        }
    }
}
