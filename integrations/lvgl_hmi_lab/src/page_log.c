#include "page_log.h"

#include "alarm_event_service.h"
#include "ui_dialog.h"
#include "ui_theme.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>

#define EVENT_RECORD_CAPACITY 32u
#define EVENT_TEXT_CAPACITY 512u
#define EVENT_PATH_CAPACITY 384u
#define PREVIEW_WIDTH 640
#define PREVIEW_HEIGHT 360
#define PREVIEW_PIXEL_COUNT (PREVIEW_WIDTH * PREVIEW_HEIGHT)

typedef struct {
    char text[EVENT_TEXT_CAPACITY];
    char snapshot_path[EVENT_PATH_CAPACITY];
} event_record_t;

static lv_obj_t *log_list;
static lv_obj_t *status_label;
static lv_timer_t *log_timer;
static lv_obj_t *preview_overlay;
static off_t loaded_size = (off_t)-1;
static time_t loaded_mtime = (time_t)-1;
static event_record_t event_records[EVENT_RECORD_CAPACITY];
static size_t event_record_count;
static uint16_t preview_pixels[PREVIEW_PIXEL_COUNT];
static lv_image_dsc_t preview_image;

static bool parse_event_record(const char *line, event_record_t *record)
{
    const char *snapshot = strstr(line, "snapshot=");
    if(snapshot == NULL) {
        return false;
    }
    snapshot += strlen("snapshot=");

    const char *end = strchr(snapshot, ' ');
    size_t name_length = end == NULL
        ? strlen(snapshot)
        : (size_t)(end - snapshot);
    if(name_length == 0u || name_length >= EVENT_PATH_CAPACITY) {
        return false;
    }

    snprintf(record->text, sizeof(record->text), "%s", line);
    if(snapshot[0] == '/') {
        snprintf(record->snapshot_path,
                 sizeof(record->snapshot_path),
                 "%.*s",
                 (int)name_length,
                 snapshot);
    } else {
        snprintf(record->snapshot_path,
                 sizeof(record->snapshot_path),
                 "%s/%.*s",
                 ALARM_EVENT_DIRECTORY,
                 (int)name_length,
                 snapshot);
    }
    return true;
}

static bool load_ppm_rgb565(const char *path)
{
    FILE *file = fopen(path, "rb");
    if(file == NULL) {
        return false;
    }

    char magic[3] = {0};
    int width = 0;
    int height = 0;
    int max_value = 0;
    bool valid = fscanf(file,
                        "%2s %d %d %d",
                        magic,
                        &width,
                        &height,
                        &max_value) == 4
        && strcmp(magic, "P6") == 0
        && width == PREVIEW_WIDTH
        && height == PREVIEW_HEIGHT
        && max_value == 255;

    int separator = valid ? fgetc(file) : EOF;
    if(!valid || separator == EOF) {
        fclose(file);
        return false;
    }

    unsigned char row[PREVIEW_WIDTH * 3];
    for(int y = 0; y < PREVIEW_HEIGHT; ++y) {
        if(fread(row, sizeof(row), 1u, file) != 1u) {
            fclose(file);
            return false;
        }

        for(int x = 0; x < PREVIEW_WIDTH; ++x) {
            unsigned int red = row[x * 3];
            unsigned int green = row[x * 3 + 1];
            unsigned int blue = row[x * 3 + 2];
            preview_pixels[y * PREVIEW_WIDTH + x] =
                (uint16_t)(((red & 0xF8u) << 8)
                         | ((green & 0xFCu) << 3)
                         | (blue >> 3));
        }
    }

    fclose(file);
    return true;
}

static void close_preview_cb(lv_event_t *event)
{
    (void)event;
    if(preview_overlay != NULL) {
        lv_obj_delete(preview_overlay);
        preview_overlay = NULL;
    }
}

static void show_snapshot(const event_record_t *record)
{
    if(record == NULL || !load_ppm_rgb565(record->snapshot_path)) {
        /* 使用现有拉丁字形，避免裁剪中文字库再次出现缺字方框。 */
        ui_dialog_error("PPM open failed", "Snapshot file is missing or invalid.");
        return;
    }

    if(preview_overlay != NULL) {
        lv_obj_delete(preview_overlay);
    }

    memset(&preview_image, 0, sizeof(preview_image));
    preview_image.header.magic = LV_IMAGE_HEADER_MAGIC;
    preview_image.header.cf = LV_COLOR_FORMAT_RGB565;
    preview_image.header.w = PREVIEW_WIDTH;
    preview_image.header.h = PREVIEW_HEIGHT;
    preview_image.header.stride = PREVIEW_WIDTH * 2;
    preview_image.data_size = sizeof(preview_pixels);
    preview_image.data = (const uint8_t *)preview_pixels;

    preview_overlay = lv_obj_create(lv_layer_top());
    lv_obj_set_size(preview_overlay, LV_PCT(100), LV_PCT(100));
    lv_obj_set_pos(preview_overlay, 0, 0);
    lv_obj_set_style_radius(preview_overlay, 0, 0);
    lv_obj_set_style_border_width(preview_overlay, 0, 0);
    lv_obj_set_style_bg_color(preview_overlay, lv_color_hex(0x05080D), 0);
    lv_obj_set_style_bg_opa(preview_overlay, LV_OPA_90, 0);
    lv_obj_clear_flag(preview_overlay, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *panel = lv_obj_create(preview_overlay);
    lv_obj_set_size(panel, 700, 470);
    lv_obj_center(panel);
    lv_obj_add_style(panel, ui_style_card(), 0);
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);

    const char *filename = strrchr(record->snapshot_path, '/');
    filename = filename == NULL ? record->snapshot_path : filename + 1;

    lv_obj_t *title = lv_label_create(panel);
    lv_label_set_text(title, filename);
    lv_obj_add_style(title, ui_style_text_main(), 0);
    lv_obj_align(title, LV_ALIGN_TOP_LEFT, 8, 4);

    lv_obj_t *close_button = lv_button_create(panel);
    lv_obj_set_size(close_button, 46, 40);
    lv_obj_align(close_button, LV_ALIGN_TOP_RIGHT, -4, -4);
    lv_obj_add_style(close_button, ui_style_btn_primary(), 0);
    lv_obj_add_event_cb(
        close_button, close_preview_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *close_icon = lv_label_create(close_button);
    lv_label_set_text(close_icon, LV_SYMBOL_CLOSE);
    lv_obj_center(close_icon);

    lv_obj_t *image = lv_image_create(panel);
    lv_image_set_src(image, &preview_image);
    lv_obj_align(image, LV_ALIGN_BOTTOM_MID, 0, -16);
}

static void event_button_cb(lv_event_t *event)
{
    const event_record_t *record = lv_event_get_user_data(event);
    show_snapshot(record);
}

static void rebuild_event_buttons(void)
{
    lv_obj_clean(log_list);
    for(size_t i = event_record_count; i > 0u; --i) {
        event_record_t *record = &event_records[i - 1u];
        lv_obj_t *button = lv_list_add_button(
            log_list, LV_SYMBOL_IMAGE, record->text);
        lv_obj_add_event_cb(
            button, event_button_cb, LV_EVENT_CLICKED, record);
    }
}

static void load_event_log(void)
{
    if(log_list == NULL || status_label == NULL) {
        return;
    }

    struct stat file_stat;
    if(stat(ALARM_EVENT_LOG_PATH, &file_stat) != 0) {
        event_record_count = 0u;
        lv_obj_clean(log_list);
        lv_label_set_text(status_label, "events.log: waiting");
        loaded_size = (off_t)-1;
        loaded_mtime = (time_t)-1;
        return;
    }

    if(file_stat.st_size == loaded_size
       && file_stat.st_mtime == loaded_mtime) {
        return;
    }

    FILE *file = fopen(ALARM_EVENT_LOG_PATH, "r");
    if(file == NULL) {
        lv_label_set_text(status_label, "events.log: open failed");
        return;
    }

    event_record_count = 0u;
    char line[EVENT_TEXT_CAPACITY];
    while(fgets(line, sizeof(line), file) != NULL) {
        line[strcspn(line, "\r\n")] = '\0';
        if(line[0] == '\0') {
            continue;
        }

        if(event_record_count == EVENT_RECORD_CAPACITY) {
            memmove(&event_records[0],
                    &event_records[1],
                    sizeof(event_records[0])
                        * (EVENT_RECORD_CAPACITY - 1u));
            event_record_count--;
        }

        if(parse_event_record(line, &event_records[event_record_count])) {
            event_record_count++;
        }
    }
    fclose(file);

    rebuild_event_buttons();
    lv_label_set_text_fmt(status_label,
                          "events.log: %d    tap event to view snapshot",
                          (int)event_record_count);
    loaded_size = file_stat.st_size;
    loaded_mtime = file_stat.st_mtime;
}

static void log_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    load_event_log();
}

void page_log_create(lv_obj_t *parent)
{
    lv_obj_set_style_pad_all(parent, 14, 0);
    lv_obj_set_style_pad_gap(parent, 14, 0);
    lv_obj_set_flex_flow(parent, LV_FLEX_FLOW_COLUMN);

    lv_obj_t *title = lv_label_create(parent);
    lv_label_set_text(title, "事件日志");
    lv_obj_add_style(title, ui_style_card_title(), 0);

    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_size(card, LV_PCT(100), 455);
    lv_obj_add_style(card, ui_style_card(), 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_gap(card, 12, 0);

    status_label = lv_label_create(card);
    lv_label_set_text(status_label, "events.log: waiting");
    lv_obj_add_style(status_label, ui_style_text_muted(), 0);

    log_list = lv_list_create(card);
    lv_obj_set_size(log_list, LV_PCT(100), 390);
    lv_obj_set_style_bg_color(log_list, lv_color_hex(0x0B1018), 0);
    lv_obj_set_style_bg_opa(log_list, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(log_list, 1, 0);
    lv_obj_set_style_border_color(log_list, lv_color_hex(0x26364D), 0);
    lv_obj_set_style_radius(log_list, 8, 0);
    lv_obj_set_style_text_font(log_list, ui_font_cn_20(), 0);
    lv_obj_set_style_text_color(log_list, lv_color_hex(0xD8E2F0), 0);

    loaded_size = (off_t)-1;
    loaded_mtime = (time_t)-1;
    load_event_log();
    log_timer = lv_timer_create(log_timer_cb, 1000, NULL);
}

void page_log_destroy(void)
{
    if(preview_overlay != NULL) {
        lv_obj_delete(preview_overlay);
        preview_overlay = NULL;
    }
    if(log_timer != NULL) {
        lv_timer_delete(log_timer);
        log_timer = NULL;
    }
    log_list = NULL;
    status_label = NULL;
    event_record_count = 0u;
    loaded_size = (off_t)-1;
    loaded_mtime = (time_t)-1;
}
