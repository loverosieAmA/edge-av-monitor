#ifndef ALARM_EVENT_SERVICE_H
#define ALARM_EVENT_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

#define ALARM_EVENT_DIRECTORY "/root/edge-av-monitor/events"
#define ALARM_EVENT_LOG_PATH "/root/edge-av-monitor/events/events.log"

typedef struct {
    int16_t temperature_x10;
    int16_t threshold_x10;
    uint16_t light_adc;
    uint8_t mode_auto;
    uint8_t buzzer_active;
    uint16_t fault_flags;
} alarm_event_t;

bool alarm_event_service_init(const char *directory,
                              const char *camera_device,
                              int camera_width,
                              int camera_height);
void alarm_event_service_shutdown(void);

/* 只复制事件入队；摄像头和文件 I/O 始终由后台线程执行。 */
bool alarm_event_service_record(const alarm_event_t *event);

#endif
