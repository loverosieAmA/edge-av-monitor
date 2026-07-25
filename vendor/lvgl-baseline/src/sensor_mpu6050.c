#include "sensor_mpu6050.h"

#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <sys/ioctl.h>
#include <linux/i2c-dev.h>

#define MPU6050_ADDR 0x68

#define REG_SMPLRT_DIV    0x19
#define REG_CONFIG        0x1A
#define REG_GYRO_CONFIG   0x1B
#define REG_ACCEL_CONFIG  0x1C
#define REG_ACCEL_XOUT_H  0x3B
#define REG_PWR_MGMT_1    0x6B
#define REG_WHO_AM_I      0x75

static int mpu_fd = -1;
static bool mpu_online = false;
static char mpu_i2c_dev[64] = {0};
static int reconnect_count = 0;

static void mpu6050_close(void)
{
    if(mpu_fd >= 0) {
        close(mpu_fd);
        mpu_fd = -1;
    }

    mpu_online = false;
}

static bool write_reg(uint8_t reg, uint8_t val)
{
    if(mpu_fd < 0) {
        return false;
    }

    uint8_t buf[2] = {reg, val};

    if(write(mpu_fd, buf, 2) != 2) {
        return false;
    }

    return true;
}

static bool read_regs(uint8_t reg, uint8_t * buf, int len)
{
    if(mpu_fd < 0) {
        return false;
    }

    if(write(mpu_fd, &reg, 1) != 1) {
        return false;
    }

    if(read(mpu_fd, buf, len) != len) {
        return false;
    }

    return true;
}

static int16_t to_int16(uint8_t high, uint8_t low)
{
    return (int16_t)((high << 8) | low);
}

static bool mpu6050_hw_init(void)
{
    if(mpu_i2c_dev[0] == '\0') {
        return false;
    }

    mpu6050_close();

    mpu_fd = open(mpu_i2c_dev, O_RDWR);
    if(mpu_fd < 0) {
        perror("open i2c failed");
        mpu_online = false;
        return false;
    }

    if(ioctl(mpu_fd, I2C_SLAVE, MPU6050_ADDR) < 0) {
        perror("ioctl I2C_SLAVE failed");
        mpu6050_close();
        return false;
    }

    usleep(20000);

    uint8_t who = 0;
    if(!read_regs(REG_WHO_AM_I, &who, 1)) {
        printf("MPU6050 read WHO_AM_I failed\n");
        fflush(stdout);
        mpu6050_close();
        return false;
    }

    printf("MPU6050 WHO_AM_I = 0x%02X\n", who);
    fflush(stdout);

    if(who != 0x68 && who != 0x70 && who != 0x71) {
        printf("MPU6050 unsupported id: 0x%02X\n", who);
        fflush(stdout);
        mpu6050_close();
        return false;
    }

    /*
     * 复位
     */
    if(!write_reg(REG_PWR_MGMT_1, 0x80)) {
        printf("MPU6050 reset failed\n");
        fflush(stdout);
        mpu6050_close();
        return false;
    }

    usleep(120000);

    /*
     * 唤醒，选择 PLL 时钟
     */
    if(!write_reg(REG_PWR_MGMT_1, 0x01)) {
        printf("MPU6050 wakeup failed\n");
        fflush(stdout);
        mpu6050_close();
        return false;
    }

    usleep(50000);

    /*
     * 基本配置
     */
    if(!write_reg(REG_SMPLRT_DIV, 0x07) ||
       !write_reg(REG_CONFIG, 0x06) ||
       !write_reg(REG_GYRO_CONFIG, 0x00) ||
       !write_reg(REG_ACCEL_CONFIG, 0x00)) {
        printf("MPU6050 config failed\n");
        fflush(stdout);
        mpu6050_close();
        return false;
    }

    mpu_online = true;
    reconnect_count = 0;

    printf("MPU6050 init ok, compatible id: 0x%02X\n", who);
    fflush(stdout);

    return true;
}

bool mpu6050_init(const char * i2c_dev)
{
    if(i2c_dev == NULL) {
        return false;
    }

    strncpy(mpu_i2c_dev, i2c_dev, sizeof(mpu_i2c_dev) - 1);
    mpu_i2c_dev[sizeof(mpu_i2c_dev) - 1] = '\0';

    return mpu6050_hw_init();
}

bool mpu6050_read(mpu6050_data_t * data)
{
    if(data == NULL) {
        return false;
    }

    /*
     * 如果当前已经离线，不要每 500ms 疯狂重连。
     * 每 10 次读取尝试一次重连。
     * 如果 home_timer 是 500ms，相当于大约 5 秒重连一次。
     */
    if(mpu_fd < 0 || !mpu_online) {
        reconnect_count++;

        if(reconnect_count >= 10) {
            reconnect_count = 0;
            printf("MPU6050 try reconnect...\n");
            fflush(stdout);

            if(!mpu6050_hw_init()) {
                return false;
            }
        } else {
            return false;
        }
    }

    uint8_t buf[14];

    if(!read_regs(REG_ACCEL_XOUT_H, buf, 14)) {
        printf("MPU6050 read failed, mark offline\n");
        fflush(stdout);

        mpu6050_close();
        return false;
    }

    int16_t raw_ax = to_int16(buf[0], buf[1]);
    int16_t raw_ay = to_int16(buf[2], buf[3]);
    int16_t raw_az = to_int16(buf[4], buf[5]);
    int16_t raw_temp = to_int16(buf[6], buf[7]);
    int16_t raw_gx = to_int16(buf[8], buf[9]);
    int16_t raw_gy = to_int16(buf[10], buf[11]);
    int16_t raw_gz = to_int16(buf[12], buf[13]);

    data->ax = raw_ax / 16384.0f;
    data->ay = raw_ay / 16384.0f;
    data->az = raw_az / 16384.0f;

    data->temp = raw_temp / 340.0f + 36.53f;

    data->gx = raw_gx / 131.0f;
    data->gy = raw_gy / 131.0f;
    data->gz = raw_gz / 131.0f;

    data->pitch = atan2f(data->ay, data->az) * 57.29578f;
    data->roll  = atan2f(-data->ax, data->az) * 57.29578f;

    data->online = true;
    mpu_online = true;

    return true;
}

bool mpu6050_is_online(void)
{
    return mpu_online;
}
