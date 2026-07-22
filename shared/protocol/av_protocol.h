#ifndef AV_PROTOCOL_H
#define AV_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

#define AV_PROTOCOL_SOF0 0xA5u
#define AV_PROTOCOL_SOF1 0x5Au
#define AV_PROTOCOL_VERSION 1u
#define AV_PROTOCOL_MAX_PAYLOAD 64u
#define AV_PROTOCOL_HEADER_SIZE 7u
#define AV_PROTOCOL_CRC_SIZE 2u
#define AV_PROTOCOL_MAX_FRAME_SIZE \
    (AV_PROTOCOL_HEADER_SIZE + AV_PROTOCOL_MAX_PAYLOAD + AV_PROTOCOL_CRC_SIZE)

typedef struct {
    uint8_t version;
    uint8_t type;
    uint8_t sequence;
    uint16_t payload_length;
    uint8_t payload[AV_PROTOCOL_MAX_PAYLOAD];
} av_frame_t;

typedef struct {
    uint8_t buffer[AV_PROTOCOL_MAX_FRAME_SIZE];
    size_t used;
    size_t expected;
    uint32_t crc_errors;
    uint32_t length_errors;
    uint32_t version_errors;
} av_protocol_parser_t;

typedef void (*av_frame_handler_t)(const av_frame_t *frame, void *context);

size_t av_protocol_encode(uint8_t type,
                          uint8_t sequence,
                          const uint8_t *payload,
                          uint16_t payload_length,
                          uint8_t *output,
                          size_t output_capacity);

void av_protocol_parser_init(av_protocol_parser_t *parser);

size_t av_protocol_parser_feed(av_protocol_parser_t *parser,
                               const uint8_t *data,
                               size_t length,
                               av_frame_handler_t handler,
                               void *context);

#endif
