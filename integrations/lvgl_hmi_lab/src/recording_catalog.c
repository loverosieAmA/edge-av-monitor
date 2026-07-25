#define _POSIX_C_SOURCE 200809L

#include "recording_catalog.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#if !defined(O_DIRECTORY) || !defined(O_NOFOLLOW) \
    || !defined(AT_SYMLINK_NOFOLLOW)
#error "recording catalog requires Linux no-follow directory APIs"
#endif
#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif

#define CATALOG_ENTRY_CAPACITY (RECORDING_CATALOG_PAGE_SIZE + 1u)
#define CATALOG_LOG_LINE_CAPACITY 1024u
#define CATALOG_PATH_CAPACITY 512u

typedef struct {
    bool used;
    bool manual_reason;
    bool alarm_reason;
    bool recording_line;
    bool alarm_linked;
    bool duration_known;
    unsigned int duration_seconds;
    recording_item_audio_t audio;
    recording_catalog_item_t item;
} catalog_entry_t;

typedef struct {
    pthread_mutex_t lock;
    int directory_fd;
    char directory[CATALOG_PATH_CAPACITY];
    char event_log_path[CATALOG_PATH_CAPACITY];
    bool initialized;
} recording_catalog_service_t;

static recording_catalog_service_t service = {
    .lock = PTHREAD_MUTEX_INITIALIZER,
    .directory_fd = -1
};

static bool copy_text(char *destination, size_t capacity, const char *source)
{
    if(destination == NULL || source == NULL) {
        return false;
    }
    size_t length = strlen(source);
    if(length == 0u || length >= capacity) {
        return false;
    }
    memcpy(destination, source, length + 1u);
    return true;
}

static bool valid_simple_name(const char *name)
{
    if(name == NULL || name[0] == '\0') {
        return false;
    }
    for(const unsigned char *cursor = (const unsigned char *)name;
        *cursor != '\0';
        ++cursor) {
        if(!((*cursor >= 'a' && *cursor <= 'z')
             || (*cursor >= 'A' && *cursor <= 'Z')
             || (*cursor >= '0' && *cursor <= '9')
             || *cursor == '.' || *cursor == '_' || *cursor == '-')) {
            return false;
        }
    }
    return true;
}

static bool parse_filename_timestamp(const char *name,
                                     char output[RECORDING_CATALOG_TIME_CAPACITY])
{
    if(!valid_simple_name(name) || output == NULL) {
        return false;
    }
    bool manual = strncmp(name, "manual-", 7u) == 0;
    bool alarm = strncmp(name, "alarm-", 6u) == 0;
    size_t prefix_length = manual ? 7u : 6u;
    if((!manual && !alarm) || strlen(name) != prefix_length + 28u
       || strstr(name, ".part") != NULL) {
        return false;
    }

    const char *stamp = strchr(name, '-');
    if(stamp == NULL) {
        return false;
    }
    ++stamp;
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
    if(strcmp(&stamp[25], "mkv") != 0) {
        return false;
    }
    int year = 0;
    int month = 0;
    int day = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;
    unsigned int sequence = 0u;
    char trailing = '\0';
    int parsed = sscanf(stamp,
                        "%d-%d-%d_%d-%d-%d-%u.mkv%c",
                        &year,
                        &month,
                        &day,
                        &hour,
                        &minute,
                        &second,
                        &sequence,
                        &trailing);
    if(parsed != 7 || year < 2000 || year > 2100 || month < 1 || month > 12
       || day < 1 || day > 31 || hour < 0 || hour > 23 || minute < 0
       || minute > 59 || second < 0 || second > 60 || sequence > 9999u) {
        return false;
    }
    int length = snprintf(output,
                          RECORDING_CATALOG_TIME_CAPACITY,
                          "%04d-%02d-%02dT%02d:%02d:%02d+08:00",
                          year,
                          month,
                          day,
                          hour,
                          minute,
                          second);
    return length > 0 && (size_t)length < RECORDING_CATALOG_TIME_CAPACITY;
}

static bool is_completed_name(const char *name)
{
    char timestamp[RECORDING_CATALOG_TIME_CAPACITY];
    return parse_filename_timestamp(name, timestamp);
}

static recording_item_type_t entry_type(const catalog_entry_t *entry)
{
    if(entry->manual_reason && entry->alarm_reason) {
        return RECORDING_ITEM_MANUAL_ALARM;
    }
    return entry->alarm_reason
        ? RECORDING_ITEM_ALARM
        : RECORDING_ITEM_MANUAL;
}

static bool matches_filter(recording_item_type_t type,
                           recording_filter_t filter)
{
    if(filter == RECORDING_FILTER_ALL) {
        return true;
    }
    if(filter == RECORDING_FILTER_MANUAL) {
        return type == RECORDING_ITEM_MANUAL
            || type == RECORDING_ITEM_MANUAL_ALARM;
    }
    if(filter == RECORDING_FILTER_ALARM) {
        return type == RECORDING_ITEM_ALARM
            || type == RECORDING_ITEM_MANUAL_ALARM;
    }
    return false;
}

static catalog_entry_t *find_entry(catalog_entry_t entries[CATALOG_ENTRY_CAPACITY],
                                   size_t count,
                                   const char *name)
{
    for(size_t i = 0u; i < count; ++i) {
        if(entries[i].used && strcmp(entries[i].item.name, name) == 0) {
            return &entries[i];
        }
    }
    return NULL;
}

static bool initialize_entry(catalog_entry_t *entry,
                             const char *name,
                             recording_item_state_t state,
                             uint64_t size_bytes)
{
    if(entry == NULL || !is_completed_name(name)) {
        return false;
    }
    memset(entry, 0, sizeof(*entry));
    entry->used = true;
    entry->audio = RECORDING_ITEM_AUDIO_UNKNOWN;
    entry->item.state = state;
    entry->item.audio = RECORDING_ITEM_AUDIO_UNKNOWN;
    entry->item.size_bytes = size_bytes;
    if(!copy_text(entry->item.name, sizeof(entry->item.name), name)
       || !parse_filename_timestamp(name, entry->item.started_at)) {
        return false;
    }
    entry->manual_reason = strncmp(name, "manual-", 7u) == 0;
    entry->alarm_reason = strncmp(name, "alarm-", 6u) == 0;
    entry->item.type = entry_type(entry);
    return true;
}

static catalog_entry_t *append_entry(catalog_entry_t entries[CATALOG_ENTRY_CAPACITY],
                                     size_t *count,
                                     const char *name,
                                     recording_item_state_t state,
                                     uint64_t size_bytes)
{
    if(*count >= CATALOG_ENTRY_CAPACITY
       || !initialize_entry(&entries[*count], name, state, size_bytes)) {
        return NULL;
    }
    catalog_entry_t *entry = &entries[*count];
    (*count)++;
    return entry;
}

static bool token_value(const char *line,
                        const char *key,
                        char *output,
                        size_t capacity)
{
    const char *start = strstr(line, key);
    if(start == NULL || (start != line && start[-1] != ' ')) {
        return false;
    }
    start += strlen(key);
    const char *end = start;
    while(*end != '\0' && *end != ' ' && *end != '\r' && *end != '\n') {
        ++end;
    }
    size_t length = (size_t)(end - start);
    if(length == 0u || length >= capacity) {
        return false;
    }
    memcpy(output, start, length);
    output[length] = '\0';
    return true;
}

static bool parse_unsigned_value(const char *text, unsigned int *value)
{
    if(text == NULL || value == NULL || text[0] == '\0') {
        return false;
    }
    for(const unsigned char *cursor = (const unsigned char *)text;
        *cursor != '\0';
        ++cursor) {
        if(*cursor < '0' || *cursor > '9') {
            return false;
        }
    }
    errno = 0;
    char *end = NULL;
    unsigned long parsed = strtoul(text, &end, 10);
    if(errno == ERANGE || end == text || *end != '\0' || parsed > UINT_MAX) {
        return false;
    }
    *value = (unsigned int)parsed;
    return true;
}

static void merge_log_line(const char *line,
                           catalog_entry_t entries[CATALOG_ENTRY_CAPACITY],
                           size_t count)
{
    char filename[RECORDING_CATALOG_NAME_CAPACITY];
    if(!token_value(line, "video=", filename, sizeof(filename))
       || strcmp(filename, "NONE") == 0) {
        return;
    }
    catalog_entry_t *entry = find_entry(entries, count, filename);
    if(entry == NULL) {
        return;
    }

    bool current_recording_line = strstr(line, " RECORDING ") != NULL;
    bool may_update_result = current_recording_line || !entry->recording_line;
    if(current_recording_line) {
        entry->recording_line = true;
    }

    char reason[64];
    if(token_value(line, "reason=", reason, sizeof(reason))) {
        if(strstr(reason, "MANUAL") != NULL) {
            entry->manual_reason = true;
        }
        if(strstr(reason, "ALARM") != NULL) {
            entry->alarm_reason = true;
        }
    }
    if(strstr(line, "video_result=LINKED") != NULL) {
        entry->alarm_linked = true;
        entry->alarm_reason = true;
    }

    if(may_update_result) {
        char duration[32];
        if(token_value(line, "duration=", duration, sizeof(duration))) {
            unsigned int value = 0u;
            if(parse_unsigned_value(duration, &value)) {
                entry->duration_known = true;
                entry->duration_seconds = value;
            }
        }

        char audio_result[64];
        if(token_value(line,
                       "audio_result=",
                       audio_result,
                       sizeof(audio_result))) {
            if(strcmp(audio_result, "OK") == 0) {
                entry->audio = RECORDING_ITEM_AUDIO_OK;
            } else if(strcmp(audio_result, "FALLBACK_NO_AUDIO") == 0) {
                entry->audio = RECORDING_ITEM_AUDIO_FALLBACK_NO_AUDIO;
            } else if(strcmp(audio_result, "FAILED") == 0) {
                entry->audio = RECORDING_ITEM_AUDIO_FAILED;
            }
        }
    }
}

static int compare_entries(const void *left_pointer, const void *right_pointer)
{
    const catalog_entry_t *left = left_pointer;
    const catalog_entry_t *right = right_pointer;
    int timestamp = strcmp(right->item.started_at, left->item.started_at);
    if(timestamp != 0) {
        return timestamp;
    }
    return strcmp(right->item.name, left->item.name);
}

static bool add_directory_files(catalog_entry_t entries[CATALOG_ENTRY_CAPACITY],
                                 size_t *count)
{
    /* dup() shares the directory offset and would empty later refreshes. */
    int scan_fd = openat(service.directory_fd,
                         ".",
                         O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if(scan_fd < 0) {
        return false;
    }
    DIR *directory = fdopendir(scan_fd);
    if(directory == NULL) {
        close(scan_fd);
        return false;
    }

    struct dirent *item;
    while((item = readdir(directory)) != NULL) {
        if(!is_completed_name(item->d_name)
           || find_entry(entries, *count, item->d_name) != NULL) {
            continue;
        }
        struct stat status;
        if(fstatat(service.directory_fd,
                   item->d_name,
                   &status,
                   AT_SYMLINK_NOFOLLOW) != 0
           || !S_ISREG(status.st_mode)) {
            continue;
        }
        catalog_entry_t candidate;
        if(!initialize_entry(&candidate,
                             item->d_name,
                             RECORDING_ITEM_COMPLETE,
                             (uint64_t)status.st_size)) {
            continue;
        }
        if(*count < RECORDING_CATALOG_PAGE_SIZE) {
            entries[(*count)++] = candidate;
            continue;
        }

        size_t oldest = 0u;
        for(size_t i = 1u; i < *count; ++i) {
            if(compare_entries(&entries[i], &entries[oldest]) > 0) {
                oldest = i;
            }
        }
        if(compare_entries(&candidate, &entries[oldest]) < 0) {
            entries[oldest] = candidate;
        }
    }
    bool success = closedir(directory) == 0;
    return success;
}

static void add_active_session(catalog_entry_t entries[CATALOG_ENTRY_CAPACITY],
                               size_t *count)
{
    recording_status_t status;
    recording_service_get_status(&status);
    if(status.state == RECORDING_STATE_IDLE || status.filename[0] == '\0') {
        return;
    }

    catalog_entry_t *entry = find_entry(entries, *count, status.filename);
    if(entry == NULL) {
        struct stat part_status;
        char part_name[RECORDING_CATALOG_NAME_CAPACITY + 8u];
        int length = snprintf(part_name,
                              sizeof(part_name),
                              "%s.part",
                              status.filename);
        uint64_t size = 0u;
        if(length > 0 && (size_t)length < sizeof(part_name)
           && fstatat(service.directory_fd,
                      part_name,
                      &part_status,
                      AT_SYMLINK_NOFOLLOW) == 0
           && S_ISREG(part_status.st_mode)) {
            size = (uint64_t)part_status.st_size;
        }
        entry = append_entry(entries,
                             count,
                             status.filename,
                             RECORDING_ITEM_RECORDING,
                             size);
    }
    if(entry == NULL) {
        return;
    }
    entry->item.state = RECORDING_ITEM_RECORDING;
    entry->manual_reason =
        (status.reason_history & RECORDING_REASON_MANUAL) != 0u;
    entry->alarm_reason =
        (status.reason_history & RECORDING_REASON_ALARM) != 0u;
    entry->item.type = entry_type(entry);
    entry->duration_known = true;
    entry->duration_seconds = status.elapsed_seconds;
    entry->item.duration_known = true;
    entry->item.duration_seconds = status.elapsed_seconds;
    entry->item.audio = RECORDING_ITEM_AUDIO_UNKNOWN;
}

static bool load_page_entries(catalog_entry_t entries[CATALOG_ENTRY_CAPACITY],
                              size_t *count)
{
    if(!add_directory_files(entries, count)) {
        return false;
    }

    FILE *log = fopen(service.event_log_path, "rb");
    if(log != NULL) {
        char line[CATALOG_LOG_LINE_CAPACITY];
        while(fgets(line, sizeof(line), log) != NULL) {
            merge_log_line(line, entries, *count);
        }
        fclose(log);
    }

    add_active_session(entries, count);
    for(size_t i = 0u; i < *count; ++i) {
        entries[i].item.type = entry_type(&entries[i]);
        entries[i].item.audio = entries[i].audio;
        entries[i].item.duration_known = entries[i].duration_known;
        entries[i].item.duration_seconds = entries[i].duration_seconds;
    }
    qsort(entries, *count, sizeof(entries[0]), compare_entries);
    return true;
}

bool recording_catalog_init(const char *directory, const char *event_log_path)
{
    if(directory == NULL || event_log_path == NULL
       || strlen(directory) >= sizeof(service.directory)
       || strlen(event_log_path) >= sizeof(service.event_log_path)) {
        return false;
    }
    pthread_mutex_lock(&service.lock);
    if(service.initialized) {
        pthread_mutex_unlock(&service.lock);
        return true;
    }
    int directory_fd = open(directory, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if(directory_fd < 0
       || !copy_text(service.directory, sizeof(service.directory), directory)
       || !copy_text(service.event_log_path,
                    sizeof(service.event_log_path),
                    event_log_path)) {
        if(directory_fd >= 0) {
            close(directory_fd);
        }
        pthread_mutex_unlock(&service.lock);
        return false;
    }
    service.directory_fd = directory_fd;
    service.initialized = true;
    pthread_mutex_unlock(&service.lock);
    return true;
}

void recording_catalog_shutdown(void)
{
    pthread_mutex_lock(&service.lock);
    int directory_fd = service.directory_fd;
    service.directory_fd = -1;
    service.initialized = false;
    pthread_mutex_unlock(&service.lock);
    if(directory_fd >= 0) {
        close(directory_fd);
    }
}

recording_catalog_result_t recording_catalog_get_page(
    recording_filter_t filter,
    unsigned int page,
    recording_catalog_page_t *output)
{
    if(output == NULL || page == 0u
       || (filter != RECORDING_FILTER_ALL
           && filter != RECORDING_FILTER_MANUAL
           && filter != RECORDING_FILTER_ALARM)) {
        return RECORDING_CATALOG_INVALID;
    }

    pthread_mutex_lock(&service.lock);
    if(!service.initialized) {
        pthread_mutex_unlock(&service.lock);
        return RECORDING_CATALOG_UNAVAILABLE;
    }

    catalog_entry_t entries[CATALOG_ENTRY_CAPACITY];
    memset(entries, 0, sizeof(entries));
    size_t count = 0u;
    bool loaded = load_page_entries(entries, &count);
    if(!loaded) {
        pthread_mutex_unlock(&service.lock);
        return RECORDING_CATALOG_UNAVAILABLE;
    }

    memset(output, 0, sizeof(*output));
    output->page = page;
    output->page_size = RECORDING_CATALOG_PAGE_SIZE;
    unsigned int total = 0u;
    uint64_t matched_index = 0u;
    uint64_t start_index = ((uint64_t)page - 1u)
                         * RECORDING_CATALOG_PAGE_SIZE;
    for(size_t i = 0u; i < count; ++i) {
        entries[i].item.type = entry_type(&entries[i]);
        if(!matches_filter(entries[i].item.type, filter)) {
            continue;
        }
        total++;
        if(matched_index >= start_index
           && output->count < RECORDING_CATALOG_PAGE_SIZE) {
            output->items[output->count++] = entries[i].item;
        }
        matched_index++;
    }
    output->total = total;
    pthread_mutex_unlock(&service.lock);
    return RECORDING_CATALOG_OK;
}

recording_catalog_result_t recording_catalog_open_download(
    const char *name,
    int *fd,
    uint64_t *size_bytes)
{
    if(fd == NULL || size_bytes == NULL || !valid_simple_name(name)
       || !is_completed_name(name)
       || strstr(name, ".part") != NULL) {
        return RECORDING_CATALOG_INVALID;
    }

    pthread_mutex_lock(&service.lock);
    if(!service.initialized) {
        pthread_mutex_unlock(&service.lock);
        return RECORDING_CATALOG_UNAVAILABLE;
    }
    int opened = openat(service.directory_fd,
                        name,
                        O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if(opened < 0) {
        pthread_mutex_unlock(&service.lock);
        return RECORDING_CATALOG_NOT_FOUND;
    }
    struct stat status;
    if(fstat(opened, &status) != 0 || !S_ISREG(status.st_mode)) {
        close(opened);
        pthread_mutex_unlock(&service.lock);
        return RECORDING_CATALOG_NOT_FOUND;
    }
    *fd = opened;
    *size_bytes = (uint64_t)status.st_size;
    pthread_mutex_unlock(&service.lock);
    return RECORDING_CATALOG_OK;
}
