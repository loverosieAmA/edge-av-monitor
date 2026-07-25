#ifndef UI_THEME_H
#define UI_THEME_H

#include "lvgl/lvgl.h"

LV_FONT_DECLARE(font_cn_20);
LV_FONT_DECLARE(font_cn_28);

void ui_theme_init(void);

const lv_font_t * ui_font_cn_20(void);
const lv_font_t * ui_font_cn_28(void);
const lv_font_t * ui_font_icon(void);

lv_style_t * ui_style_screen(void);
lv_style_t * ui_style_status_bar(void);
lv_style_t * ui_style_nav(void);
lv_style_t * ui_style_nav_btn(void);
lv_style_t * ui_style_nav_btn_checked(void);
lv_style_t * ui_style_content(void);
lv_style_t * ui_style_card(void);
lv_style_t * ui_style_card_title(void);
lv_style_t * ui_style_text_main(void);
lv_style_t * ui_style_text_muted(void);
lv_style_t * ui_style_btn_primary(void);
lv_style_t * ui_style_btn_danger(void);
lv_style_t * ui_style_bar_main(void);
lv_style_t * ui_style_bar_indic(void);

#endif
