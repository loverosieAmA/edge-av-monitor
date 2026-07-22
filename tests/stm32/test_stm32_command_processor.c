#include "av_stm32_command_processor.h"
#include "test_harness.h"

static av_frame_t make_frame(uint8_t type,
                             uint8_t sequence,
                             const uint8_t *payload,
                             uint16_t payload_length)
{
    av_frame_t frame = {
        .version = AV_PROTOCOL_VERSION,
        .type = type,
        .sequence = sequence,
        .payload_length = payload_length
    };
    if(payload_length != 0u) {
        memcpy(frame.payload, payload, payload_length);
    }
    return frame;
}

static int test_mode_and_buzzer_rules(void)
{
    av_stm32_command_processor_t processor;
    av_stm32_command_processor_init(&processor);
    av_stm32_control_state_t state =
        av_stm32_command_processor_get_state(&processor);
    TEST_ASSERT_TRUE(state.mode == AV_MODE_AUTO);
    TEST_ASSERT_TRUE(state.threshold_x10 == 330);
    TEST_ASSERT_TRUE(!state.manual_buzzer_enabled);

    uint8_t payload[2];
    uint16_t payload_length = 0u;
    av_ack_t ack;

    TEST_ASSERT_TRUE(av_buzzer_pack(
        true, payload, sizeof(payload), &payload_length));
    av_frame_t frame = make_frame(
        AV_MSG_SET_BUZZER, 1u, payload, payload_length);
    TEST_ASSERT_TRUE(av_stm32_command_processor_handle(
        &processor, &frame, &ack));
    TEST_ASSERT_TRUE(ack.acknowledged_sequence == 1u);
    TEST_ASSERT_TRUE(ack.status == AV_ACK_INVALID_STATE);

    TEST_ASSERT_TRUE(av_mode_pack(
        AV_MODE_MANUAL, payload, sizeof(payload), &payload_length));
    frame = make_frame(AV_MSG_SET_MODE, 2u, payload, payload_length);
    TEST_ASSERT_TRUE(av_stm32_command_processor_handle(
        &processor, &frame, &ack));
    TEST_ASSERT_TRUE(ack.status == AV_ACK_OK);

    TEST_ASSERT_TRUE(av_buzzer_pack(
        true, payload, sizeof(payload), &payload_length));
    frame = make_frame(AV_MSG_SET_BUZZER, 3u, payload, payload_length);
    TEST_ASSERT_TRUE(av_stm32_command_processor_handle(
        &processor, &frame, &ack));
    state = av_stm32_command_processor_get_state(&processor);
    TEST_ASSERT_TRUE(ack.status == AV_ACK_OK);
    TEST_ASSERT_TRUE(state.manual_buzzer_enabled);

    TEST_ASSERT_TRUE(av_mode_pack(
        AV_MODE_AUTO, payload, sizeof(payload), &payload_length));
    frame = make_frame(AV_MSG_SET_MODE, 4u, payload, payload_length);
    TEST_ASSERT_TRUE(av_stm32_command_processor_handle(
        &processor, &frame, &ack));
    state = av_stm32_command_processor_get_state(&processor);
    TEST_ASSERT_TRUE(state.mode == AV_MODE_AUTO);
    TEST_ASSERT_TRUE(!state.manual_buzzer_enabled);
    return EXIT_SUCCESS;
}

static int test_threshold_validation_and_unknown_command(void)
{
    av_stm32_command_processor_t processor;
    av_stm32_command_processor_init(&processor);
    av_ack_t ack;
    uint8_t payload[2];
    uint16_t payload_length = 0u;

    TEST_ASSERT_TRUE(av_threshold_pack(
        400, payload, sizeof(payload), &payload_length));
    av_frame_t frame = make_frame(
        AV_MSG_SET_THRESHOLD, 10u, payload, payload_length);
    TEST_ASSERT_TRUE(av_stm32_command_processor_handle(
        &processor, &frame, &ack));
    TEST_ASSERT_TRUE(ack.status == AV_ACK_OK);
    TEST_ASSERT_TRUE(
        av_stm32_command_processor_get_state(&processor).threshold_x10 == 400);

    payload[0] = 199u;
    payload[1] = 0u;
    frame = make_frame(AV_MSG_SET_THRESHOLD, 11u, payload, 2u);
    TEST_ASSERT_TRUE(av_stm32_command_processor_handle(
        &processor, &frame, &ack));
    TEST_ASSERT_TRUE(ack.status == AV_ACK_INVALID_VALUE);

    frame = make_frame(0x55u, 12u, NULL, 0u);
    TEST_ASSERT_TRUE(av_stm32_command_processor_handle(
        &processor, &frame, &ack));
    TEST_ASSERT_TRUE(ack.status == AV_ACK_INVALID_COMMAND);
    return EXIT_SUCCESS;
}

static int test_duplicate_sequence_does_not_repeat_side_effect(void)
{
    av_stm32_command_processor_t processor;
    av_stm32_command_processor_init(&processor);
    av_ack_t ack;
    uint8_t payload[1];
    uint16_t payload_length = 0u;

    TEST_ASSERT_TRUE(av_mode_pack(
        AV_MODE_MANUAL, payload, sizeof(payload), &payload_length));
    av_frame_t frame = make_frame(
        AV_MSG_SET_MODE, 20u, payload, payload_length);
    TEST_ASSERT_TRUE(av_stm32_command_processor_handle(
        &processor, &frame, &ack));

    TEST_ASSERT_TRUE(av_buzzer_pack(
        true, payload, sizeof(payload), &payload_length));
    frame = make_frame(AV_MSG_SET_BUZZER, 21u, payload, payload_length);
    TEST_ASSERT_TRUE(av_stm32_command_processor_handle(
        &processor, &frame, &ack));
    TEST_ASSERT_TRUE(ack.status == AV_ACK_OK);

    TEST_ASSERT_TRUE(av_buzzer_pack(
        false, payload, sizeof(payload), &payload_length));
    frame = make_frame(AV_MSG_SET_BUZZER, 21u, payload, payload_length);
    TEST_ASSERT_TRUE(av_stm32_command_processor_handle(
        &processor, &frame, &ack));
    TEST_ASSERT_TRUE(ack.status == AV_ACK_OK);
    TEST_ASSERT_TRUE(
        av_stm32_command_processor_get_state(&processor)
            .manual_buzzer_enabled);
    return EXIT_SUCCESS;
}

int main(void)
{
    if(test_mode_and_buzzer_rules() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    if(test_threshold_validation_and_unknown_command() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    if(test_duplicate_sequence_does_not_repeat_side_effect() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
