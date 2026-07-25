#include "model.h"
#include "alarm_event_service.h"
#include "recording_service.h"
#include "sensor_mpu6050.h"
#include "serial_comm.h"
#include "time_sync_service.h"
#include "v4l2_camera.h"
#include "web_monitor_service.h"
#include <stdlib.h>
#include <time.h>
#include <stdio.h>
#include <string.h>

static bool model_cleanup_registered;

static float read_cpu_usage(void)
{
    static unsigned long long last_total = 0;
    static unsigned long long last_idle = 0;

    FILE * fp = fopen("/proc/stat", "r");
    if(fp == NULL) {
        return 0.0f;
    }

    char cpu_name[16];
    unsigned long long user = 0;
    unsigned long long nice = 0;
    unsigned long long system = 0;
    unsigned long long idle = 0;
    unsigned long long iowait = 0;
    unsigned long long irq = 0;
    unsigned long long softirq = 0;
    unsigned long long steal = 0;

    int ret = fscanf(fp, "%15s %llu %llu %llu %llu %llu %llu %llu %llu",
                     cpu_name,
                     &user,
                     &nice,
                     &system,
                     &idle,
                     &iowait,
                     &irq,
                     &softirq,
                     &steal);

    fclose(fp);

    if(ret < 8) {
        return 0.0f;
    }

    unsigned long long idle_all = idle + iowait;
    unsigned long long total = user + nice + system + idle + iowait + irq + softirq + steal;

    if(last_total == 0) {
        last_total = total;
        last_idle = idle_all;
        return 0.0f;
    }

    unsigned long long total_diff = total - last_total;
    unsigned long long idle_diff = idle_all - last_idle;

    last_total = total;
    last_idle = idle_all;

    if(total_diff == 0) {
        return 0.0f;
    }

    return (float)(total_diff - idle_diff) * 100.0f / (float)total_diff;
}

static float read_mem_usage(void)
{
    FILE * fp = fopen("/proc/meminfo", "r");
    if(fp == NULL) {
        return 0.0f;
    }

    char key[64];
    unsigned long value = 0;
    char unit[16];

    unsigned long mem_total = 0;
    unsigned long mem_available = 0;

    while(fscanf(fp, "%63s %lu %15s", key, &value, unit) == 3) {
        if(strcmp(key, "MemTotal:") == 0) {
            mem_total = value;
        } else if(strcmp(key, "MemAvailable:") == 0) {
            mem_available = value;
            break;
        }
    }

    fclose(fp);

    if(mem_total == 0) {
        return 0.0f;
    }

    return (float)(mem_total - mem_available) * 100.0f / (float)mem_total;
}

static float read_uptime_sec(void)
{
    FILE * fp = fopen("/proc/uptime", "r");
    if(fp == NULL) {
        return 0.0f;
    }

    float uptime = 0.0f;
    fscanf(fp, "%f", &uptime);

    fclose(fp);

    return uptime;
}

void model_init(void)
{
    srand(time(NULL));

    if(mpu6050_init("/dev/i2c-1")) {
        printf("MPU6050 init ok\n");
    } else {
        printf("MPU6050 init failed\n");
    }

    if(serial_comm_init("/dev/ttyUSB0", 115200)) {
        printf("STM32 serial init ok\n");
    } else {
        printf("STM32 serial init failed\n");
    }

    if(recording_service_init(ALARM_EVENT_DIRECTORY,
                              ALARM_EVENT_LOG_PATH,
                              "/dev/video2",
                              "plughw:CARD=Camera,DEV=0",
                              640,
                              360,
                              5u,
                              600u,
                              10u,
                              20u)) {
        printf("recording service init ok\n");
    } else {
        printf("recording service init failed\n");
    }

    if(time_sync_service_init()) {
        printf("time sync service init ok\n");
    } else {
        printf("time sync service init failed\n");
    }

    if(alarm_event_service_init(
           ALARM_EVENT_DIRECTORY, "/dev/video2", 640, 360)) {
        printf("alarm event service init ok\n");
    } else {
        printf("alarm event service init failed\n");
    }

    if(web_monitor_service_init(8080u,
                                "/dev/video2",
                                640,
                                360,
                                ALARM_EVENT_DIRECTORY,
                                ALARM_EVENT_LOG_PATH)) {
        printf("web monitor listening on port 8080\n");
    } else {
        printf("web monitor init failed\n");
    }

    if(!model_cleanup_registered) {
        /* 最后注册的统一清理入口会先于各服务自己的 atexit 回调执行。 */
        atexit(model_shutdown);
        model_cleanup_registered = true;
    }

    fflush(stdout);
}

void model_shutdown(void)
{
    /*
     * 录像线程先收尾并唤醒等待结果的报警线程，再销毁事件队列；否则
     * 报警线程可能仍在 wait_for_session() 中等待已经不存在的生产者。
     */
    web_monitor_service_shutdown();
    time_sync_service_shutdown();
    recording_service_shutdown();
    alarm_event_service_shutdown();
    serial_comm_shutdown();
    v4l2_camera_close();
}

void model_get_sensor_data(sensor_data_t * data)
{
    if(data == NULL) {
        return;
    }

    static float temp = 25.0f;
    static float humidity = 55.0f;
    static float voltage = 48.0f;
    static float current = 3.0f;
    static float last_stm32_temp = 0.0f;
    static int last_stm32_light = 0;
    static int last_stm32_key = 0;
    static int last_stm32_adc0 = 0;
    static int last_stm32_adc1 = 0;
    static int last_stm32_alarm = 0;
    static int last_stm32_mode = 1;
    static int last_stm32_threshold_x10 = 330;
    static int last_stm32_buzzer = 0;
    static unsigned int last_stm32_fault_flags = 0u;
    static unsigned int last_stm32_uptime_ms = 0u;
    static bool last_alarm_active = false;

    serial_data_t serial_data;

    if(serial_comm_poll(&serial_data)) {
        bool alarm_active = serial_data.alarm != 0;
        if(alarm_active && !last_alarm_active) {
            alarm_event_t event = {
                .temperature_x10 =
                    (int16_t)(serial_data.ext_temp * 10.0f),
                .threshold_x10 = (int16_t)serial_data.threshold_x10,
                .light_adc = (uint16_t)serial_data.light,
                .mode_auto = serial_data.mode != 0 ? 1u : 0u,
                .buzzer_active = serial_data.buzzer != 0 ? 1u : 0u,
                .fault_flags = serial_data.fault_flags
            };
            if(!alarm_event_service_record(&event)) {
                printf("alarm event queue full or service unavailable\n");
                fflush(stdout);
            }
        }
        last_alarm_active = alarm_active;

        last_stm32_temp = serial_data.ext_temp;
        last_stm32_light = serial_data.light;
        last_stm32_key = serial_data.key;
        last_stm32_adc0 = serial_data.adc0;
        last_stm32_adc1 = serial_data.adc1;
        last_stm32_alarm = serial_data.alarm;
        last_stm32_mode = serial_data.mode;
        last_stm32_threshold_x10 = serial_data.threshold_x10;
        last_stm32_buzzer = serial_data.buzzer;
        last_stm32_fault_flags = serial_data.fault_flags;
        last_stm32_uptime_ms = serial_data.uptime_ms;
    }

    data->stm32_online = serial_comm_is_online();
    data->stm32_temp = last_stm32_temp;
    data->stm32_light = last_stm32_light;
    data->stm32_key = last_stm32_key;
    data->stm32_adc0 = last_stm32_adc0;
    data->stm32_adc1 = last_stm32_adc1;
    data->stm32_alarm = last_stm32_alarm;
    data->stm32_mode = last_stm32_mode;
    data->stm32_threshold_x10 = last_stm32_threshold_x10;
    data->stm32_buzzer = last_stm32_buzzer;
    data->stm32_fault_flags = last_stm32_fault_flags;
    data->stm32_uptime_ms = last_stm32_uptime_ms;

    temp += ((rand() % 100) - 50) / 100.0f;
    humidity += ((rand() % 100) - 50) / 100.0f;
    voltage += ((rand() % 100) - 50) / 200.0f;
    current += ((rand() % 100) - 50) / 300.0f;

    if(temp < 20) temp = 20;
    if(temp > 80) temp = 80;

    if(humidity < 20) humidity = 20;
    if(humidity > 95) humidity = 95;

    if(voltage < 0) voltage = 0;
    if(voltage > 100) voltage = 100;

    if(current < 0) current = 0;
    if(current > 20) current = 20;

    data->temp = temp;
    data->humidity = humidity;
    data->voltage = voltage;
    data->current = current;

    data->cpu_usage = read_cpu_usage();
    data->mem_usage = read_mem_usage();
    data->uptime_sec = read_uptime_sec();

    mpu6050_data_t mpu;

    if(mpu6050_read(&mpu)) {
        data->mpu_ax = mpu.ax;
        data->mpu_ay = mpu.ay;
        data->mpu_az = mpu.az;
        data->mpu_gx = mpu.gx;
        data->mpu_gy = mpu.gy;
        data->mpu_gz = mpu.gz;
        data->mpu_pitch = mpu.pitch;
        data->mpu_roll = mpu.roll;
        data->mpu_online = true;
    } else {
        data->mpu_ax = 0;
        data->mpu_ay = 0;
        data->mpu_az = 0;
        data->mpu_gx = 0;
        data->mpu_gy = 0;
        data->mpu_gz = 0;
        data->mpu_pitch = 0;
        data->mpu_roll = 0;
        data->mpu_online = false;
    }

    data->alarm = temp > 60.0f;
    data->sensor_online = false;
}

bool model_stm32_set_buzzer(int on)
{
    return serial_comm_set_buzzer(on);
}

bool model_stm32_set_auto_mode(int auto_mode)
{
    return serial_comm_set_mode_auto(auto_mode);
}

bool model_stm32_set_temp_threshold_x10(int threshold_x10)
{
    return serial_comm_set_temp_threshold_x10(threshold_x10);
}

bool model_stm32_is_online(void)
{
    return serial_comm_is_online();
}

recording_result_t model_recording_start_manual(void)
{
    return recording_service_start_manual();
}

recording_result_t model_recording_stop_manual(void)
{
    return recording_service_stop_manual();
}

void model_get_recording_status(recording_status_t *status)
{
    recording_service_get_status(status);
}
