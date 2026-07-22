#include "av_state_store.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

struct av_state_store {
    pthread_mutex_t lock;
    av_state_snapshot_t snapshot;
};

av_state_store_t *av_state_store_create(void)
{
    av_state_store_t *store = calloc(1u, sizeof(*store));
    if(store == NULL) {
        return NULL;
    }

    if(pthread_mutex_init(&store->lock, NULL) != 0) {
        free(store);
        return NULL;
    }
    return store;
}

void av_state_store_destroy(av_state_store_t *store)
{
    if(store == NULL) {
        return;
    }

    /* 调用方必须先停止串口线程，确保销毁后没有线程继续访问这把锁。 */
    pthread_mutex_destroy(&store->lock);
    free(store);
}

bool av_state_store_publish_telemetry(av_state_store_t *store,
                                      const av_telemetry_t *telemetry,
                                      uint64_t received_at_ms)
{
    if(store == NULL || telemetry == NULL) {
        return false;
    }

    pthread_mutex_lock(&store->lock);
    /* 保存结构体副本，串口线程离开本函数后仍拥有自己的接收缓冲区。 */
    store->snapshot.telemetry = *telemetry;
    store->snapshot.last_telemetry_ms = received_at_ms;
    store->snapshot.telemetry_generation++;
    store->snapshot.stm32_online = true;
    pthread_mutex_unlock(&store->lock);
    return true;
}

void av_state_store_set_stm32_offline(av_state_store_t *store)
{
    if(store == NULL) {
        return;
    }

    pthread_mutex_lock(&store->lock);
    /* 离线只改变连接状态，保留最后一次有效遥测供 UI 标注“旧数据”。 */
    store->snapshot.stm32_online = false;
    pthread_mutex_unlock(&store->lock);
}

bool av_state_store_get_snapshot(av_state_store_t *store,
                                 av_state_snapshot_t *snapshot)
{
    if(store == NULL || snapshot == NULL) {
        return false;
    }

    pthread_mutex_lock(&store->lock);
    *snapshot = store->snapshot;
    pthread_mutex_unlock(&store->lock);
    return true;
}
