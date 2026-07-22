#ifndef AV_STM32_COMMAND_PROCESSOR_H
#define AV_STM32_COMMAND_PROCESSOR_H

#include "av_messages.h"
#include "av_protocol.h"

#include <stdbool.h>
#include <stdint.h>

#define AV_STM32_ACK_CACHE_SIZE 4u

typedef struct {
    av_mode_t mode;
    bool manual_buzzer_enabled;
    int16_t threshold_x10;
} av_stm32_control_state_t;

typedef struct {
    bool valid;
    uint8_t sequence;
    av_ack_status_t status;
} av_stm32_cached_ack_t;

typedef struct {
    av_stm32_control_state_t state;
    av_stm32_cached_ack_t ack_cache[AV_STM32_ACK_CACHE_SIZE];
    uint8_t next_cache_slot;
} av_stm32_command_processor_t;

void av_stm32_command_processor_init(
    av_stm32_command_processor_t *processor);

av_stm32_control_state_t av_stm32_command_processor_get_state(
    const av_stm32_command_processor_t *processor);

/*
 * 每个收到的帧都生成 ACK。重复 sequence 直接返回缓存结果，不再次执行
 * 命令副作用，从而让 Linux 超时重发保持幂等。
 */
bool av_stm32_command_processor_handle(
    av_stm32_command_processor_t *processor,
    const av_frame_t *frame,
    av_ack_t *ack);

#endif
