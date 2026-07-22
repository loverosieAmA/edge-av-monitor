#ifndef AV_MESSAGES_H
#define AV_MESSAGES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define AV_TELEMETRY_PAYLOAD_SIZE 17u
#define AV_ACK_PAYLOAD_SIZE 2u

typedef enum {
    AV_MSG_TELEMETRY = 0x01,
    AV_MSG_SET_MODE = 0x10,
    AV_MSG_SET_BUZZER = 0x11,
    AV_MSG_SET_THRESHOLD = 0x12,
    AV_MSG_ACK = 0x7E
} av_message_type_t;

typedef enum {
    AV_MODE_MANUAL = 0,
    AV_MODE_AUTO = 1
} av_mode_t;

typedef enum {
    AV_ACK_OK = 0,
    AV_ACK_INVALID_COMMAND = 1,
    AV_ACK_INVALID_VALUE = 2,
    AV_ACK_INVALID_STATE = 3,
    AV_ACK_INTERNAL_ERROR = 4
} av_ack_status_t;

typedef struct {
    uint32_t uptime_ms;
    int16_t temperature_x10;
    uint16_t light_adc;
    uint16_t temperature_adc;
    int16_t threshold_x10;
    av_mode_t mode;
    bool alarm_active;
    bool buzzer_active;
    uint16_t fault_flags;
} av_telemetry_t;

typedef struct {
    uint8_t acknowledged_sequence;
    av_ack_status_t status;
} av_ack_t;

bool av_telemetry_pack(const av_telemetry_t *message,
                       uint8_t *payload,
                       size_t capacity,
                       uint16_t *payload_length);
bool av_telemetry_unpack(const uint8_t *payload,
                         uint16_t payload_length,
                         av_telemetry_t *message);

bool av_mode_pack(av_mode_t mode,
                  uint8_t *payload,
                  size_t capacity,
                  uint16_t *payload_length);
bool av_mode_unpack(const uint8_t *payload,
                    uint16_t payload_length,
                    av_mode_t *mode);

bool av_buzzer_pack(bool enabled,
                    uint8_t *payload,
                    size_t capacity,
                    uint16_t *payload_length);
bool av_buzzer_unpack(const uint8_t *payload,
                      uint16_t payload_length,
                      bool *enabled);

bool av_threshold_pack(int16_t threshold_x10,
                       uint8_t *payload,
                       size_t capacity,
                       uint16_t *payload_length);
bool av_threshold_unpack(const uint8_t *payload,
                         uint16_t payload_length,
                         int16_t *threshold_x10);

bool av_ack_pack(const av_ack_t *message,
                 uint8_t *payload,
                 size_t capacity,
                 uint16_t *payload_length);
bool av_ack_unpack(const uint8_t *payload,
                   uint16_t payload_length,
                   av_ack_t *message);

#endif
