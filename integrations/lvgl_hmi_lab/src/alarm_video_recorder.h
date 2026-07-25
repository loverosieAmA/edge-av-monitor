#ifndef ALARM_VIDEO_RECORDER_H
#define ALARM_VIDEO_RECORDER_H

#include <stddef.h>

typedef enum {
    ALARM_VIDEO_OK = 0,
    ALARM_VIDEO_INVALID_ARGUMENT,
    ALARM_VIDEO_NO_SPACE,
    ALARM_VIDEO_ALLOC_FAILED,
    ALARM_VIDEO_PIPE_FAILED,
    ALARM_VIDEO_FORK_FAILED,
    ALARM_VIDEO_FFMPEG_START_FAILED,
    ALARM_VIDEO_CAPTURE_FAILED,
    ALARM_VIDEO_WRITE_FAILED,
    ALARM_VIDEO_ENCODER_FAILED,
    ALARM_VIDEO_RENAME_FAILED
} alarm_video_result_t;

typedef enum {
    ALARM_AUDIO_OK = 0,
    ALARM_AUDIO_NOT_ATTEMPTED,
    ALARM_AUDIO_FALLBACK_NO_AUDIO,
    ALARM_AUDIO_FAILED
} alarm_audio_result_t;

typedef struct {
    alarm_video_result_t video_result;
    alarm_audio_result_t audio_result;
} alarm_recording_result_t;

alarm_recording_result_t alarm_video_record(const char *directory,
                                            const char *camera_device,
                                            const char *audio_device,
                                            int width,
                                            int height,
                                            unsigned int fps,
                                            unsigned int frame_count,
                                            const char *temporary_path,
                                            const char *final_path);

const char *alarm_video_result_name(alarm_video_result_t result);
const char *alarm_audio_result_name(alarm_audio_result_t result);

void alarm_video_prune_oldest(const char *directory, size_t maximum_files);

#endif
