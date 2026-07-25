#ifndef WEB_RECORDING_API_H
#define WEB_RECORDING_API_H

#include "recording_catalog.h"

#include <stdbool.h>
#include <stddef.h>

#define WEB_RECORDING_JSON_CAPACITY 16384u

bool web_recording_parse_list_target(const char *target,
                                     recording_filter_t *filter,
                                     unsigned int *page);
bool web_recording_parse_download_target(
    const char *target,
    char name[RECORDING_CATALOG_NAME_CAPACITY]);
bool web_recording_format_page_json(
    const recording_catalog_page_t *page,
    char output[WEB_RECORDING_JSON_CAPACITY],
    size_t *length);

#endif
