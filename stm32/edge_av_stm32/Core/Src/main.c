#include "main.h"

#include "adc.h"
#include "av_stm32_protocol_port.h"
#include "gpio.h"
#include "usart.h"

#include <stdbool.h>
#include <stdint.h>

static uint8_t uart_rx_byte;
static uint16_t light_adc;
static uint16_t temperature_adc;
static int16_t temperature_x10;

void SystemClock_Config(void);

static uint16_t read_adc_channel(uint32_t channel)
{
    ADC_ChannelConfTypeDef config = {0};
    config.Channel = channel;
    config.Rank = ADC_REGULAR_RANK_1;
    config.SamplingTime = ADC_SAMPLETIME_71CYCLES_5;

    if(HAL_ADC_ConfigChannel(&hadc1, &config) != HAL_OK) {
        Error_Handler();
    }
    if(HAL_ADC_Start(&hadc1) != HAL_OK) {
        Error_Handler();
    }

    uint16_t value = 0u;
    if(HAL_ADC_PollForConversion(&hadc1, 100u) == HAL_OK) {
        value = (uint16_t)HAL_ADC_GetValue(&hadc1);
    }
    HAL_ADC_Stop(&hadc1);
    return value;
}

static uint16_t read_adc_average(uint32_t channel)
{
    uint32_t sum = 0u;
    for(uint8_t sample = 0u; sample < 8u; ++sample) {
        sum += read_adc_channel(channel);
        HAL_Delay(2u);
    }
    return (uint16_t)(sum / 8u);
}

static int16_t adc_to_temperature_x10(uint16_t adc)
{
    /*
     * 保留原硬件实测得到的近似反向映射：ADC 4095 约 15.0 C，ADC 0 约
     * 45.0 C。后续标定只需要替换本函数，不影响线上的 x10 整数协议。
     */
    int32_t value = 450 - ((int32_t)adc * 300) / 4095;
    if(value < 0) {
        value = 0;
    } else if(value > 800) {
        value = 800;
    }
    return (int16_t)value;
}

static void buzzer_set(bool enabled)
{
    /* PB1 蜂鸣器低电平有效，关闭时必须主动恢复高电平。 */
    HAL_GPIO_WritePin(BUZZER_GPIO_Port,
                      BUZZER_Pin,
                      enabled ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

static bool calculate_buzzer_state(av_stm32_control_state_t control)
{
    if(control.mode == AV_MODE_MANUAL) {
        return control.manual_buzzer_enabled;
    }
    return temperature_x10 >= control.threshold_x10;
}

static void sample_and_send_telemetry(void)
{
    light_adc = read_adc_average(ADC_CHANNEL_0);
    temperature_adc = read_adc_average(ADC_CHANNEL_1);
    temperature_x10 = adc_to_temperature_x10(temperature_adc);

    av_stm32_control_state_t control =
        av_stm32_protocol_port_get_control_state();
    bool buzzer_active = calculate_buzzer_state(control);
    buzzer_set(buzzer_active);

    av_telemetry_t telemetry = {
        .uptime_ms = HAL_GetTick(),
        .temperature_x10 = temperature_x10,
        .light_adc = light_adc,
        .temperature_adc = temperature_adc,
        .threshold_x10 = control.threshold_x10,
        .mode = control.mode,
        .alarm_active = buzzer_active,
        .buzzer_active = buzzer_active,
        .fault_flags = av_stm32_protocol_port_get_fault_flags()
    };
    av_stm32_protocol_port_send_telemetry(&telemetry);
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *uart)
{
    if(uart->Instance != USART1) {
        return;
    }

    av_stm32_protocol_port_receive_byte_isr(uart_rx_byte);
    if(HAL_UART_Receive_IT(&huart1, &uart_rx_byte, 1u) != HAL_OK) {
        av_stm32_protocol_port_note_uart_error_isr();
    }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *uart)
{
    if(uart->Instance != USART1) {
        return;
    }

    av_stm32_protocol_port_note_uart_error_isr();
    HAL_UART_Receive_IT(&huart1, &uart_rx_byte, 1u);
}

int main(void)
{
    HAL_Init();
    SystemClock_Config();

    MX_GPIO_Init();
    MX_USART1_UART_Init();
    MX_ADC1_Init();

    if(HAL_ADCEx_Calibration_Start(&hadc1) != HAL_OK) {
        Error_Handler();
    }

    av_stm32_protocol_port_init(&huart1);
    if(HAL_UART_Receive_IT(&huart1, &uart_rx_byte, 1u) != HAL_OK) {
        Error_Handler();
    }
    buzzer_set(false);

    uint32_t last_telemetry_ms = HAL_GetTick();
    while(1) {
        /* ACK 处理不等待 500 ms 采样周期，保证命令可以及时得到响应。 */
        av_stm32_protocol_port_poll();

        av_stm32_control_state_t control =
            av_stm32_protocol_port_get_control_state();
        buzzer_set(calculate_buzzer_state(control));

        uint32_t now_ms = HAL_GetTick();
        if((uint32_t)(now_ms - last_telemetry_ms) >= 500u) {
            last_telemetry_ms = now_ms;
            sample_and_send_telemetry();
            HAL_GPIO_TogglePin(LED_GPIO_Port, LED_Pin);
        }
    }
}

void SystemClock_Config(void)
{
    RCC_OscInitTypeDef oscillator = {0};
    RCC_ClkInitTypeDef clocks = {0};
    RCC_PeriphCLKInitTypeDef peripheral_clock = {0};

    oscillator.OscillatorType = RCC_OSCILLATORTYPE_HSI;
    oscillator.HSIState = RCC_HSI_ON;
    oscillator.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    oscillator.PLL.PLLState = RCC_PLL_NONE;
    if(HAL_RCC_OscConfig(&oscillator) != HAL_OK) {
        Error_Handler();
    }

    clocks.ClockType = RCC_CLOCKTYPE_HCLK
        | RCC_CLOCKTYPE_SYSCLK
        | RCC_CLOCKTYPE_PCLK1
        | RCC_CLOCKTYPE_PCLK2;
    clocks.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
    clocks.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clocks.APB1CLKDivider = RCC_HCLK_DIV1;
    clocks.APB2CLKDivider = RCC_HCLK_DIV1;
    if(HAL_RCC_ClockConfig(&clocks, FLASH_LATENCY_0) != HAL_OK) {
        Error_Handler();
    }

    peripheral_clock.PeriphClockSelection = RCC_PERIPHCLK_ADC;
    peripheral_clock.AdcClockSelection = RCC_ADCPCLK2_DIV2;
    if(HAL_RCCEx_PeriphCLKConfig(&peripheral_clock) != HAL_OK) {
        Error_Handler();
    }
}

void Error_Handler(void)
{
    __disable_irq();
    if(__HAL_RCC_GPIOB_IS_CLK_ENABLED()) {
        buzzer_set(false);
    }
    while(1) {
        /* 保持关闭蜂鸣器；调试器可在此读取调用栈定位初始化错误。 */
    }
}

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
    (void)file;
    (void)line;
}
#endif
