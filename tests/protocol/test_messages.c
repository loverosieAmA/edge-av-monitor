#include "av_messages.h"
#include "test_harness.h"

static int test_telemetry_exact_layout_and_round_trip(void)
{
    const av_telemetry_t input = {
        .uptime_ms = 0x01020304u,
        .temperature_x10 = -55,
        .light_adc = 0x1234u,
        .temperature_adc = 0x5678u,
        .threshold_x10 = 330,
        .mode = AV_MODE_AUTO,
        .alarm_active = true,
        .buzzer_active = false,
        .fault_flags = 0x00A5u
    };
    static const uint8_t expected[AV_TELEMETRY_PAYLOAD_SIZE] = {
        0x04u, 0x03u, 0x02u, 0x01u,
        0xC9u, 0xFFu,
        0x34u, 0x12u,
        0x78u, 0x56u,
        0x4Au, 0x01u,
        0x01u, 0x01u, 0x00u,
        0xA5u, 0x00u
    };
    uint8_t payload[AV_TELEMETRY_PAYLOAD_SIZE] = {0};
    uint16_t payload_length = 0u;
    av_telemetry_t output = {0};

    TEST_ASSERT_TRUE(av_telemetry_pack(
        &input, payload, sizeof(payload), &payload_length));
    TEST_ASSERT_EQ_U16(AV_TELEMETRY_PAYLOAD_SIZE, payload_length);
    TEST_ASSERT_MEM_EQ(expected, payload, sizeof(expected));
    TEST_ASSERT_TRUE(av_telemetry_unpack(payload, payload_length, &output));
    TEST_ASSERT_TRUE(input.uptime_ms == output.uptime_ms);
    TEST_ASSERT_TRUE(input.temperature_x10 == output.temperature_x10);
    TEST_ASSERT_TRUE(input.light_adc == output.light_adc);
    TEST_ASSERT_TRUE(input.temperature_adc == output.temperature_adc);
    TEST_ASSERT_TRUE(input.threshold_x10 == output.threshold_x10);
    TEST_ASSERT_TRUE(input.mode == output.mode);
    TEST_ASSERT_TRUE(input.alarm_active == output.alarm_active);
    TEST_ASSERT_TRUE(input.buzzer_active == output.buzzer_active);
    TEST_ASSERT_TRUE(input.fault_flags == output.fault_flags);
    return EXIT_SUCCESS;
}

static int test_command_validation(void)
{
    uint8_t payload[2] = {0};
    uint16_t payload_length = 0u;
    av_mode_t mode = AV_MODE_MANUAL;
    bool buzzer = false;
    int16_t threshold = 0;

    TEST_ASSERT_TRUE(av_mode_pack(
        AV_MODE_AUTO, payload, sizeof(payload), &payload_length));
    TEST_ASSERT_TRUE(av_mode_unpack(payload, payload_length, &mode));
    TEST_ASSERT_EQ_U8(AV_MODE_AUTO, mode);

    TEST_ASSERT_TRUE(av_buzzer_pack(
        true, payload, sizeof(payload), &payload_length));
    TEST_ASSERT_TRUE(av_buzzer_unpack(payload, payload_length, &buzzer));
    TEST_ASSERT_TRUE(buzzer);

    TEST_ASSERT_TRUE(av_threshold_pack(
        330, payload, sizeof(payload), &payload_length));
    TEST_ASSERT_TRUE(av_threshold_unpack(payload, payload_length, &threshold));
    TEST_ASSERT_EQ_U16(330u, (uint16_t)threshold);

    TEST_ASSERT_TRUE(!av_threshold_pack(
        199, payload, sizeof(payload), &payload_length));
    TEST_ASSERT_TRUE(!av_threshold_pack(
        801, payload, sizeof(payload), &payload_length));
    TEST_ASSERT_TRUE(!av_threshold_pack(
        330, payload, 1u, &payload_length));
    return EXIT_SUCCESS;
}

static int test_ack_round_trip_and_invalid_status(void)
{
    const av_ack_t input = {
        .acknowledged_sequence = 0x5Au,
        .status = AV_ACK_INVALID_STATE
    };
    uint8_t payload[AV_ACK_PAYLOAD_SIZE] = {0};
    uint16_t payload_length = 0u;
    av_ack_t output = {0};

    TEST_ASSERT_TRUE(av_ack_pack(
        &input, payload, sizeof(payload), &payload_length));
    TEST_ASSERT_EQ_U8(0x5Au, payload[0]);
    TEST_ASSERT_EQ_U8(AV_ACK_INVALID_STATE, payload[1]);
    TEST_ASSERT_TRUE(av_ack_unpack(payload, payload_length, &output));
    TEST_ASSERT_EQ_U8(input.acknowledged_sequence,
                      output.acknowledged_sequence);
    TEST_ASSERT_EQ_U8(input.status, output.status);

    payload[1] = 0xFFu;
    TEST_ASSERT_TRUE(!av_ack_unpack(payload, sizeof(payload), &output));
    return EXIT_SUCCESS;
}

int main(void)
{
    if(test_telemetry_exact_layout_and_round_trip() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    if(test_command_validation() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    if(test_ack_round_trip_and_invalid_status() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
