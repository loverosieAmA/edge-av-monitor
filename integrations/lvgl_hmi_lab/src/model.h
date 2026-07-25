#ifndef MODEL_H
#define MODEL_H

#include "recording_service.h"

#include <stdbool.h>

typedef struct {
    float temp;
    float humidity;
    float voltage;
    float current;
    float cpu_usage;
    float mem_usage;
    float uptime_sec;

    float mpu_ax;
    float mpu_ay;
    float mpu_az;
    float mpu_gx;
    float mpu_gy;
    float mpu_gz;
    float mpu_pitch;
    float mpu_roll;
    bool mpu_online;

    float stm32_temp;
    int stm32_light;
    int stm32_key;
    int stm32_adc0;
    int stm32_adc1;
    int stm32_alarm;
    int stm32_mode;
    int stm32_threshold_x10;
    int stm32_buzzer;
    unsigned int stm32_fault_flags;
    unsigned int stm32_uptime_ms;
    bool stm32_online;

    bool alarm;
    bool sensor_online;

} sensor_data_t;

void model_init(void);
void model_shutdown(void);
void model_get_sensor_data(sensor_data_t *data);

bool model_stm32_set_buzzer(int on);
bool model_stm32_set_auto_mode(int auto_mode);
bool model_stm32_set_temp_threshold_x10(int threshold_x10);
bool model_stm32_is_online(void);

recording_result_t model_recording_start_manual(void);
recording_result_t model_recording_stop_manual(void);
void model_get_recording_status(recording_status_t *status);

#endif
