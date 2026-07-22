#ifndef SERIAL_COMM_H
#define SERIAL_COMM_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    float ext_temp;
    int light;
    int key;
    int adc0;
    int adc1;
    int alarm;
    int mode;
    int threshold_x10;
    int buzzer;
    uint16_t fault_flags;
    uint32_t uptime_ms;
    bool online;
} serial_data_t;

bool serial_comm_init(const char *device, int baudrate);
void serial_comm_shutdown(void);
bool serial_comm_poll(serial_data_t *data);
bool serial_comm_get_latest(serial_data_t *data);
bool serial_comm_is_online(void);

bool serial_comm_set_buzzer(int on);
bool serial_comm_set_mode_auto(int auto_mode);
bool serial_comm_set_temp_threshold_x10(int threshold_x10);

#endif
