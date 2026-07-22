#ifndef AV_STATE_STORE_H
#define AV_STATE_STORE_H

#include "av_messages.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct av_state_store av_state_store_t;

/*
 * 快照不暴露仓库内部指针。UI 或 Web 每次拿到的是完整副本，读锁释放后
 * 仍可安全使用；generation 用于判断这次刷新是否收到过新遥测。
 */
typedef struct {
    bool stm32_online;
    uint64_t telemetry_generation;
    uint64_t last_telemetry_ms;
    av_telemetry_t telemetry;
} av_state_snapshot_t;

av_state_store_t *av_state_store_create(void);
/* 销毁前必须先停止所有会访问仓库的服务线程。 */
void av_state_store_destroy(av_state_store_t *store);

bool av_state_store_publish_telemetry(av_state_store_t *store,
                                      const av_telemetry_t *telemetry,
                                      uint64_t received_at_ms);
void av_state_store_set_stm32_offline(av_state_store_t *store);
bool av_state_store_get_snapshot(av_state_store_t *store,
                                 av_state_snapshot_t *snapshot);

#endif
