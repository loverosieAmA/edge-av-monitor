#include "av_stm32_command_processor.h"

#include <string.h>

static bool find_cached_ack(const av_stm32_command_processor_t *processor,
                            uint8_t sequence,
                            av_ack_status_t *status)
{
    for(size_t i = 0u; i < AV_STM32_ACK_CACHE_SIZE; ++i) {
        const av_stm32_cached_ack_t *cached = &processor->ack_cache[i];
        if(cached->valid && cached->sequence == sequence) {
            *status = cached->status;
            return true;
        }
    }
    return false;
}

static void cache_ack(av_stm32_command_processor_t *processor,
                      uint8_t sequence,
                      av_ack_status_t status)
{
    av_stm32_cached_ack_t *slot =
        &processor->ack_cache[processor->next_cache_slot];
    slot->valid = true;
    slot->sequence = sequence;
    slot->status = status;
    processor->next_cache_slot = (uint8_t)(
        (processor->next_cache_slot + 1u) % AV_STM32_ACK_CACHE_SIZE);
}

void av_stm32_command_processor_init(
    av_stm32_command_processor_t *processor)
{
    if(processor == NULL) {
        return;
    }

    memset(processor, 0, sizeof(*processor));
    processor->state.mode = AV_MODE_AUTO;
    processor->state.threshold_x10 = 330;
}

av_stm32_control_state_t av_stm32_command_processor_get_state(
    const av_stm32_command_processor_t *processor)
{
    av_stm32_control_state_t state = {0};
    if(processor != NULL) {
        state = processor->state;
    }
    return state;
}

bool av_stm32_command_processor_handle(
    av_stm32_command_processor_t *processor,
    const av_frame_t *frame,
    av_ack_t *ack)
{
    if(processor == NULL || frame == NULL || ack == NULL) {
        return false;
    }

    ack->acknowledged_sequence = frame->sequence;
    if(find_cached_ack(processor, frame->sequence, &ack->status)) {
        /*
         * sequence 已处理过时不再解码 payload。即使重发帧内容异常变化，
         * 也只能得到第一次处理结果，避免命令副作用执行两次。
         */
        return true;
    }

    av_ack_status_t status = AV_ACK_OK;
    if(frame->type == (uint8_t)AV_MSG_SET_MODE) {
        av_mode_t mode;
        if(!av_mode_unpack(frame->payload, frame->payload_length, &mode)) {
            status = AV_ACK_INVALID_VALUE;
        } else {
            processor->state.mode = mode;
            if(mode == AV_MODE_AUTO) {
                /* 回到自动模式时清除旧的手动请求，避免以后再次进入手动即响。 */
                processor->state.manual_buzzer_enabled = false;
            }
        }
    } else if(frame->type == (uint8_t)AV_MSG_SET_BUZZER) {
        bool enabled = false;
        if(!av_buzzer_unpack(
               frame->payload, frame->payload_length, &enabled)) {
            status = AV_ACK_INVALID_VALUE;
        } else if(processor->state.mode != AV_MODE_MANUAL) {
            status = AV_ACK_INVALID_STATE;
        } else {
            processor->state.manual_buzzer_enabled = enabled;
        }
    } else if(frame->type == (uint8_t)AV_MSG_SET_THRESHOLD) {
        int16_t threshold_x10 = 0;
        if(!av_threshold_unpack(
               frame->payload,
               frame->payload_length,
               &threshold_x10)) {
            status = AV_ACK_INVALID_VALUE;
        } else {
            processor->state.threshold_x10 = threshold_x10;
        }
    } else {
        status = AV_ACK_INVALID_COMMAND;
    }

    ack->status = status;
    cache_ack(processor, frame->sequence, status);
    return true;
}
