#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "av_protocol.h"
#include "av_serial_service.h"
#include "test_harness.h"

#include <pthread.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

typedef struct {
    pthread_mutex_t lock;
    uint8_t rx[AV_PROTOCOL_MAX_FRAME_SIZE];
    size_t rx_length;
    size_t rx_offset;
    uint8_t tx[AV_PROTOCOL_MAX_FRAME_SIZE];
    size_t tx_length;
    unsigned int open_count;
    unsigned int close_count;
    uint64_t now_ms;
} fake_transport_t;

typedef struct {
    size_t count;
    av_frame_t frame;
} frame_collector_t;

static void test_sleep_ms(uint32_t milliseconds)
{
#ifdef _WIN32
    Sleep((DWORD)milliseconds);
#else
    struct timespec delay;
    delay.tv_sec = (time_t)(milliseconds / 1000u);
    delay.tv_nsec = (long)(milliseconds % 1000u) * 1000000L;
    nanosleep(&delay, NULL);
#endif
}

static void fake_init(fake_transport_t *fake)
{
    memset(fake, 0, sizeof(*fake));
    pthread_mutex_init(&fake->lock, NULL);
}

static void fake_destroy(fake_transport_t *fake)
{
    pthread_mutex_destroy(&fake->lock);
}

static bool fake_open(void *context)
{
    fake_transport_t *fake = context;
    pthread_mutex_lock(&fake->lock);
    fake->open_count++;
    pthread_mutex_unlock(&fake->lock);
    return true;
}

static void fake_close(void *context)
{
    fake_transport_t *fake = context;
    pthread_mutex_lock(&fake->lock);
    fake->close_count++;
    pthread_mutex_unlock(&fake->lock);
}

static int fake_read(void *context,
                     uint8_t *buffer,
                     size_t capacity,
                     uint32_t timeout_ms)
{
    fake_transport_t *fake = context;
    pthread_mutex_lock(&fake->lock);

    size_t remaining = fake->rx_length - fake->rx_offset;
    size_t count = remaining < 3u ? remaining : 3u;
    if(count > capacity) {
        count = capacity;
    }

    if(count != 0u) {
        memcpy(buffer, &fake->rx[fake->rx_offset], count);
        fake->rx_offset += count;
        fake->now_ms++;
        pthread_mutex_unlock(&fake->lock);
        return (int)count;
    }

    pthread_mutex_unlock(&fake->lock);
    test_sleep_ms(1u);
    pthread_mutex_lock(&fake->lock);
    fake->now_ms += timeout_ms;
    pthread_mutex_unlock(&fake->lock);
    return 0;
}

static int fake_write(void *context, const uint8_t *data, size_t length)
{
    fake_transport_t *fake = context;
    pthread_mutex_lock(&fake->lock);
    if(length > sizeof(fake->tx)) {
        pthread_mutex_unlock(&fake->lock);
        return -1;
    }
    memcpy(fake->tx, data, length);
    fake->tx_length = length;
    pthread_mutex_unlock(&fake->lock);
    return (int)length;
}

static uint64_t fake_now_ms(void *context)
{
    fake_transport_t *fake = context;
    pthread_mutex_lock(&fake->lock);
    uint64_t now_ms = fake->now_ms;
    pthread_mutex_unlock(&fake->lock);
    return now_ms;
}

static void fake_sleep(void *context, uint32_t milliseconds)
{
    fake_transport_t *fake = context;
    pthread_mutex_lock(&fake->lock);
    fake->now_ms += milliseconds;
    pthread_mutex_unlock(&fake->lock);
    test_sleep_ms(1u);
}

static av_serial_transport_t fake_as_transport(fake_transport_t *fake)
{
    av_serial_transport_t transport = {
        .context = fake,
        .open = fake_open,
        .close = fake_close,
        .read = fake_read,
        .write = fake_write,
        .now_ms = fake_now_ms,
        .sleep_ms = fake_sleep
    };
    return transport;
}

static void collect_frame(const av_frame_t *frame, void *context)
{
    frame_collector_t *collector = context;
    collector->frame = *frame;
    collector->count++;
}

static bool wait_for_generation(av_state_store_t *store, uint64_t generation)
{
    for(unsigned int attempt = 0u; attempt < 500u; ++attempt) {
        av_state_snapshot_t snapshot;
        if(av_state_store_get_snapshot(store, &snapshot)
           && snapshot.telemetry_generation >= generation) {
            return true;
        }
        test_sleep_ms(1u);
    }
    return false;
}

static bool wait_for_tx(fake_transport_t *fake)
{
    for(unsigned int attempt = 0u; attempt < 500u; ++attempt) {
        pthread_mutex_lock(&fake->lock);
        bool ready = fake->tx_length != 0u;
        pthread_mutex_unlock(&fake->lock);
        if(ready) {
            return true;
        }
        test_sleep_ms(1u);
    }
    return false;
}

static int test_state_store_copies_telemetry(void)
{
    av_state_store_t *store = av_state_store_create();
    TEST_ASSERT_TRUE(store != NULL);

    av_telemetry_t telemetry = {
        .temperature_x10 = 324,
        .light_adc = 3986u,
        .mode = AV_MODE_AUTO
    };
    TEST_ASSERT_TRUE(av_state_store_publish_telemetry(store, &telemetry, 1234u));

    telemetry.temperature_x10 = 999;
    av_state_snapshot_t snapshot;
    TEST_ASSERT_TRUE(av_state_store_get_snapshot(store, &snapshot));
    TEST_ASSERT_TRUE(snapshot.stm32_online);
    TEST_ASSERT_TRUE(snapshot.telemetry.temperature_x10 == 324);
    TEST_ASSERT_TRUE(snapshot.telemetry_generation == 1u);
    TEST_ASSERT_TRUE(snapshot.last_telemetry_ms == 1234u);

    av_state_store_set_stm32_offline(store);
    TEST_ASSERT_TRUE(av_state_store_get_snapshot(store, &snapshot));
    TEST_ASSERT_TRUE(!snapshot.stm32_online);
    av_state_store_destroy(store);
    return EXIT_SUCCESS;
}

static int test_service_receives_fragmented_telemetry(void)
{
    fake_transport_t fake;
    fake_init(&fake);

    av_telemetry_t telemetry = {
        .uptime_ms = 5000u,
        .temperature_x10 = 325,
        .light_adc = 3990u,
        .temperature_adc = 1718u,
        .threshold_x10 = 330,
        .mode = AV_MODE_AUTO
    };
    uint8_t payload[AV_TELEMETRY_PAYLOAD_SIZE];
    uint16_t payload_length = 0u;
    TEST_ASSERT_TRUE(av_telemetry_pack(
        &telemetry, payload, sizeof(payload), &payload_length));
    fake.rx_length = av_protocol_encode(
        AV_MSG_TELEMETRY,
        7u,
        payload,
        payload_length,
        fake.rx,
        sizeof(fake.rx));
    TEST_ASSERT_TRUE(fake.rx_length != 0u);

    av_state_store_t *store = av_state_store_create();
    av_serial_transport_t transport = fake_as_transport(&fake);
    av_serial_service_t *service = av_serial_service_create(store, &transport);
    TEST_ASSERT_TRUE(store != NULL);
    TEST_ASSERT_TRUE(service != NULL);
    TEST_ASSERT_TRUE(av_serial_service_start(service));
    TEST_ASSERT_TRUE(wait_for_generation(store, 1u));

    av_state_snapshot_t snapshot;
    TEST_ASSERT_TRUE(av_state_store_get_snapshot(store, &snapshot));
    TEST_ASSERT_TRUE(snapshot.stm32_online);
    TEST_ASSERT_TRUE(snapshot.telemetry.temperature_x10 == 325);
    TEST_ASSERT_TRUE(snapshot.telemetry.light_adc == 3990u);

    av_serial_service_stop(service);
    av_serial_service_destroy(service);
    av_state_store_destroy(store);
    TEST_ASSERT_TRUE(fake.open_count == 1u);
    TEST_ASSERT_TRUE(fake.close_count == 1u);
    fake_destroy(&fake);
    return EXIT_SUCCESS;
}

static int test_service_sends_queued_buzzer_command(void)
{
    fake_transport_t fake;
    fake_init(&fake);
    av_state_store_t *store = av_state_store_create();
    av_serial_transport_t transport = fake_as_transport(&fake);
    av_serial_service_t *service = av_serial_service_create(store, &transport);
    TEST_ASSERT_TRUE(store != NULL);
    TEST_ASSERT_TRUE(service != NULL);
    TEST_ASSERT_TRUE(av_serial_service_start(service));
    TEST_ASSERT_TRUE(av_serial_service_set_buzzer(service, true));
    TEST_ASSERT_TRUE(wait_for_tx(&fake));
    av_serial_service_stop(service);

    frame_collector_t collector = {0};
    av_protocol_parser_t parser;
    av_protocol_parser_init(&parser);
    av_protocol_parser_feed(
        &parser, fake.tx, fake.tx_length, collect_frame, &collector);
    TEST_ASSERT_TRUE(collector.count == 1u);
    TEST_ASSERT_TRUE(collector.frame.type == AV_MSG_SET_BUZZER);
    bool enabled = false;
    TEST_ASSERT_TRUE(av_buzzer_unpack(
        collector.frame.payload, collector.frame.payload_length, &enabled));
    TEST_ASSERT_TRUE(enabled);

    av_serial_service_destroy(service);
    av_state_store_destroy(store);
    fake_destroy(&fake);
    return EXIT_SUCCESS;
}

static int test_command_queue_rejects_overflow(void)
{
    fake_transport_t fake;
    fake_init(&fake);
    av_state_store_t *store = av_state_store_create();
    av_serial_transport_t transport = fake_as_transport(&fake);
    av_serial_service_t *service = av_serial_service_create(store, &transport);
    TEST_ASSERT_TRUE(store != NULL);
    TEST_ASSERT_TRUE(service != NULL);

    for(size_t i = 0u; i < AV_SERIAL_COMMAND_QUEUE_CAPACITY; ++i) {
        TEST_ASSERT_TRUE(av_serial_service_set_mode(service, AV_MODE_AUTO));
    }
    TEST_ASSERT_TRUE(!av_serial_service_set_mode(service, AV_MODE_AUTO));

    av_serial_service_destroy(service);
    av_state_store_destroy(store);
    fake_destroy(&fake);
    return EXIT_SUCCESS;
}

int main(void)
{
    if(test_state_store_copies_telemetry() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    if(test_service_receives_fragmented_telemetry() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    if(test_service_sends_queued_buzzer_command() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    if(test_command_queue_rejects_overflow() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
