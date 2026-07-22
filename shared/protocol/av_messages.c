#include "av_messages.h"

#include <string.h>

/* 线格式固定为小端，不能依赖 MCU 或主机的内存布局。 */
static void put_u16_le(uint8_t *output, uint16_t value)
{
    output[0] = (uint8_t)(value & 0xFFu);
    output[1] = (uint8_t)(value >> 8);
}

static void put_u32_le(uint8_t *output, uint32_t value)
{
    output[0] = (uint8_t)(value & 0xFFu);
    output[1] = (uint8_t)((value >> 8) & 0xFFu);
    output[2] = (uint8_t)((value >> 16) & 0xFFu);
    output[3] = (uint8_t)(value >> 24);
}

static uint16_t get_u16_le(const uint8_t *input)
{
    return (uint16_t)input[0] | ((uint16_t)input[1] << 8);
}

static uint32_t get_u32_le(const uint8_t *input)
{
    return (uint32_t)input[0]
         | ((uint32_t)input[1] << 8)
         | ((uint32_t)input[2] << 16)
         | ((uint32_t)input[3] << 24);
}

static bool valid_mode(uint8_t mode)
{
    return mode == (uint8_t)AV_MODE_MANUAL
        || mode == (uint8_t)AV_MODE_AUTO;
}

static bool valid_ack_status(uint8_t status)
{
    return status <= (uint8_t)AV_ACK_INTERNAL_ERROR;
}

bool av_telemetry_pack(const av_telemetry_t *message,
                       uint8_t *payload,
                       size_t capacity,
                       uint16_t *payload_length)
{
    if(message == NULL || payload == NULL || payload_length == NULL) {
        return false;
    }
    if(capacity < AV_TELEMETRY_PAYLOAD_SIZE
       || !valid_mode((uint8_t)message->mode)) {
        return false;
    }

    put_u32_le(&payload[0], message->uptime_ms);
    put_u16_le(&payload[4], (uint16_t)message->temperature_x10);
    put_u16_le(&payload[6], message->light_adc);
    put_u16_le(&payload[8], message->temperature_adc);
    put_u16_le(&payload[10], (uint16_t)message->threshold_x10);
    payload[12] = (uint8_t)message->mode;
    payload[13] = message->alarm_active ? 1u : 0u;
    payload[14] = message->buzzer_active ? 1u : 0u;
    put_u16_le(&payload[15], message->fault_flags);
    *payload_length = AV_TELEMETRY_PAYLOAD_SIZE;
    return true;
}

bool av_telemetry_unpack(const uint8_t *payload,
                         uint16_t payload_length,
                         av_telemetry_t *message)
{
    if(payload == NULL || message == NULL
       || payload_length != AV_TELEMETRY_PAYLOAD_SIZE) {
        return false;
    }
    /* 先验证全部字节，失败时不改写调用方已有的输出对象。 */
    if(!valid_mode(payload[12]) || payload[13] > 1u || payload[14] > 1u) {
        return false;
    }

    memset(message, 0, sizeof(*message));
    message->uptime_ms = get_u32_le(&payload[0]);
    message->temperature_x10 = (int16_t)get_u16_le(&payload[4]);
    message->light_adc = get_u16_le(&payload[6]);
    message->temperature_adc = get_u16_le(&payload[8]);
    message->threshold_x10 = (int16_t)get_u16_le(&payload[10]);
    message->mode = (av_mode_t)payload[12];
    message->alarm_active = payload[13] != 0u;
    message->buzzer_active = payload[14] != 0u;
    message->fault_flags = get_u16_le(&payload[15]);
    return true;
}

bool av_mode_pack(av_mode_t mode,
                  uint8_t *payload,
                  size_t capacity,
                  uint16_t *payload_length)
{
    if(payload == NULL || payload_length == NULL || capacity < 1u
       || !valid_mode((uint8_t)mode)) {
        return false;
    }
    payload[0] = (uint8_t)mode;
    *payload_length = 1u;
    return true;
}

bool av_mode_unpack(const uint8_t *payload,
                    uint16_t payload_length,
                    av_mode_t *mode)
{
    if(payload == NULL || mode == NULL || payload_length != 1u
       || !valid_mode(payload[0])) {
        return false;
    }
    *mode = (av_mode_t)payload[0];
    return true;
}

bool av_buzzer_pack(bool enabled,
                    uint8_t *payload,
                    size_t capacity,
                    uint16_t *payload_length)
{
    if(payload == NULL || payload_length == NULL || capacity < 1u) {
        return false;
    }
    payload[0] = enabled ? 1u : 0u;
    *payload_length = 1u;
    return true;
}

bool av_buzzer_unpack(const uint8_t *payload,
                      uint16_t payload_length,
                      bool *enabled)
{
    if(payload == NULL || enabled == NULL || payload_length != 1u
       || payload[0] > 1u) {
        return false;
    }
    *enabled = payload[0] != 0u;
    return true;
}

bool av_threshold_pack(int16_t threshold_x10,
                       uint8_t *payload,
                       size_t capacity,
                       uint16_t *payload_length)
{
    if(payload == NULL || payload_length == NULL || capacity < 2u) {
        return false;
    }
    /* 阈值以摄氏度的十分之一计，协议拒绝物理范围外的命令。 */
    if(threshold_x10 < 200 || threshold_x10 > 800) {
        return false;
    }
    put_u16_le(payload, (uint16_t)threshold_x10);
    *payload_length = 2u;
    return true;
}

bool av_threshold_unpack(const uint8_t *payload,
                         uint16_t payload_length,
                         int16_t *threshold_x10)
{
    int16_t value;

    if(payload == NULL || threshold_x10 == NULL || payload_length != 2u) {
        return false;
    }
    value = (int16_t)get_u16_le(payload);
    if(value < 200 || value > 800) {
        return false;
    }
    *threshold_x10 = value;
    return true;
}

bool av_ack_pack(const av_ack_t *message,
                 uint8_t *payload,
                 size_t capacity,
                 uint16_t *payload_length)
{
    if(message == NULL || payload == NULL || payload_length == NULL) {
        return false;
    }
    if(capacity < AV_ACK_PAYLOAD_SIZE
       || !valid_ack_status((uint8_t)message->status)) {
        return false;
    }
    payload[0] = message->acknowledged_sequence;
    payload[1] = (uint8_t)message->status;
    *payload_length = AV_ACK_PAYLOAD_SIZE;
    return true;
}

bool av_ack_unpack(const uint8_t *payload,
                   uint16_t payload_length,
                   av_ack_t *message)
{
    if(payload == NULL || message == NULL
       || payload_length != AV_ACK_PAYLOAD_SIZE
       || !valid_ack_status(payload[1])) {
        return false;
    }
    message->acknowledged_sequence = payload[0];
    message->status = (av_ack_status_t)payload[1];
    return true;
}
