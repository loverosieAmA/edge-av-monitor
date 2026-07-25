#include "page_setting.h"
#include "ui_theme.h"
#include "ui_dialog.h"

#include <stdio.h>
#include <errno.h>
#include <string.h>

static lv_obj_t * ta_name = NULL;
static lv_obj_t * ta_threshold = NULL;
static lv_obj_t * dropdown_mode = NULL;
static lv_obj_t * keyboard = NULL;

static void textarea_event_cb(lv_event_t * e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t * ta = lv_event_get_target_obj(e);

    if(keyboard == NULL) {
        return;
    }

    if(code == LV_EVENT_FOCUSED) {
        lv_keyboard_set_textarea(keyboard, ta);
        lv_obj_clear_flag(keyboard, LV_OBJ_FLAG_HIDDEN);
    }
}

static void keyboard_event_cb(lv_event_t * e)
{
    lv_event_code_t code = lv_event_get_code(e);

    if(code == LV_EVENT_READY || code == LV_EVENT_CANCEL) {
        if(keyboard) {
            lv_obj_add_flag(keyboard, LV_OBJ_FLAG_HIDDEN);
        }

        if(ta_name) {
            lv_obj_clear_state(ta_name, LV_STATE_FOCUSED);
        }

        if(ta_threshold) {
            lv_obj_clear_state(ta_threshold, LV_STATE_FOCUSED);
        }
    }
}

static void save_btn_event_cb(lv_event_t * e)
{
    (void)e;

    const char * name = lv_textarea_get_text(ta_name);
    const char * threshold = lv_textarea_get_text(ta_threshold);

    char mode[64];
    lv_dropdown_get_selected_str(dropdown_mode, mode, sizeof(mode));

    FILE * fp = fopen("./lvgl_config.txt", "w");
    if(fp == NULL) {
        char err_buf[160];
        snprintf(err_buf, sizeof(err_buf), "配置保存失败：%s", strerror(errno));

        printf("open config failed: %s\n", strerror(errno));
        fflush(stdout);

        ui_dialog_error("保存失败", err_buf);
        return;
    }

    fprintf(fp, "name=%s\n", name);
    fprintf(fp, "threshold=%s\n", threshold);
    fprintf(fp, "mode=%s\n", mode);

    fclose(fp);

    printf("config saved to ./lvgl_config.txt\n");
    fflush(stdout);

    ui_dialog_info("保存成功", "配置已写入文件。");
}

void page_setting_create(lv_obj_t * parent)
{
    lv_obj_set_style_pad_all(parent, 14, 0);
    lv_obj_set_style_pad_gap(parent, 12, 0);
    lv_obj_set_flex_flow(parent, LV_FLEX_FLOW_COLUMN);

    lv_obj_t * title = lv_label_create(parent);
    lv_label_set_text(title, "参数设置");
    lv_obj_add_style(title, ui_style_card_title(), 0);

    lv_obj_t * card = lv_obj_create(parent);
    lv_obj_set_size(card, LV_PCT(100), 455);
    lv_obj_add_style(card, ui_style_card(), 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_gap(card, 10, 0);

    lv_obj_t * name_label = lv_label_create(card);
    lv_label_set_text(name_label, "设备名称");
    lv_obj_add_style(name_label, ui_style_text_main(), 0);

    ta_name = lv_textarea_create(card);
    lv_obj_set_size(ta_name, 380, 48);
    lv_textarea_set_one_line(ta_name, true);
    lv_textarea_set_text(ta_name, "iMX6ULL-HMI");
    lv_obj_set_style_text_font(ta_name, ui_font_cn_20(), 0);
    lv_obj_set_style_text_color(ta_name, lv_color_hex(0xD8E2F0), 0);
    lv_obj_set_style_bg_color(ta_name, lv_color_hex(0x0B1018), 0);
    lv_obj_set_style_bg_opa(ta_name, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(ta_name, lv_color_hex(0x26364D), 0);
    lv_obj_set_style_border_width(ta_name, 1, 0);
    lv_obj_add_event_cb(ta_name, textarea_event_cb, LV_EVENT_FOCUSED, NULL);

    lv_obj_t * threshold_label = lv_label_create(card);
    lv_label_set_text(threshold_label, "报警阈值");
    lv_obj_add_style(threshold_label, ui_style_text_main(), 0);

    ta_threshold = lv_textarea_create(card);
    lv_obj_set_size(ta_threshold, 380, 48);
    lv_textarea_set_one_line(ta_threshold, true);
    lv_textarea_set_accepted_chars(ta_threshold, "0123456789");
    lv_textarea_set_text(ta_threshold, "60");
    lv_obj_set_style_text_font(ta_threshold, ui_font_cn_20(), 0);
    lv_obj_set_style_text_color(ta_threshold, lv_color_hex(0xD8E2F0), 0);
    lv_obj_set_style_bg_color(ta_threshold, lv_color_hex(0x0B1018), 0);
    lv_obj_set_style_bg_opa(ta_threshold, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(ta_threshold, lv_color_hex(0x26364D), 0);
    lv_obj_set_style_border_width(ta_threshold, 1, 0);
    lv_obj_add_event_cb(ta_threshold, textarea_event_cb, LV_EVENT_FOCUSED, NULL);

    lv_obj_t * mode_label = lv_label_create(card);
    lv_label_set_text(mode_label, "工作模式");
    lv_obj_add_style(mode_label, ui_style_text_main(), 0);

    dropdown_mode = lv_dropdown_create(card);
    lv_dropdown_set_options(dropdown_mode, "自动\n手动\n节能\n调试");
    lv_obj_set_width(dropdown_mode, 260);
    lv_obj_set_style_text_font(dropdown_mode, ui_font_cn_20(), 0);
    lv_obj_set_style_text_color(dropdown_mode, lv_color_hex(0xD8E2F0), 0);
    lv_obj_set_style_bg_color(dropdown_mode, lv_color_hex(0x0B1018), 0);
    lv_obj_set_style_bg_opa(dropdown_mode, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(dropdown_mode, lv_color_hex(0x26364D), 0);
    lv_obj_set_style_border_width(dropdown_mode, 1, 0);

    lv_obj_t * save_btn = lv_button_create(card);
    lv_obj_set_size(save_btn, 220, 56);
    lv_obj_add_style(save_btn, ui_style_btn_primary(), 0);
    lv_obj_add_event_cb(save_btn, save_btn_event_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t * save_label = lv_label_create(save_btn);
    lv_label_set_text(save_label, "保存配置");
    lv_obj_center(save_label);

    keyboard = lv_keyboard_create(parent);
    lv_obj_set_size(keyboard, 760, 190);
    lv_obj_set_style_text_font(keyboard, &lv_font_montserrat_20, 0);
    lv_obj_set_style_bg_color(keyboard, lv_color_hex(0x121B28), 0);
    lv_obj_set_style_bg_opa(keyboard, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(keyboard, lv_color_hex(0x26364D), 0);
    lv_obj_set_style_border_width(keyboard, 1, 0);
    lv_obj_add_event_cb(keyboard, keyboard_event_cb, LV_EVENT_ALL, NULL);
    lv_obj_add_flag(keyboard, LV_OBJ_FLAG_HIDDEN);
}

void page_setting_destroy(void)
{
    ta_name = NULL;
    ta_threshold = NULL;
    dropdown_mode = NULL;
    keyboard = NULL;
}
