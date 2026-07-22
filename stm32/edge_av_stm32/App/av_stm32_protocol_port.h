#ifndef AV_STM32_PROTOCOL_PORT_H
#define AV_STM32_PROTOCOL_PORT_H

#include "av_stm32_command_processor.h"
#include "stm32f1xx_hal.h"

#include <stdbool.h>
#include <stdint.h>

#define AV_STM32_FAULT_UART_RX_OVERFLOW 0x0001u
#define AV_STM32_FAULT_PROTOCOL_CRC 0x0002u
#define AV_STM32_FAULT_PROTOCOL_LENGTH 0x0004u
#define AV_STM32_FAULT_PROTOCOL_VERSION 0x0008u
#define AV_STM32_FAULT_UART_IO 0x0010u

void av_stm32_protocol_port_init(UART_HandleTypeDef *uart);

/* 中断上下文只入队，不解析协议，也不调用阻塞式 HAL_UART_Transmit。 */
void av_stm32_protocol_port_receive_byte_isr(uint8_t byte);
void av_stm32_protocol_port_note_uart_error_isr(void);

/* 只能由主循环调用，负责消费字节、执行命令并发送 ACK。 */
void av_stm32_protocol_port_poll(void);

av_stm32_control_state_t av_stm32_protocol_port_get_control_state(void);
uint16_t av_stm32_protocol_port_get_fault_flags(void);
bool av_stm32_protocol_port_send_telemetry(
    const av_telemetry_t *telemetry);

#endif
