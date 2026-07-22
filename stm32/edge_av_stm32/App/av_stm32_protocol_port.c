#include "av_stm32_protocol_port.h"

#include "av_messages.h"
#include "av_protocol.h"

#include <string.h>

#define AV_STM32_RX_RING_CAPACITY 128u
#define AV_STM32_RX_RING_MASK (AV_STM32_RX_RING_CAPACITY - 1u)

static UART_HandleTypeDef *protocol_uart;
static av_protocol_parser_t parser;
static av_stm32_command_processor_t command_processor;
static uint8_t tx_sequence;
static uint16_t fault_flags;

/*
 * head 只由 USART 中断写，tail 只由主循环写。容量为 2 的幂，uint8_t 索引
 * 在 Cortex-M3 上可原子读写，因此不需要在主循环长时间关闭中断。
 */
static uint8_t rx_ring[AV_STM32_RX_RING_CAPACITY];
static volatile uint8_t rx_head;
static volatile uint8_t rx_tail;
static volatile uint8_t rx_overflow_pending;
static volatile uint8_t uart_error_pending;

static bool send_frame(uint8_t type,
                       const uint8_t *payload,
                       uint16_t payload_length)
{
    if(protocol_uart == NULL) {
        return false;
    }

    uint8_t frame[AV_PROTOCOL_MAX_FRAME_SIZE];
    size_t frame_length = av_protocol_encode(
        type,
        tx_sequence++,
        payload,
        payload_length,
        frame,
        sizeof(frame));
    if(frame_length == 0u) {
        return false;
    }

    if(HAL_UART_Transmit(
           protocol_uart,
           frame,
           (uint16_t)frame_length,
           100u) != HAL_OK) {
        fault_flags |= AV_STM32_FAULT_UART_IO;
        return false;
    }
    return true;
}

static void handle_frame(const av_frame_t *frame, void *context)
{
    (void)context;
    av_ack_t ack;
    if(!av_stm32_command_processor_handle(
           &command_processor, frame, &ack)) {
        return;
    }

    uint8_t payload[AV_ACK_PAYLOAD_SIZE];
    uint16_t payload_length = 0u;
    if(av_ack_pack(&ack, payload, sizeof(payload), &payload_length)) {
        send_frame((uint8_t)AV_MSG_ACK, payload, payload_length);
    }
}

void av_stm32_protocol_port_init(UART_HandleTypeDef *uart)
{
    protocol_uart = uart;
    tx_sequence = 0u;
    fault_flags = 0u;
    rx_head = 0u;
    rx_tail = 0u;
    rx_overflow_pending = 0u;
    uart_error_pending = 0u;
    memset(rx_ring, 0, sizeof(rx_ring));
    av_protocol_parser_init(&parser);
    av_stm32_command_processor_init(&command_processor);
}

void av_stm32_protocol_port_receive_byte_isr(uint8_t byte)
{
    uint8_t next = (uint8_t)((rx_head + 1u) & AV_STM32_RX_RING_MASK);
    if(next == rx_tail) {
        /* 缓冲区满时丢弃新字节，主循环中的解析器会重新搜索下一帧帧头。 */
        rx_overflow_pending = 1u;
        return;
    }

    rx_ring[rx_head] = byte;
    rx_head = next;
}

void av_stm32_protocol_port_note_uart_error_isr(void)
{
    uart_error_pending = 1u;
}

void av_stm32_protocol_port_poll(void)
{
    if(rx_overflow_pending != 0u) {
        rx_overflow_pending = 0u;
        fault_flags |= AV_STM32_FAULT_UART_RX_OVERFLOW;
    }
    if(uart_error_pending != 0u) {
        uart_error_pending = 0u;
        fault_flags |= AV_STM32_FAULT_UART_IO;
    }

    uint32_t crc_errors = parser.crc_errors;
    uint32_t length_errors = parser.length_errors;
    uint32_t version_errors = parser.version_errors;

    while(rx_tail != rx_head) {
        uint8_t byte = rx_ring[rx_tail];
        rx_tail = (uint8_t)((rx_tail + 1u) & AV_STM32_RX_RING_MASK);
        av_protocol_parser_feed(
            &parser, &byte, 1u, handle_frame, NULL);
    }

    if(parser.crc_errors != crc_errors) {
        fault_flags |= AV_STM32_FAULT_PROTOCOL_CRC;
    }
    if(parser.length_errors != length_errors) {
        fault_flags |= AV_STM32_FAULT_PROTOCOL_LENGTH;
    }
    if(parser.version_errors != version_errors) {
        fault_flags |= AV_STM32_FAULT_PROTOCOL_VERSION;
    }
}

av_stm32_control_state_t av_stm32_protocol_port_get_control_state(void)
{
    return av_stm32_command_processor_get_state(&command_processor);
}

uint16_t av_stm32_protocol_port_get_fault_flags(void)
{
    return fault_flags;
}

bool av_stm32_protocol_port_send_telemetry(
    const av_telemetry_t *telemetry)
{
    uint8_t payload[AV_TELEMETRY_PAYLOAD_SIZE];
    uint16_t payload_length = 0u;
    if(!av_telemetry_pack(
           telemetry, payload, sizeof(payload), &payload_length)) {
        return false;
    }
    return send_frame((uint8_t)AV_MSG_TELEMETRY, payload, payload_length);
}
