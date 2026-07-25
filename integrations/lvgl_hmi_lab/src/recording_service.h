#ifndef RECORDING_SERVICE_H
#define RECORDING_SERVICE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RECORDING_FILENAME_CAPACITY 128u

typedef enum {
    RECORDING_STATE_IDLE = 0,
    RECORDING_STATE_STARTING,
    RECORDING_STATE_RECORDING,
    RECORDING_STATE_FINALIZING
} recording_state_t;

typedef enum {
    RECORDING_RESULT_NONE = 0,
    RECORDING_RESULT_OK,
    RECORDING_RESULT_INVALID_ARGUMENT,
    RECORDING_RESULT_NOT_RUNNING,
    RECORDING_RESULT_NOT_ACTIVE,
    RECORDING_RESULT_BUSY,
    RECORDING_RESULT_SHUTTING_DOWN,
    RECORDING_RESULT_NO_SPACE,
    RECORDING_RESULT_ALLOC_FAILED,
    RECORDING_RESULT_PIPE_FAILED,
    RECORDING_RESULT_FORK_FAILED,
    RECORDING_RESULT_FFMPEG_START_FAILED,
    RECORDING_RESULT_CAPTURE_FAILED,
    RECORDING_RESULT_WRITE_FAILED,
    RECORDING_RESULT_ENCODER_FAILED,
    RECORDING_RESULT_RENAME_FAILED,
    RECORDING_RESULT_LOG_FAILED
} recording_result_t;

typedef enum {
    RECORDING_AUDIO_NOT_ATTEMPTED = 0,
    RECORDING_AUDIO_OK,
    RECORDING_AUDIO_FALLBACK_NO_AUDIO,
    RECORDING_AUDIO_FAILED
} recording_audio_result_t;

enum {
    RECORDING_REASON_NONE = 0u,
    RECORDING_REASON_MANUAL = 1u,
    RECORDING_REASON_ALARM = 2u
};

typedef struct {
    recording_state_t state;
    unsigned int active_reasons;
    unsigned int reason_history;
    unsigned int elapsed_seconds;
    unsigned int alarm_seconds_remaining;
    uint64_t session_id;
    char filename[RECORDING_FILENAME_CAPACITY];
    recording_result_t last_result;
    recording_audio_result_t last_audio_result;
} recording_status_t;

typedef struct {
    recording_result_t result;
    bool joined_existing;
    uint64_t session_id;
    char filename[RECORDING_FILENAME_CAPACITY];
} recording_alarm_request_t;

typedef struct {
    uint64_t session_id;
    unsigned int reason_history;
    unsigned int duration_seconds;
    char filename[RECORDING_FILENAME_CAPACITY];
    recording_result_t video_result;
    recording_audio_result_t audio_result;
} recording_completion_t;

bool recording_service_init(const char *directory,
                            const char *event_log_path,
                            const char *camera_device,
                            const char *audio_device,
                            int width,
                            int height,
                            unsigned int fps,
                            unsigned int manual_limit_seconds,
                            unsigned int alarm_duration_seconds,
                            size_t maximum_files);
void recording_service_shutdown(void);
recording_result_t recording_service_start_manual(void);
recording_result_t recording_service_stop_manual(void);
recording_result_t recording_service_trigger_alarm(
    recording_alarm_request_t *request);
void recording_service_get_status(recording_status_t *status);
bool recording_service_wait_for_session(
    uint64_t session_id,
    unsigned int timeout_seconds,
    recording_completion_t *completion);
const char *recording_result_name(recording_result_t result);
const char *recording_audio_result_name(recording_audio_result_t result);

#endif
