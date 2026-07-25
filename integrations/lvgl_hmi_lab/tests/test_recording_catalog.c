#define _POSIX_C_SOURCE 200809L

#include "recording_catalog.h"

#include <assert.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static recording_status_t current_status;

void recording_service_get_status(recording_status_t *status)
{
    if(status != NULL) {
        *status = current_status;
    }
}

static void join_path(char *output,
                      size_t capacity,
                      const char *directory,
                      const char *name)
{
    int length = snprintf(output, capacity, "%s/%s", directory, name);
    assert(length > 0 && (size_t)length < capacity);
}

static void write_bytes(const char *path, size_t count)
{
    FILE *file = fopen(path, "wb");
    assert(file != NULL);
    for(size_t i = 0u; i < count; ++i) {
        assert(fputc((int)(i & 0xFFu), file) != EOF);
    }
    assert(fclose(file) == 0);
}

static void append_line(FILE *file, const char *line)
{
    assert(fputs(line, file) >= 0);
    assert(fputc('\n', file) != EOF);
}

static const recording_catalog_item_t *find_item(
    const recording_catalog_page_t *page,
    const char *name)
{
    for(size_t i = 0u; i < page->count; ++i) {
        if(strcmp(page->items[i].name, name) == 0) {
            return &page->items[i];
        }
    }
    return NULL;
}

static void remove_tree(const char *directory)
{
    DIR *dir = opendir(directory);
    assert(dir != NULL);
    struct dirent *entry;
    char path[512];
    while((entry = readdir(dir)) != NULL) {
        if(strcmp(entry->d_name, ".") == 0
           || strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        join_path(path, sizeof(path), directory, entry->d_name);
        assert(unlink(path) == 0);
    }
    assert(closedir(dir) == 0);
    assert(rmdir(directory) == 0);
}

int main(void)
{
    char directory_template[] = "/tmp/recording-catalog-XXXXXX";
    char *directory = mkdtemp(directory_template);
    assert(directory != NULL);

    const char *combined_name =
        "manual-2026-07-25_20-00-00-0001.mkv";
    const char *old_alarm_name =
        "alarm-2026-07-25_19-00-00-0002.mkv";
    char path[512];
    join_path(path, sizeof(path), directory, combined_name);
    write_bytes(path, 41u);
    join_path(path, sizeof(path), directory, old_alarm_name);
    write_bytes(path, 42u);

    for(unsigned int hour = 0u; hour < 18u; ++hour) {
        char name[RECORDING_FILENAME_CAPACITY];
        int length = snprintf(name,
                              sizeof(name),
                              "%s-2026-07-25_%02u-00-00-%04u.mkv",
                              hour % 2u == 0u ? "manual" : "alarm",
                              hour,
                              hour + 10u);
        assert(length > 0 && (size_t)length < sizeof(name));
        join_path(path, sizeof(path), directory, name);
        write_bytes(path, (size_t)hour + 1u);
    }

    char log_path[512];
    join_path(log_path, sizeof(log_path), directory, "events.log");
    FILE *log = fopen(log_path, "wb");
    assert(log != NULL);
    append_line(log, "this line is malformed and must be ignored");
    append_line(
        log,
        "2026-07-25_20-00-22 RECORDING reason=MANUAL+ALARM "
        "video=manual-2026-07-25_20-00-00-0001.mkv video_result=OK "
        "audio=1 audio_result=OK duration=22");
    append_line(
        log,
        "2026-07-25_20-00-05 ALARM temp=33.0C "
        "video=manual-2026-07-25_20-00-00-0001.mkv "
        "video_result=LINKED audio=0 audio_result=FAILED");
    append_line(
        log,
        "2026-07-25_19-00-10 ALARM temp=33.0C "
        "video=alarm-2026-07-25_19-00-00-0002.mkv video_result=OK "
        "audio=0 audio_result=FALLBACK_NO_AUDIO duration=-1");
    assert(fclose(log) == 0);

    const char *active_name =
        "manual-2026-07-25_21-00-00-0004.mkv";
    char active_part_name[RECORDING_FILENAME_CAPACITY + 8u];
    int part_length = snprintf(active_part_name,
                               sizeof(active_part_name),
                               "%s.part",
                               active_name);
    assert(part_length > 0
           && (size_t)part_length < sizeof(active_part_name));
    join_path(path, sizeof(path), directory, active_part_name);
    write_bytes(path, 43u);

    memset(&current_status, 0, sizeof(current_status));
    current_status.state = RECORDING_STATE_RECORDING;
    current_status.active_reasons = RECORDING_REASON_MANUAL;
    current_status.reason_history =
        RECORDING_REASON_MANUAL | RECORDING_REASON_ALARM;
    current_status.elapsed_seconds = 7u;
    memcpy(current_status.filename, active_name, strlen(active_name) + 1u);

    const char *link_name =
        "manual-2026-07-24_23-59-59-0099.mkv";
    char link_path[512];
    join_path(link_path, sizeof(link_path), directory, link_name);
    assert(symlink(log_path, link_path) == 0);

    const char *expired_name =
        "manual-2025-01-01_00-00-00-0001.mkv";
    join_path(path, sizeof(path), directory, expired_name);
    write_bytes(path, 44u);

    assert(recording_catalog_init(directory, log_path));

    recording_catalog_page_t page;
    assert(recording_catalog_get_page(RECORDING_FILTER_ALL, 1u, &page)
           == RECORDING_CATALOG_OK);
    assert(page.page_size == 20u);
    assert(page.page == 1u);
    assert(page.total == 21u);
    assert(page.count == 20u);
    const recording_catalog_item_t *active = find_item(&page, active_name);
    assert(active != NULL);
    assert(active->state == RECORDING_ITEM_RECORDING);
    assert(active->type == RECORDING_ITEM_MANUAL_ALARM);
    assert(active->duration_known && active->duration_seconds == 7u);
    assert(active->size_bytes == 43u);

    assert(recording_catalog_get_page(RECORDING_FILTER_ALL, 2u, &page)
           == RECORDING_CATALOG_OK);
    assert(page.count == 1u);
    assert(find_item(&page, expired_name) == NULL);

    assert(recording_catalog_get_page(RECORDING_FILTER_MANUAL, 1u, &page)
           == RECORDING_CATALOG_OK);
    const recording_catalog_item_t *combined = find_item(&page, combined_name);
    assert(combined != NULL);
    assert(combined->type == RECORDING_ITEM_MANUAL_ALARM);
    assert(combined->duration_known && combined->duration_seconds == 22u);
    assert(combined->audio == RECORDING_ITEM_AUDIO_OK);

    assert(recording_catalog_get_page(RECORDING_FILTER_ALARM, 1u, &page)
           == RECORDING_CATALOG_OK);
    combined = find_item(&page, combined_name);
    assert(combined != NULL);
    const recording_catalog_item_t *old_alarm = find_item(
        &page, old_alarm_name);
    assert(old_alarm != NULL);
    assert(!old_alarm->duration_known);
    assert(old_alarm->audio == RECORDING_ITEM_AUDIO_FALLBACK_NO_AUDIO);

    int fd = -1;
    uint64_t size = 0u;
    assert(recording_catalog_open_download(combined_name, &fd, &size)
           == RECORDING_CATALOG_OK);
    assert(fd >= 0 && size == 41u);
    assert(close(fd) == 0);
    assert(recording_catalog_open_download("../events.log", &fd, &size)
           == RECORDING_CATALOG_INVALID);
    assert(recording_catalog_open_download(link_name, &fd, &size)
           == RECORDING_CATALOG_NOT_FOUND);
    assert(recording_catalog_open_download(active_part_name, &fd, &size)
           == RECORDING_CATALOG_INVALID);
    assert(recording_catalog_open_download(
               "manual-2026-7-25_21-00-00-0005.mkv", &fd, &size)
           == RECORDING_CATALOG_INVALID);

    recording_catalog_shutdown();
    remove_tree(directory);
    puts("recording catalog tests passed");
    return 0;
}
