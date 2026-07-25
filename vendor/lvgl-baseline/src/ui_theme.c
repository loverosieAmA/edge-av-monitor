#include "ui_theme.h"

static lv_style_t style_screen;
static lv_style_t style_status_bar;
static lv_style_t style_nav;
static lv_style_t style_nav_btn;
static lv_style_t style_nav_btn_checked;
static lv_style_t style_content;
static lv_style_t style_card;
static lv_style_t style_card_title;
static lv_style_t style_text_main;
static lv_style_t style_text_muted;
static lv_style_t style_btn_primary;
static lv_style_t style_btn_danger;
static lv_style_t style_bar_main;
static lv_style_t style_bar_indic;

static bool inited = false;

const lv_font_t * ui_font_cn_20(void)
{
    return &font_cn_20;
}

const lv_font_t * ui_font_cn_28(void)
{
    return &font_cn_28;
}

const lv_font_t * ui_font_icon(void)
{
    return &lv_font_montserrat_24;
}

void ui_theme_init(void)
{
    if(inited) return;
    inited = true;

    lv_style_init(&style_screen);
    lv_style_set_bg_color(&style_screen, lv_color_hex(0x0B1018));
    lv_style_set_bg_opa(&style_screen, LV_OPA_COVER);
    lv_style_set_text_color(&style_screen, lv_color_hex(0xD8E2F0));
    lv_style_set_text_font(&style_screen, ui_font_cn_20());
    lv_style_set_pad_all(&style_screen, 0);
    lv_style_set_border_width(&style_screen, 0);

    lv_style_init(&style_status_bar);
    lv_style_set_bg_color(&style_status_bar, lv_color_hex(0x101824));
    lv_style_set_bg_opa(&style_status_bar, LV_OPA_COVER);
    lv_style_set_border_width(&style_status_bar, 0);
    lv_style_set_pad_left(&style_status_bar, 18);
    lv_style_set_pad_right(&style_status_bar, 18);

    lv_style_init(&style_nav);
    lv_style_set_bg_color(&style_nav, lv_color_hex(0x111A26));
    lv_style_set_bg_opa(&style_nav, LV_OPA_COVER);
    lv_style_set_border_width(&style_nav, 0);
    lv_style_set_pad_all(&style_nav, 12);
    lv_style_set_pad_gap(&style_nav, 10);

    lv_style_init(&style_nav_btn);
    lv_style_set_bg_color(&style_nav_btn, lv_color_hex(0x172233));
    lv_style_set_bg_opa(&style_nav_btn, LV_OPA_COVER);
    lv_style_set_radius(&style_nav_btn, 8);
    lv_style_set_border_width(&style_nav_btn, 1);
    lv_style_set_border_color(&style_nav_btn, lv_color_hex(0x26364D));
    lv_style_set_text_color(&style_nav_btn, lv_color_hex(0xB9C7D9));
    lv_style_set_text_font(&style_nav_btn, ui_font_cn_20());
    lv_style_set_pad_all(&style_nav_btn, 8);

    lv_style_init(&style_nav_btn_checked);
    lv_style_set_bg_color(&style_nav_btn_checked, lv_color_hex(0x0E5F78));
    lv_style_set_bg_opa(&style_nav_btn_checked, LV_OPA_COVER);
    lv_style_set_border_color(&style_nav_btn_checked, lv_color_hex(0x26D9FF));
    lv_style_set_text_color(&style_nav_btn_checked, lv_color_hex(0xFFFFFF));

    lv_style_init(&style_content);
    lv_style_set_bg_color(&style_content, lv_color_hex(0x0B1018));
    lv_style_set_bg_opa(&style_content, LV_OPA_COVER);
    lv_style_set_border_width(&style_content, 0);
    lv_style_set_pad_all(&style_content, 14);

    lv_style_init(&style_card);
    lv_style_set_bg_color(&style_card, lv_color_hex(0x121B28));
    lv_style_set_bg_opa(&style_card, LV_OPA_COVER);
    lv_style_set_radius(&style_card, 10);
    lv_style_set_border_width(&style_card, 1);
    lv_style_set_border_color(&style_card, lv_color_hex(0x26364D));
    lv_style_set_pad_all(&style_card, 14);
    lv_style_set_text_color(&style_card, lv_color_hex(0xD8E2F0));
    lv_style_set_text_font(&style_card, ui_font_cn_20());

    lv_style_init(&style_card_title);
    lv_style_set_text_color(&style_card_title, lv_color_hex(0x26D9FF));
    lv_style_set_text_font(&style_card_title, ui_font_cn_28());

    lv_style_init(&style_text_main);
    lv_style_set_text_color(&style_text_main, lv_color_hex(0xD8E2F0));
    lv_style_set_text_font(&style_text_main, ui_font_cn_20());

    lv_style_init(&style_text_muted);
    lv_style_set_text_color(&style_text_muted, lv_color_hex(0x7F91A8));
    lv_style_set_text_font(&style_text_muted, ui_font_cn_20());

    lv_style_init(&style_btn_primary);
    lv_style_set_bg_color(&style_btn_primary, lv_color_hex(0x0E5F78));
    lv_style_set_bg_opa(&style_btn_primary, LV_OPA_COVER);
    lv_style_set_radius(&style_btn_primary, 8);
    lv_style_set_border_width(&style_btn_primary, 1);
    lv_style_set_border_color(&style_btn_primary, lv_color_hex(0x26D9FF));
    lv_style_set_text_color(&style_btn_primary, lv_color_hex(0xFFFFFF));
    lv_style_set_text_font(&style_btn_primary, ui_font_cn_20());

    lv_style_init(&style_btn_danger);
    lv_style_set_bg_color(&style_btn_danger, lv_color_hex(0x7A1E24));
    lv_style_set_bg_opa(&style_btn_danger, LV_OPA_COVER);
    lv_style_set_radius(&style_btn_danger, 8);
    lv_style_set_border_width(&style_btn_danger, 1);
    lv_style_set_border_color(&style_btn_danger, lv_color_hex(0xFF4D5A));
    lv_style_set_text_color(&style_btn_danger, lv_color_hex(0xFFFFFF));
    lv_style_set_text_font(&style_btn_danger, ui_font_cn_20());

    lv_style_init(&style_bar_main);
    lv_style_set_bg_color(&style_bar_main, lv_color_hex(0x1D2A3B));
    lv_style_set_bg_opa(&style_bar_main, LV_OPA_COVER);
    lv_style_set_radius(&style_bar_main, 6);

    lv_style_init(&style_bar_indic);
    lv_style_set_bg_color(&style_bar_indic, lv_color_hex(0x26D9FF));
    lv_style_set_bg_opa(&style_bar_indic, LV_OPA_COVER);
    lv_style_set_radius(&style_bar_indic, 6);
}

lv_style_t * ui_style_screen(void) { return &style_screen; }
lv_style_t * ui_style_status_bar(void) { return &style_status_bar; }
lv_style_t * ui_style_nav(void) { return &style_nav; }
lv_style_t * ui_style_nav_btn(void) { return &style_nav_btn; }
lv_style_t * ui_style_nav_btn_checked(void) { return &style_nav_btn_checked; }
lv_style_t * ui_style_content(void) { return &style_content; }
lv_style_t * ui_style_card(void) { return &style_card; }
lv_style_t * ui_style_card_title(void) { return &style_card_title; }
lv_style_t * ui_style_text_main(void) { return &style_text_main; }
lv_style_t * ui_style_text_muted(void) { return &style_text_muted; }
lv_style_t * ui_style_btn_primary(void) { return &style_btn_primary; }
lv_style_t * ui_style_btn_danger(void) { return &style_btn_danger; }
lv_style_t * ui_style_bar_main(void) { return &style_bar_main; }
lv_style_t * ui_style_bar_indic(void) { return &style_bar_indic; }
