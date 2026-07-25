#include "web_recording_api.h"

#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *data;
    size_t capacity;
    size_t length;
    bool valid;
} json_writer_t;

static bool span_equals(const char *text,
                        size_t length,
                        const char *expected)
{
    return strlen(expected) == length
        && memcmp(text, expected, length) == 0;
}

static bool parse_positive_uint(const char *text,
                                size_t length,
                                unsigned int *value)
{
    if(text == NULL || value == NULL || length == 0u || length >= 16u) {
        return false;
    }
    char number[16];
    for(size_t i = 0u; i < length; ++i) {
        if(text[i] < '0' || text[i] > '9') {
            return false;
        }
    }
    memcpy(number, text, length);
    number[length] = '\0';
    errno = 0;
    char *end = NULL;
    unsigned long parsed = strtoul(number, &end, 10);
    if(errno == ERANGE || end == number || *end != '\0'
       || parsed == 0ul || parsed > UINT_MAX) {
        return false;
    }
    *value = (unsigned int)parsed;
    return true;
}

bool web_recording_parse_list_target(const char *target,
                                     recording_filter_t *filter,
                                     unsigned int *page)
{
    static const char base[] = "/api/recordings";
    if(target == NULL || filter == NULL || page == NULL
       || strncmp(target, base, sizeof(base) - 1u) != 0) {
        return false;
    }
    const char *query = target + sizeof(base) - 1u;
    *filter = RECORDING_FILTER_ALL;
    *page = 1u;
    if(*query == '\0') {
        return true;
    }
    if(*query != '?' || query[1] == '\0' || strchr(query, '#') != NULL) {
        return false;
    }
    ++query;

    bool type_seen = false;
    bool page_seen = false;
    while(*query != '\0') {
        const char *end = strchr(query, '&');
        if(end == NULL) {
            end = query + strlen(query);
        }
        if(end == query) {
            return false;
        }
        const char *equals = memchr(query, '=', (size_t)(end - query));
        if(equals == NULL || equals == query || equals + 1 == end
           || memchr(equals + 1, '=', (size_t)(end - equals - 1)) != NULL) {
            return false;
        }

        size_t key_length = (size_t)(equals - query);
        const char *value = equals + 1;
        size_t value_length = (size_t)(end - value);
        if(span_equals(query, key_length, "type")) {
            if(type_seen) {
                return false;
            }
            type_seen = true;
            if(span_equals(value, value_length, "all")) {
                *filter = RECORDING_FILTER_ALL;
            } else if(span_equals(value, value_length, "manual")) {
                *filter = RECORDING_FILTER_MANUAL;
            } else if(span_equals(value, value_length, "alarm")) {
                *filter = RECORDING_FILTER_ALARM;
            } else {
                return false;
            }
        } else if(span_equals(query, key_length, "page")) {
            if(page_seen || !parse_positive_uint(value, value_length, page)) {
                return false;
            }
            page_seen = true;
        } else {
            return false;
        }
        query = *end == '&' ? end + 1 : end;
        if(*end == '&' && *query == '\0') {
            return false;
        }
    }
    return true;
}

static bool valid_download_name(const char *name)
{
    if(name == NULL || strstr(name, "..") != NULL
       || strchr(name, '/') != NULL || strchr(name, '\\') != NULL
       || strchr(name, '%') != NULL || strchr(name, '?') != NULL
       || strchr(name, '#') != NULL || strstr(name, ".part") != NULL) {
        return false;
    }
    bool manual = strncmp(name, "manual-", 7u) == 0;
    bool alarm = strncmp(name, "alarm-", 6u) == 0;
    size_t prefix_length = manual ? 7u : 6u;
    if((!manual && !alarm) || strlen(name) != prefix_length + 28u) {
        return false;
    }
    const char *stamp = name + prefix_length;
    const unsigned int separators[] = {4u, 7u, 10u, 13u, 16u, 19u, 24u};
    const char expected[] = {'-', '-', '_', '-', '-', '-', '.'};
    for(size_t i = 0u; i < sizeof(separators) / sizeof(separators[0]); ++i) {
        if(stamp[separators[i]] != expected[i]) {
            return false;
        }
    }
    for(size_t i = 0u; i < 24u; ++i) {
        if(i == 4u || i == 7u || i == 10u || i == 13u || i == 16u
           || i == 19u) {
            continue;
        }
        if(stamp[i] < '0' || stamp[i] > '9') {
            return false;
        }
    }
    return strcmp(&stamp[25], "mkv") == 0;
}

bool web_recording_parse_download_target(
    const char *target,
    char name[RECORDING_CATALOG_NAME_CAPACITY])
{
    static const char prefix[] = "/recordings/";
    if(target == NULL || name == NULL
       || strncmp(target, prefix, sizeof(prefix) - 1u) != 0) {
        return false;
    }
    const char *candidate = target + sizeof(prefix) - 1u;
    size_t length = strlen(candidate);
    if(length == 0u || length >= RECORDING_CATALOG_NAME_CAPACITY
       || !valid_download_name(candidate)) {
        return false;
    }
    memcpy(name, candidate, length + 1u);
    return true;
}

static void writer_append(json_writer_t *writer, const char *format, ...)
{
    if(!writer->valid || writer->length >= writer->capacity) {
        writer->valid = false;
        return;
    }
    va_list arguments;
    va_start(arguments, format);
    int written = vsnprintf(writer->data + writer->length,
                            writer->capacity - writer->length,
                            format,
                            arguments);
    va_end(arguments);
    if(written < 0 || (size_t)written >= writer->capacity - writer->length) {
        writer->valid = false;
        return;
    }
    writer->length += (size_t)written;
}

static void writer_json_string(json_writer_t *writer, const char *value)
{
    writer_append(writer, "\"");
    for(const unsigned char *cursor = (const unsigned char *)value;
        writer->valid && *cursor != '\0';
        ++cursor) {
        if(*cursor == '"' || *cursor == '\\') {
            writer_append(writer, "\\%c", *cursor);
        } else if(*cursor < 0x20u) {
            writer_append(writer, "\\u%04X", (unsigned int)*cursor);
        } else {
            writer_append(writer, "%c", *cursor);
        }
    }
    writer_append(writer, "\"");
}

static const char *type_name(recording_item_type_t type)
{
    switch(type) {
        case RECORDING_ITEM_MANUAL: return "MANUAL";
        case RECORDING_ITEM_ALARM: return "ALARM";
        case RECORDING_ITEM_MANUAL_ALARM: return "MANUAL_ALARM";
        default: return NULL;
    }
}

static const char *audio_name(recording_item_audio_t audio)
{
    switch(audio) {
        case RECORDING_ITEM_AUDIO_UNKNOWN: return "UNKNOWN";
        case RECORDING_ITEM_AUDIO_OK: return "OK";
        case RECORDING_ITEM_AUDIO_FALLBACK_NO_AUDIO:
            return "FALLBACK_NO_AUDIO";
        case RECORDING_ITEM_AUDIO_FAILED: return "FAILED";
        default: return NULL;
    }
}

static const char *state_name(recording_item_state_t state)
{
    switch(state) {
        case RECORDING_ITEM_RECORDING: return "RECORDING";
        case RECORDING_ITEM_COMPLETE: return "COMPLETE";
        default: return NULL;
    }
}

static bool format_item(json_writer_t *writer,
                        const recording_catalog_item_t *item)
{
    const char *type = type_name(item->type);
    const char *audio = audio_name(item->audio);
    const char *state = state_name(item->state);
    if(type == NULL || audio == NULL || state == NULL) {
        return false;
    }

    writer_append(writer, "{\"name\":");
    writer_json_string(writer, item->name);
    writer_append(writer, ",\"type\":\"%s\",\"started_at\":", type);
    writer_json_string(writer, item->started_at);
    writer_append(writer, ",\"duration_seconds\":");
    if(item->duration_known) {
        writer_append(writer, "%u", item->duration_seconds);
    } else {
        writer_append(writer, "null");
    }
    writer_append(writer,
                  ",\"size_bytes\":%llu,\"audio\":\"%s\","
                  "\"state\":\"%s\",\"download_url\":",
                  (unsigned long long)item->size_bytes,
                  audio,
                  state);
    if(item->state == RECORDING_ITEM_COMPLETE
       && valid_download_name(item->name)) {
        char url[RECORDING_CATALOG_NAME_CAPACITY + 16u];
        int length = snprintf(url, sizeof(url), "/recordings/%s", item->name);
        if(length <= 0 || (size_t)length >= sizeof(url)) {
            return false;
        }
        writer_json_string(writer, url);
    } else {
        writer_append(writer, "null");
    }
    writer_append(writer, "}");
    return writer->valid;
}

bool web_recording_format_page_json(
    const recording_catalog_page_t *page,
    char output[WEB_RECORDING_JSON_CAPACITY],
    size_t *length)
{
    if(page == NULL || output == NULL || length == NULL
       || page->count > RECORDING_CATALOG_PAGE_SIZE
       || page->page == 0u
       || page->page_size != RECORDING_CATALOG_PAGE_SIZE) {
        return false;
    }

    json_writer_t writer = {
        .data = output,
        .capacity = WEB_RECORDING_JSON_CAPACITY,
        .length = 0u,
        .valid = true
    };
    output[0] = '\0';
    writer_append(&writer,
                  "{\"page\":%u,\"page_size\":%u,\"total\":%u,"
                  "\"records\":[",
                  page->page,
                  page->page_size,
                  page->total);
    for(size_t i = 0u; i < page->count; ++i) {
        if(i != 0u) {
            writer_append(&writer, ",");
        }
        if(!format_item(&writer, &page->items[i])) {
            return false;
        }
    }
    writer_append(&writer, "]}");
    if(!writer.valid) {
        output[0] = '\0';
        *length = 0u;
        return false;
    }
    *length = writer.length;
    return true;
}
