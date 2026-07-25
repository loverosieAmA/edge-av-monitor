#ifndef SENSOR_MPU6050_H
#define SENSOR_MPU6050_H

#include <stdbool.h>

typedef struct {
    float ax;
    float ay;
    float az;
    float gx;
    float gy;
    float gz;
    float temp;
    float pitch;
    float roll;
    bool online;
} mpu6050_data_t;

bool mpu6050_init(const char * i2c_dev);
bool mpu6050_read(mpu6050_data_t * data);
bool mpu6050_is_online(void);

#endif
