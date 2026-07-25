#include "page_log.h"
#include "ui_theme.h"

#include <stdio.h>

static lv_obj_t * log_list = NULL;
static int log_count = 0;

static void add_log(const char * text)
{
    if(log_list == NULL) {
        return;
    }

    lv_list_add_text(log_list, text);
    log_count++;
}

static void add_btn_event_cb(lv_event_t * e)
{
    (void)e;

    char buf[128];
    snprintf(buf, sizeof(buf), "[%02d] 系统事件记录", log_count + 1);
    add_log(buf);
}

static void clear_btn_event_cb(lv_event_t * e)
{
    (void)e;

    if(log_list) {
        lv_obj_clean(log_list);
        log_count = 0;
    }
}

void page_log_create(lv_obj_t * parent)
{
    lv_obj_set_style_pad_all(parent, 14, 0);
    lv_obj_set_style_pad_gap(parent, 14, 0);
    lv_obj_set_flex_flow(parent, LV_FLEX_FLOW_COLUMN);

    lv_obj_t * title = lv_label_create(parent);
    lv_label_set_text(title, "事件日志");
    lv_obj_add_style(title, ui_style_card_title(), 0);

    lv_obj_t * card = lv_obj_create(parent);
    lv_obj_set_size(card, LV_PCT(100), 455);
    lv_obj_add_style(card, ui_style_card(), 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_gap(card, 12, 0);

    lv_obj_t * btn_row = lv_obj_create(card);
    lv_obj_set_size(btn_row, LV_PCT(100), 66);
    lv_obj_set_style_bg_opa(btn_row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(btn_row, 0, 0);
    lv_obj_set_style_pad_all(btn_row, 0, 0);
    lv_obj_set_style_pad_gap(btn_row, 18, 0);
    lv_obj_set_flex_flow(btn_row, LV_FLEX_FLOW_ROW);

    lv_obj_t * add_btn = lv_button_create(btn_row);
    lv_obj_set_size(add_btn, 160, 52);
    lv_obj_add_style(add_btn, ui_style_btn_primary(), 0);
    lv_obj_add_event_cb(add_btn, add_btn_event_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t * add_label = lv_label_create(add_btn);
    lv_label_set_text(add_label, "新增记录");
    lv_obj_center(add_label);

    lv_obj_t * clear_btn = lv_button_create(btn_row);
    lv_obj_set_size(clear_btn, 160, 52);
    lv_obj_add_style(clear_btn, ui_style_btn_danger(), 0);
    lv_obj_add_event_cb(clear_btn, clear_btn_event_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t * clear_label = lv_label_create(clear_btn);
    lv_label_set_text(clear_label, "清空");
    lv_obj_center(clear_label);

    log_list = lv_list_create(card);
    lv_obj_set_size(log_list, LV_PCT(100), 340);
    lv_obj_set_style_bg_color(log_list, lv_color_hex(0x0B1018), 0);
    lv_obj_set_style_bg_opa(log_list, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(log_list, 1, 0);
    lv_obj_set_style_border_color(log_list, lv_color_hex(0x26364D), 0);
    lv_obj_set_style_radius(log_list, 8, 0);
    lv_obj_set_style_text_font(log_list, ui_font_cn_20(), 0);
    lv_obj_set_style_text_color(log_list, lv_color_hex(0xD8E2F0), 0);

    add_log("[01] 系统启动");
    add_log("[02] LVGL 初始化完成");
    add_log("[03] 屏幕就绪");
    add_log("[04] 触摸输入就绪");
}

void page_log_destroy(void)
{
    log_list = NULL;
    log_count = 0;
}
