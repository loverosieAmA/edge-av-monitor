#include "web_recording_api.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_list_target(void)
{
    recording_filter_t filter = RECORDING_FILTER_ALARM;
    unsigned int page = 99u;
    assert(web_recording_parse_list_target(
        "/api/recordings", &filter, &page));
    assert(filter == RECORDING_FILTER_ALL && page == 1u);

    assert(web_recording_parse_list_target(
        "/api/recordings?page=2&type=alarm", &filter, &page));
    assert(filter == RECORDING_FILTER_ALARM && page == 2u);
    assert(web_recording_parse_list_target(
        "/api/recordings?type=manual&page=17", &filter, &page));
    assert(filter == RECORDING_FILTER_MANUAL && page == 17u);

    assert(!web_recording_parse_list_target(
        "/api/recordings?page=0", &filter, &page));
    assert(!web_recording_parse_list_target(
        "/api/recordings?page=42949672960", &filter, &page));
    assert(!web_recording_parse_list_target(
        "/api/recordings?page=1&page=2", &filter, &page));
    assert(!web_recording_parse_list_target(
        "/api/recordings?type=all&type=alarm", &filter, &page));
    assert(!web_recording_parse_list_target(
        "/api/recordings?limit=200", &filter, &page));
    assert(!web_recording_parse_list_target(
        "/api/recordings?page=1#fragment", &filter, &page));
}

static void test_download_target(void)
{
    char name[RECORDING_CATALOG_NAME_CAPACITY];
    const char *valid =
        "/recordings/manual-2026-07-25_20-00-00-0001.mkv";
    assert(web_recording_parse_download_target(valid, name));
    assert(strcmp(name,
                  "manual-2026-07-25_20-00-00-0001.mkv") == 0);

    assert(!web_recording_parse_download_target(
        "/recordings/../events.log", name));
    assert(!web_recording_parse_download_target(
        "/recordings/%2e%2e%2fevents.log", name));
    assert(!web_recording_parse_download_target(
        "/recordings/manual-2026-07-25_20-00-00-0001.mkv.part", name));
    assert(!web_recording_parse_download_target(
        "/recordings/sub/manual-2026-07-25_20-00-00-0001.mkv", name));
    assert(!web_recording_parse_download_target(
        "/recordings/manual-2026-07-25_20-00-00-0001.mkv?open=1", name));
    assert(!web_recording_parse_download_target(
        "/recordings/alarm.txt", name));
}

static void set_text(char *destination,
                     size_t capacity,
                     const char *value)
{
    assert(strlen(value) < capacity);
    memcpy(destination, value, strlen(value) + 1u);
}

static void test_json(void)
{
    recording_catalog_page_t page;
    memset(&page, 0, sizeof(page));
    page.page = 1u;
    page.page_size = RECORDING_CATALOG_PAGE_SIZE;
    page.total = 2u;
    page.count = 2u;

    recording_catalog_item_t *complete = &page.items[0];
    set_text(complete->name,
             sizeof(complete->name),
             "manual-2026-07-25_20-00-00-0001.mkv");
    set_text(complete->started_at,
             sizeof(complete->started_at),
             "2026-07-25T20:00:00+08:00");
    complete->type = RECORDING_ITEM_MANUAL_ALARM;
    complete->state = RECORDING_ITEM_COMPLETE;
    complete->audio = RECORDING_ITEM_AUDIO_FALLBACK_NO_AUDIO;
    complete->duration_known = true;
    complete->duration_seconds = 22u;
    complete->size_bytes = 123456u;

    recording_catalog_item_t *active = &page.items[1];
    set_text(active->name,
             sizeof(active->name),
             "alarm-2026-07-25_21-00-00-0002.mkv");
    set_text(active->started_at,
             sizeof(active->started_at),
             "bad\"time\\value");
    active->type = RECORDING_ITEM_ALARM;
    active->state = RECORDING_ITEM_RECORDING;
    active->audio = RECORDING_ITEM_AUDIO_UNKNOWN;
    active->duration_known = false;
    active->size_bytes = 99u;

    char json[WEB_RECORDING_JSON_CAPACITY];
    size_t length = 0u;
    assert(web_recording_format_page_json(&page, json, &length));
    assert(length == strlen(json));
    assert(strstr(json, "\"page_size\":20") != NULL);
    assert(strstr(json, "\"type\":\"MANUAL_ALARM\"") != NULL);
    assert(strstr(json, "\"audio\":\"FALLBACK_NO_AUDIO\"") != NULL);
    assert(strstr(json, "\"duration_seconds\":22") != NULL);
    assert(strstr(json,
                  "\"download_url\":\"/recordings/manual-") != NULL);
    assert(strstr(json, "bad\\\"time\\\\value") != NULL);
    assert(strstr(json, "\"duration_seconds\":null") != NULL);
    assert(strstr(json, "\"state\":\"RECORDING\"") != NULL);
    assert(strstr(json, "\"download_url\":null") != NULL);
}

int main(void)
{
    test_list_target();
    test_download_target();
    test_json();
    puts("web recording API tests passed");
    return 0;
}
