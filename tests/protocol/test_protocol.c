#include "av_protocol.h"
#include "test_harness.h"

typedef struct {
    size_t count;
    av_frame_t last;
} collector_t;

static void collect_frame(const av_frame_t *frame, void *context)
{
    collector_t *collector = context;

    collector->last = *frame;
    collector->count++;
}

static int test_encode_and_fragmented_parse(void)
{
    static const uint8_t payload[] = {0x10u, 0x20u, 0x30u};
    uint8_t encoded[AV_PROTOCOL_MAX_FRAME_SIZE];
    size_t encoded_length = av_protocol_encode(
        0x11u, 0x42u, payload, sizeof(payload), encoded, sizeof(encoded));

    TEST_ASSERT_EQ_SIZE(12u, encoded_length);
    TEST_ASSERT_EQ_U8(AV_PROTOCOL_SOF0, encoded[0]);
    TEST_ASSERT_EQ_U8(AV_PROTOCOL_SOF1, encoded[1]);

    av_protocol_parser_t parser;
    collector_t collector = {0};
    av_protocol_parser_init(&parser);

    for(size_t i = 0; i < encoded_length; ++i) {
        av_protocol_parser_feed(
            &parser, &encoded[i], 1u, collect_frame, &collector);
    }

    TEST_ASSERT_EQ_SIZE(1u, collector.count);
    TEST_ASSERT_EQ_U8(0x11u, collector.last.type);
    TEST_ASSERT_EQ_U8(0x42u, collector.last.sequence);
    TEST_ASSERT_EQ_U16(sizeof(payload), collector.last.payload_length);
    TEST_ASSERT_MEM_EQ(payload, collector.last.payload, sizeof(payload));
    return EXIT_SUCCESS;
}

static int test_concatenated_frames(void)
{
    uint8_t first[AV_PROTOCOL_MAX_FRAME_SIZE];
    uint8_t second[AV_PROTOCOL_MAX_FRAME_SIZE];
    uint8_t stream[AV_PROTOCOL_MAX_FRAME_SIZE * 2u];
    static const uint8_t one[] = {1u};
    static const uint8_t two[] = {2u};

    size_t first_length = av_protocol_encode(
        0x20u, 1u, one, sizeof(one), first, sizeof(first));
    size_t second_length = av_protocol_encode(
        0x20u, 2u, two, sizeof(two), second, sizeof(second));

    memcpy(stream, first, first_length);
    memcpy(stream + first_length, second, second_length);

    av_protocol_parser_t parser;
    collector_t collector = {0};
    av_protocol_parser_init(&parser);
    size_t delivered = av_protocol_parser_feed(
        &parser,
        stream,
        first_length + second_length,
        collect_frame,
        &collector);

    TEST_ASSERT_EQ_SIZE(2u, delivered);
    TEST_ASSERT_EQ_SIZE(2u, collector.count);
    TEST_ASSERT_EQ_U8(2u, collector.last.sequence);
    return EXIT_SUCCESS;
}

static int test_crc_error_does_not_hide_next_frame(void)
{
    uint8_t valid[AV_PROTOCOL_MAX_FRAME_SIZE];
    uint8_t stream[AV_PROTOCOL_MAX_FRAME_SIZE * 2u];
    static const uint8_t payload[] = {0x55u, 0xAAu};
    size_t length = av_protocol_encode(
        0x30u, 7u, payload, sizeof(payload), valid, sizeof(valid));

    memcpy(stream, valid, length);
    stream[length - 1u] ^= 0x01u;
    memcpy(stream + length, valid, length);

    av_protocol_parser_t parser;
    collector_t collector = {0};
    av_protocol_parser_init(&parser);
    av_protocol_parser_feed(
        &parser, stream, length * 2u, collect_frame, &collector);

    TEST_ASSERT_EQ_SIZE(1u, collector.count);
    TEST_ASSERT_EQ_SIZE(1u, parser.crc_errors);
    return EXIT_SUCCESS;
}

static int test_oversized_length_resynchronizes(void)
{
    static const uint8_t malformed[] = {
        AV_PROTOCOL_SOF0, AV_PROTOCOL_SOF1, AV_PROTOCOL_VERSION,
        0x01u, 0x01u, 65u, 0u
    };
    uint8_t valid[AV_PROTOCOL_MAX_FRAME_SIZE];
    uint8_t stream[sizeof(malformed) + AV_PROTOCOL_MAX_FRAME_SIZE];
    size_t valid_length = av_protocol_encode(
        0x40u, 9u, NULL, 0u, valid, sizeof(valid));

    memcpy(stream, malformed, sizeof(malformed));
    memcpy(stream + sizeof(malformed), valid, valid_length);

    av_protocol_parser_t parser;
    collector_t collector = {0};
    av_protocol_parser_init(&parser);
    av_protocol_parser_feed(
        &parser,
        stream,
        sizeof(malformed) + valid_length,
        collect_frame,
        &collector);

    TEST_ASSERT_EQ_SIZE(1u, collector.count);
    TEST_ASSERT_EQ_SIZE(1u, parser.length_errors);
    TEST_ASSERT_EQ_U8(9u, collector.last.sequence);
    return EXIT_SUCCESS;
}

static int test_corrupted_in_range_length_recovers_nested_frame(void)
{
    uint8_t corrupted[AV_PROTOCOL_MAX_FRAME_SIZE];
    uint8_t valid[AV_PROTOCOL_MAX_FRAME_SIZE];
    uint8_t stream[AV_PROTOCOL_MAX_FRAME_SIZE * 2u];
    static const uint8_t payload[] = {0x33u};
    size_t corrupted_length = av_protocol_encode(
        0x50u, 10u, payload, sizeof(payload), corrupted, sizeof(corrupted));
    size_t valid_length = av_protocol_encode(
        0x50u, 11u, payload, sizeof(payload), valid, sizeof(valid));

    /* 仅 1 字节长度被破坏为 11，使解析器吞入后续完整帧后才发现 CRC 错误。 */
    corrupted[5] = 11u;
    memcpy(stream, corrupted, corrupted_length);
    memcpy(stream + corrupted_length, valid, valid_length);

    av_protocol_parser_t parser;
    collector_t collector = {0};
    av_protocol_parser_init(&parser);
    av_protocol_parser_feed(
        &parser,
        stream,
        corrupted_length + valid_length,
        collect_frame,
        &collector);

    TEST_ASSERT_EQ_SIZE(1u, collector.count);
    TEST_ASSERT_EQ_U8(11u, collector.last.sequence);
    TEST_ASSERT_EQ_SIZE(1u, parser.crc_errors);
    return EXIT_SUCCESS;
}

int main(void)
{
    if(test_encode_and_fragmented_parse() != EXIT_SUCCESS) return EXIT_FAILURE;
    if(test_concatenated_frames() != EXIT_SUCCESS) return EXIT_FAILURE;
    if(test_crc_error_does_not_hide_next_frame() != EXIT_SUCCESS) return EXIT_FAILURE;
    if(test_oversized_length_resynchronizes() != EXIT_SUCCESS) return EXIT_FAILURE;
    if(test_corrupted_in_range_length_recovers_nested_frame() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
