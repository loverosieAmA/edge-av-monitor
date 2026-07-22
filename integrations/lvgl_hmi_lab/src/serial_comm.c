#include "serial_comm.h"

#include "av_posix_serial.h"
#include "av_serial_service.h"
#include "av_state_store.h"

#include <stdint.h>
#include <stdlib.h>

static av_state_store_t *state_store;
static av_posix_serial_t *posix_serial;
static av_serial_service_t *serial_service;
static uint64_t delivered_generation;
static bool cleanup_registered;

static void snapshot_to_serial_data(const av_state_snapshot_t *snapshot,
                                    serial_data_t *data)
{
    const av_telemetry_t *telemetry = &snapshot->telemetry;
    data->ext_temp = (float)telemetry->temperature_x10 / 10.0f;
    data->light = (int)telemetry->light_adc;
    /* V1 二进制遥测不再携带旧工程中始终为 0 的 KEY 字段。 */
    data->key = 0;
    data->adc0 = (int)telemetry->light_adc;
    data->adc1 = (int)telemetry->temperature_adc;
    data->alarm = telemetry->alarm_active ? 1 : 0;
    data->mode = telemetry->mode == AV_MODE_AUTO ? 1 : 0;
    data->threshold_x10 = (int)telemetry->threshold_x10;
    data->buzzer = telemetry->buzzer_active ? 1 : 0;
    data->fault_flags = telemetry->fault_flags;
    data->uptime_ms = telemetry->uptime_ms;
    data->online = snapshot->stm32_online;
}

void serial_comm_shutdown(void)
{
    /*
     * 销毁顺序由引用关系决定：服务线程持有 transport 和 state_store，必须先
     * stop/join 服务，再释放适配器和状态仓库，否则退出时可能发生悬空访问。
     */
    av_serial_service_destroy(serial_service);
    serial_service = NULL;

    av_posix_serial_destroy(posix_serial);
    posix_serial = NULL;

    av_state_store_destroy(state_store);
    state_store = NULL;
    delivered_generation = 0u;
}

bool serial_comm_init(const char *device, int baudrate)
{
    if(device == NULL || baudrate <= 0) {
        return false;
    }
    if(serial_service != NULL) {
        return true;
    }

    state_store = av_state_store_create();
    posix_serial = av_posix_serial_create(device, (uint32_t)baudrate);
    if(state_store == NULL || posix_serial == NULL) {
        serial_comm_shutdown();
        return false;
    }

    av_serial_transport_t transport =
        av_posix_serial_make_transport(posix_serial);
    serial_service = av_serial_service_create(state_store, &transport);
    if(serial_service == NULL || !av_serial_service_start(serial_service)) {
        serial_comm_shutdown();
        return false;
    }

    /*
     * init 成功表示后台服务已经启动，不表示 STM32 此刻在线。设备未插入时，
     * 工作线程会保留所有权并周期重连，LVGL 主线程不需要阻塞等待串口。
     */
    if(!cleanup_registered) {
        atexit(serial_comm_shutdown);
        cleanup_registered = true;
    }
    return true;
}

bool serial_comm_poll(serial_data_t *data)
{
    if(state_store == NULL || data == NULL) {
        return false;
    }

    av_state_snapshot_t snapshot;
    if(!av_state_store_get_snapshot(state_store, &snapshot)
       || snapshot.telemetry_generation == 0u
       || snapshot.telemetry_generation == delivered_generation) {
        return false;
    }

    snapshot_to_serial_data(&snapshot, data);
    delivered_generation = snapshot.telemetry_generation;
    return true;
}

bool serial_comm_get_latest(serial_data_t *data)
{
    if(state_store == NULL || data == NULL) {
        return false;
    }

    av_state_snapshot_t snapshot;
    if(!av_state_store_get_snapshot(state_store, &snapshot)
       || snapshot.telemetry_generation == 0u) {
        return false;
    }

    /* 返回结构体副本，调用线程离开后不再引用状态仓库内部内存。 */
    snapshot_to_serial_data(&snapshot, data);
    return true;
}

bool serial_comm_is_online(void)
{
    if(state_store == NULL) {
        return false;
    }

    av_state_snapshot_t snapshot;
    return av_state_store_get_snapshot(state_store, &snapshot)
        && snapshot.stm32_online;
}

bool serial_comm_set_buzzer(int on)
{
    return serial_service != NULL
        && av_serial_service_set_buzzer(serial_service, on != 0);
}

bool serial_comm_set_mode_auto(int auto_mode)
{
    av_mode_t mode = auto_mode != 0 ? AV_MODE_AUTO : AV_MODE_MANUAL;
    return serial_service != NULL
        && av_serial_service_set_mode(serial_service, mode);
}

bool serial_comm_set_temp_threshold_x10(int threshold_x10)
{
    if(threshold_x10 < INT16_MIN || threshold_x10 > INT16_MAX) {
        return false;
    }
    return serial_service != NULL
        && av_serial_service_set_threshold(
            serial_service, (int16_t)threshold_x10);
}
