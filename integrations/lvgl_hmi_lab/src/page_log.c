#include "page_log.h"

#include "alarm_event_service.h"
#include "ui_theme.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>

static lv_obj_t *log_list;
static lv_obj_t *status_label;
static lv_timer_t *log_timer;
static off_t loaded_size = (off_t)-1;
static time_t loaded_mtime = (time_t)-1;

static void load_event_log(void)
{
    if(log_list == NULL || status_label == NULL) {
        return;
    }

    struct stat file_stat;
    if(stat(ALARM_EVENT_LOG_PATH, &file_stat) != 0) {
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

    lv_obj_clean(log_list);
    char line[512];
    int event_count = 0;
    while(fgets(line, sizeof(line), file) != NULL) {
        line[strcspn(line, "\r\n")] = '\0';
        if(line[0] != '\0') {
            lv_list_add_text(log_list, line);
            event_count++;
        }
    }
    fclose(file);

    lv_label_set_text_fmt(status_label,
                          "events.log: %d    %s",
                          event_count,
                          ALARM_EVENT_LOG_PATH);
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
    if(log_timer != NULL) {
        lv_timer_delete(log_timer);
        log_timer = NULL;
    }
    log_list = NULL;
    status_label = NULL;
    loaded_size = (off_t)-1;
    loaded_mtime = (time_t)-1;
}
