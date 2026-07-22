#include "av_protocol.h"

#include "av_crc16.h"

#include <string.h>

static void parser_align_to_header(av_protocol_parser_t *parser)
{
    size_t start = 0u;

    /* 故障恢复只保留可能成为下一帧开头的后缀，避免噪声无限占用固定缓冲区。 */
    while(start + 1u < parser->used) {
        if(parser->buffer[start] == AV_PROTOCOL_SOF0
           && parser->buffer[start + 1u] == AV_PROTOCOL_SOF1) {
            break;
        }
        start++;
    }

    if(start + 1u < parser->used) {
        if(start != 0u) {
            memmove(parser->buffer,
                    &parser->buffer[start],
                    parser->used - start);
            parser->used -= start;
        }
    } else if(parser->used != 0u
              && parser->buffer[parser->used - 1u] == AV_PROTOCOL_SOF0) {
        /* 单独的 SOF0 仍可能在下一次输入时与 SOF1 组成帧头。 */
        parser->buffer[0] = AV_PROTOCOL_SOF0;
        parser->used = 1u;
    } else {
        parser->used = 0u;
    }
    parser->expected = 0u;
}

size_t av_protocol_encode(uint8_t type,
                          uint8_t sequence,
                          const uint8_t *payload,
                          uint16_t payload_length,
                          uint8_t *output,
                          size_t output_capacity)
{
    size_t frame_length = AV_PROTOCOL_HEADER_SIZE
                        + (size_t)payload_length
                        + AV_PROTOCOL_CRC_SIZE;

    if(output == NULL || payload_length > AV_PROTOCOL_MAX_PAYLOAD) {
        return 0u;
    }
    if(payload_length != 0u && payload == NULL) {
        return 0u;
    }
    if(output_capacity < frame_length) {
        return 0u;
    }

    output[0] = AV_PROTOCOL_SOF0;
    output[1] = AV_PROTOCOL_SOF1;
    output[2] = AV_PROTOCOL_VERSION;
    output[3] = type;
    output[4] = sequence;
    output[5] = (uint8_t)(payload_length & 0xFFu);
    output[6] = (uint8_t)(payload_length >> 8);

    if(payload_length != 0u) {
        memcpy(&output[AV_PROTOCOL_HEADER_SIZE], payload, payload_length);
    }

    /* CRC 排除同步字节，覆盖版本、控制字段、长度与有效载荷。 */
    uint16_t crc = av_crc16_ccitt_false(
        &output[2], 5u + (size_t)payload_length);
    output[AV_PROTOCOL_HEADER_SIZE + payload_length] =
        (uint8_t)(crc & 0xFFu);
    output[AV_PROTOCOL_HEADER_SIZE + payload_length + 1u] =
        (uint8_t)(crc >> 8);

    return frame_length;
}

void av_protocol_parser_init(av_protocol_parser_t *parser)
{
    if(parser != NULL) {
        memset(parser, 0, sizeof(*parser));
    }
}

static void parser_discard_first_byte(av_protocol_parser_t *parser)
{
    /* 只丢弃一个字节，后续字节可能正好包含嵌套在错误帧中的有效同步字。 */
    if(parser->used > 1u) {
        memmove(parser->buffer, &parser->buffer[1], parser->used - 1u);
    }
    if(parser->used != 0u) {
        parser->used--;
    }
    parser->expected = 0u;
}

static size_t parser_process_buffer(av_protocol_parser_t *parser,
                                    av_frame_handler_t handler,
                                    void *context)
{
    size_t delivered = 0u;

    for(;;) {
        parser_align_to_header(parser);

        if(parser->used < AV_PROTOCOL_HEADER_SIZE) {
            return delivered;
        }

        uint16_t payload_length = (uint16_t)parser->buffer[5]
                                | ((uint16_t)parser->buffer[6] << 8);
        if(payload_length > AV_PROTOCOL_MAX_PAYLOAD) {
            parser->length_errors++;
            parser_discard_first_byte(parser);
            continue;
        }
        parser->expected = AV_PROTOCOL_HEADER_SIZE
                         + (size_t)payload_length
                         + AV_PROTOCOL_CRC_SIZE;

        if(parser->used < parser->expected) {
            return delivered;
        }

        uint16_t received_crc =
            (uint16_t)parser->buffer[AV_PROTOCOL_HEADER_SIZE + payload_length]
            | ((uint16_t)parser->buffer[
                   AV_PROTOCOL_HEADER_SIZE + payload_length + 1u] << 8);
        uint16_t calculated_crc = av_crc16_ccitt_false(
            &parser->buffer[2], 5u + (size_t)payload_length);

        if(parser->buffer[2] != AV_PROTOCOL_VERSION) {
            parser->version_errors++;
            parser_discard_first_byte(parser);
            continue;
        }
        if(received_crc != calculated_crc) {
            parser->crc_errors++;
            parser_discard_first_byte(parser);
            continue;
        }

        av_frame_t frame;
        memset(&frame, 0, sizeof(frame));
        frame.version = parser->buffer[2];
        frame.type = parser->buffer[3];
        frame.sequence = parser->buffer[4];
        frame.payload_length = payload_length;
        if(payload_length != 0u) {
            memcpy(frame.payload,
                   &parser->buffer[AV_PROTOCOL_HEADER_SIZE],
                   payload_length);
        }

        size_t remaining = parser->used - parser->expected;
        if(remaining != 0u) {
            memmove(parser->buffer,
                    &parser->buffer[parser->expected],
                    remaining);
        }
        parser->used = remaining;
        parser->expected = 0u;

        /* frame 为栈对象；回调只能在本次调用中读取，若需保留必须自行复制。 */
        if(handler != NULL) {
            handler(&frame, context);
        }
        delivered++;
    }
}

static size_t parser_accept_byte(av_protocol_parser_t *parser,
                                 uint8_t byte,
                                 av_frame_handler_t handler,
                                 void *context)
{
    if(parser->used >= sizeof(parser->buffer)) {
        parser->length_errors++;
        parser_discard_first_byte(parser);
    }

    parser->buffer[parser->used++] = byte;
    return parser_process_buffer(parser, handler, context);
}

size_t av_protocol_parser_feed(av_protocol_parser_t *parser,
                               const uint8_t *data,
                               size_t length,
                               av_frame_handler_t handler,
                               void *context)
{
    if(parser == NULL || (data == NULL && length != 0u)) {
        return 0u;
    }

    size_t delivered = 0u;
    for(size_t i = 0; i < length; ++i) {
        delivered += parser_accept_byte(parser, data[i], handler, context);
    }
    return delivered;
}
