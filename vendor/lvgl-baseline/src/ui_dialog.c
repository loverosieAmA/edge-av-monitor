#include "ui_dialog.h"
#include "ui_theme.h"
#include "lvgl/lvgl.h"

static void close_event_cb(lv_event_t * e)
{
    lv_obj_t * obj = lv_event_get_user_data(e);
    lv_obj_delete(obj);
}

static void dialog_create(const char * title, const char * text, bool danger)
{
    lv_obj_t * box = lv_obj_create(lv_layer_top());
    lv_obj_set_size(box, 430, 220);
    lv_obj_center(box);
    lv_obj_add_style(box, ui_style_card(), 0);
    lv_obj_set_style_bg_color(box, danger ? lv_color_hex(0x241216) : lv_color_hex(0x121B28), 0);
    lv_obj_set_style_border_color(box, danger ? lv_color_hex(0xFF4D5A) : lv_color_hex(0x26D9FF), 0);
    lv_obj_set_style_pad_all(box, 18, 0);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_gap(box, 15, 0);

    lv_obj_t * title_label = lv_label_create(box);
    lv_label_set_text(title_label, title);
    lv_obj_add_style(title_label, ui_style_card_title(), 0);
    lv_obj_set_style_text_color(title_label, danger ? lv_color_hex(0xFF4D5A) : lv_color_hex(0x26D9FF), 0);

    lv_obj_t * text_label = lv_label_create(box);
    lv_label_set_text(text_label, text);
    lv_obj_add_style(text_label, ui_style_text_main(), 0);
    lv_obj_set_width(text_label, 380);
    lv_label_set_long_mode(text_label, LV_LABEL_LONG_WRAP);

    lv_obj_t * btn = lv_button_create(box);
    lv_obj_set_size(btn, 130, 48);
    lv_obj_add_style(btn, danger ? ui_style_btn_danger() : ui_style_btn_primary(), 0);
    lv_obj_add_event_cb(btn, close_event_cb, LV_EVENT_CLICKED, box);

    lv_obj_t * btn_label = lv_label_create(btn);
    lv_label_set_text(btn_label, "关闭");
    lv_obj_center(btn_label);
}

void ui_dialog_info(const char * title, const char * text)
{
    dialog_create(title, text, false);
}

void ui_dialog_error(const char * title, const char * text)
{
    dialog_create(title, text, true);
}
