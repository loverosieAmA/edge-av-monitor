#ifndef RECORDING_ENCODER_H
#define RECORDING_ENCODER_H

#include <stdbool.h>

typedef enum {
    RECORDING_ENCODER_OK = 0,
    RECORDING_ENCODER_INVALID_ARGUMENT,
    RECORDING_ENCODER_ALLOC_FAILED,
    RECORDING_ENCODER_PIPE_FAILED,
    RECORDING_ENCODER_FORK_FAILED,
    RECORDING_ENCODER_FFMPEG_START_FAILED,
    RECORDING_ENCODER_CAPTURE_FAILED,
    RECORDING_ENCODER_WRITE_FAILED,
    RECORDING_ENCODER_PROCESS_FAILED,
    RECORDING_ENCODER_RENAME_FAILED
} recording_encoder_result_t;

typedef bool (*recording_encoder_continue_fn)(void *context);

typedef struct {
    const char *camera_device;
    const char *audio_device;
    int width;
    int height;
    unsigned int fps;
    const char *temporary_path;
    const char *final_path;
    bool include_audio;
    recording_encoder_continue_fn should_continue;
    void *continue_context;
} recording_encoder_config_t;

recording_encoder_result_t recording_encoder_run(
    const recording_encoder_config_t *config);

#endif
