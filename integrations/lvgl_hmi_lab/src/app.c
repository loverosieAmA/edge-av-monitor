#include "app.h"

#include "page_home.h"
#include "page_control.h"
#include "page_chart.h"
#include "page_setting.h"
#include "page_log.h"
#include "ui_theme.h"
#include "page_video.h"
#include "model.h"

#include <stdio.h>
#include <stdint.h>
#include <time.h>

static lv_obj_t * main_scr;
static lv_obj_t * status_bar;
static lv_obj_t * status_time_label;
static lv_obj_t * stm32_connection_label;
static lv_obj_t * body;
static lv_obj_t * nav;
static lv_obj_t * content;

static lv_obj_t * nav_btns[PAGE_COUNT];

static lv_timer_t * status_timer;
static void (*current_page_destroy)(void) = NULL;

static void status_timer_cb(lv_timer_t * timer)
{
    (void)timer;

    /* 顶部定时器始终存在，用它驱动报警上升沿检测，不依赖当前打开哪个页面。 */
    sensor_data_t background_data;
    model_get_sensor_data(&background_data);

    time_t now = time(NULL);
    struct tm * tm_info = localtime(&now);

    char buf[64];
    snprintf(buf, sizeof(buf), "%02d:%02d:%02d",
             tm_info->tm_hour,
             tm_info->tm_min,
             tm_info->tm_sec);

    lv_label_set_text(status_time_label, buf);

    if(background_data.stm32_online) {
        lv_label_set_text(stm32_connection_label, "STM32：在线");
        lv_obj_set_style_text_color(
            stm32_connection_label, lv_color_hex(0x35F29A), 0);
    } else {
        lv_label_set_text(stm32_connection_label, "STM32：重连中");
        lv_obj_set_style_text_color(
            stm32_connection_label, lv_color_hex(0xFFB84D), 0);
    }
}

static void nav_set_checked(int page_id)
{
    for(int i = 0; i < PAGE_COUNT; i++) {
        if(nav_btns[i]) {
            lv_obj_remove_style(nav_btns[i], ui_style_nav_btn_checked(), 0);
        }
    }

    if(page_id >= 0 && page_id < PAGE_COUNT && nav_btns[page_id]) {
        lv_obj_add_style(nav_btns[page_id], ui_style_nav_btn_checked(), 0);
    }
}

static void nav_btn_event_cb(lv_event_t * e)
{
    int page_id = (int)(intptr_t)lv_event_get_user_data(e);
    app_switch_page(page_id);
}

static lv_obj_t * create_nav_btn(lv_obj_t * parent, const char * icon, const char * text, int page_id)
{
    lv_obj_t * btn = lv_button_create(parent);
    lv_obj_set_size(btn, 156, 62);
    lv_obj_add_style(btn, ui_style_nav_btn(), 0);
    lv_obj_add_event_cb(btn, nav_btn_event_cb, LV_EVENT_CLICKED, (void *)(intptr_t)page_id);

    lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_left(btn, 12, 0);
    lv_obj_set_style_pad_right(btn, 8, 0);
    lv_obj_set_style_pad_top(btn, 0, 0);
    lv_obj_set_style_pad_bottom(btn, 0, 0);
    lv_obj_set_style_pad_gap(btn, 10, 0);
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t * icon_label = lv_label_create(btn);
    lv_label_set_text(icon_label, icon);
    lv_obj_set_style_text_font(icon_label, ui_font_icon(), 0);
    lv_obj_set_style_text_color(icon_label, lv_color_hex(0x26D9FF), 0);

    lv_obj_t * text_label = lv_label_create(btn);
    lv_label_set_text(text_label, text);
    lv_obj_set_style_text_font(text_label, ui_font_cn_20(), 0);
    lv_obj_set_style_text_color(text_label, lv_color_hex(0xD8E2F0), 0);

    nav_btns[page_id] = btn;

    return btn;
}

static void anim_opa_cb(void * var, int32_t v)
{
    lv_obj_set_style_opa((lv_obj_t *)var, (lv_opa_t)v, 0);
}

static void anim_x_cb(void * var, int32_t v)
{
    lv_obj_set_x((lv_obj_t *)var, v);
}

static void page_enter_anim(lv_obj_t * obj)
{
    lv_obj_set_style_opa(obj, LV_OPA_0, 0);
    lv_obj_set_x(obj, 18);

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_values(&a, LV_OPA_0, LV_OPA_COVER);
    lv_anim_set_duration(&a, 180);
    lv_anim_set_exec_cb(&a, anim_opa_cb);
    lv_anim_start(&a);

    lv_anim_t b;
    lv_anim_init(&b);
    lv_anim_set_var(&b, obj);
    lv_anim_set_values(&b, 18, 0);
    lv_anim_set_duration(&b, 180);
    lv_anim_set_exec_cb(&b, anim_x_cb);
    lv_anim_start(&b);
}

void app_create(void)
{
    ui_theme_init();

    main_scr = lv_obj_create(NULL);
    lv_screen_load(main_scr);
    lv_obj_add_style(main_scr, ui_style_screen(), 0);

    lv_obj_set_flex_flow(main_scr, LV_FLEX_FLOW_COLUMN);

    status_bar = lv_obj_create(main_scr);
    lv_obj_set_size(status_bar, LV_PCT(100), 52);
    lv_obj_add_style(status_bar, ui_style_status_bar(), 0);
    lv_obj_set_flex_flow(status_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(status_bar, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t * icon = lv_label_create(status_bar);
    lv_label_set_text(icon, LV_SYMBOL_SETTINGS);
    lv_obj_set_style_text_font(icon, ui_font_icon(), 0);
    lv_obj_set_style_text_color(icon, lv_color_hex(0x26D9FF), 0);

    lv_obj_t * title_text = lv_label_create(status_bar);
    /* 复用当前裁剪字库已有汉字，避免未收录字形在开发板上显示为方框。 */
    lv_label_set_text(title_text, "工业视频监控台");
    lv_obj_set_style_text_font(title_text, ui_font_cn_28(), 0);
    lv_obj_set_style_text_color(title_text, lv_color_hex(0xFFFFFF), 0);

    stm32_connection_label = lv_label_create(status_bar);
    lv_label_set_text(stm32_connection_label, "STM32：重连中");
    lv_obj_set_style_text_font(stm32_connection_label, ui_font_cn_20(), 0);
    lv_obj_set_style_text_color(
        stm32_connection_label, lv_color_hex(0xFFB84D), 0);

    status_time_label = lv_label_create(status_bar);
    lv_label_set_text(status_time_label, "--:--:--");
    lv_obj_set_style_text_font(status_time_label, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(status_time_label, lv_color_hex(0xD8E2F0), 0);

    body = lv_obj_create(main_scr);
    lv_obj_set_size(body, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_border_width(body, 0, 0);
    lv_obj_set_style_pad_all(body, 0, 0);
    lv_obj_set_style_bg_color(body, lv_color_hex(0x0B1018), 0);
    lv_obj_set_style_bg_opa(body, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);

    nav = lv_obj_create(body);
    lv_obj_set_size(nav, 180, LV_PCT(100));
    lv_obj_add_style(nav, ui_style_nav(), 0);
    lv_obj_set_flex_flow(nav, LV_FLEX_FLOW_COLUMN);

    create_nav_btn(nav, LV_SYMBOL_HOME, "首页", PAGE_HOME);
    create_nav_btn(nav, LV_SYMBOL_SETTINGS, "控制", PAGE_CONTROL);
    create_nav_btn(nav, LV_SYMBOL_CHARGE, "曲线", PAGE_CHART);
    create_nav_btn(nav, LV_SYMBOL_EDIT, "设置", PAGE_SETTING);
    create_nav_btn(nav, LV_SYMBOL_LIST, "日志", PAGE_LOG);
    create_nav_btn(nav, LV_SYMBOL_IMAGE, "视频", PAGE_VIDEO);

    content = lv_obj_create(body);
    lv_obj_set_size(content, LV_PCT(100), LV_PCT(100));
    lv_obj_add_style(content, ui_style_content(), 0);

    status_timer = lv_timer_create(status_timer_cb, 1000, NULL);
    status_timer_cb(status_timer);

    app_switch_page(PAGE_HOME);
}

void app_switch_page(int page_id)
{
    printf("switch page: %d\n", page_id);
    fflush(stdout);

    if(current_page_destroy) {
        current_page_destroy();
        current_page_destroy = NULL;
    }

    lv_obj_clean(content);
    nav_set_checked(page_id);

    switch(page_id) {
        case PAGE_HOME:
            page_home_create(content);
            current_page_destroy = page_home_destroy;
            break;

        case PAGE_CONTROL:
            page_control_create(content);
            current_page_destroy = page_control_destroy;
            break;

        case PAGE_CHART:
            page_chart_create(content);
            current_page_destroy = page_chart_destroy;
            break;

        case PAGE_SETTING:
            page_setting_create(content);
            current_page_destroy = page_setting_destroy;
            break;

        case PAGE_LOG:
            page_log_create(content);
            current_page_destroy = page_log_destroy;
            break;

        case PAGE_VIDEO:
            page_video_create(content);
            current_page_destroy = page_video_destroy;
            break;



        default:
            page_home_create(content);
            current_page_destroy = page_home_destroy;
            break;
    }

    page_enter_anim(content);
}
