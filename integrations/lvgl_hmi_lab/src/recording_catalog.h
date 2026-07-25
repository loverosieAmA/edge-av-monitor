#ifndef RECORDING_CATALOG_H
#define RECORDING_CATALOG_H

#include "recording_service.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RECORDING_CATALOG_PAGE_SIZE 20u
#define RECORDING_CATALOG_NAME_CAPACITY RECORDING_FILENAME_CAPACITY
#define RECORDING_CATALOG_TIME_CAPACITY 32u

typedef enum {
    RECORDING_FILTER_ALL = 0,
    RECORDING_FILTER_MANUAL,
    RECORDING_FILTER_ALARM
} recording_filter_t;

typedef enum {
    RECORDING_ITEM_MANUAL = 0,
    RECORDING_ITEM_ALARM,
    RECORDING_ITEM_MANUAL_ALARM
} recording_item_type_t;

typedef enum {
    RECORDING_ITEM_RECORDING = 0,
    RECORDING_ITEM_COMPLETE
} recording_item_state_t;

typedef enum {
    RECORDING_ITEM_AUDIO_UNKNOWN = 0,
    RECORDING_ITEM_AUDIO_OK,
    RECORDING_ITEM_AUDIO_FALLBACK_NO_AUDIO,
    RECORDING_ITEM_AUDIO_FAILED
} recording_item_audio_t;

typedef enum {
    RECORDING_CATALOG_OK = 0,
    RECORDING_CATALOG_INVALID,
    RECORDING_CATALOG_NOT_FOUND,
    RECORDING_CATALOG_UNAVAILABLE
} recording_catalog_result_t;

typedef struct {
    char name[RECORDING_CATALOG_NAME_CAPACITY];
    char started_at[RECORDING_CATALOG_TIME_CAPACITY];
    recording_item_type_t type;
    recording_item_state_t state;
    recording_item_audio_t audio;
    bool duration_known;
    unsigned int duration_seconds;
    uint64_t size_bytes;
} recording_catalog_item_t;

typedef struct {
    unsigned int page;
    unsigned int page_size;
    unsigned int total;
    size_t count;
    recording_catalog_item_t items[RECORDING_CATALOG_PAGE_SIZE];
} recording_catalog_page_t;

bool recording_catalog_init(const char *directory, const char *event_log_path);
void recording_catalog_shutdown(void);
recording_catalog_result_t recording_catalog_get_page(
    recording_filter_t filter,
    unsigned int page,
    recording_catalog_page_t *output);
recording_catalog_result_t recording_catalog_open_download(
    const char *name,
    int *fd,
    uint64_t *size_bytes);

#endif
