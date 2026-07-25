#include "page_control.h"
#include "ui_theme.h"
#include "ui_dialog.h"
#include "model.h"


#include <stdio.h>

static lv_obj_t * threshold_label = NULL;

static void btn_auto_cb(lv_event_t * e)
{
    (void)e;

    if(model_stm32_set_auto_mode(1)) {
        ui_dialog_info("控制成功", "STM32 已切换为自动报警模式。");
    } else {
        ui_dialog_error("控制失败", "串口命令发送失败。");
    }
}

static void btn_manual_cb(lv_event_t * e)
{
    (void)e;

    if(model_stm32_set_auto_mode(0)) {
        ui_dialog_info("控制成功", "STM32 已切换为手动控制模式。");
    } else {
        ui_dialog_error("控制失败", "串口命令发送失败。");
    }
}

static void btn_buzzer_on_cb(lv_event_t * e)
{
    (void)e;

    printf("UI click: buzzer on\n");
    fflush(stdout);

    if(model_stm32_set_buzzer(1)) {
        ui_dialog_info("控制成功", "蜂鸣器已打开。");
    } else {
        ui_dialog_error("控制失败", "串口命令发送失败。");
    }
}

static void btn_buzzer_off_cb(lv_event_t * e)
{
    (void)e;

    printf("UI click: buzzer off\n");
    fflush(stdout);

    if(model_stm32_set_buzzer(0)) {
        ui_dialog_info("控制成功", "蜂鸣器已关闭。");
    } else {
        ui_dialog_error("控制失败", "串口命令发送失败。");
    }
}

static void threshold_slider_cb(lv_event_t * e)
{
    lv_obj_t * slider = lv_event_get_target(e);
    int value = lv_slider_get_value(slider);   // 250 ~ 450，表示 25.0~45.0℃

    char buf[64];
    snprintf(buf, sizeof(buf), "温度阈值：%d.%d ℃", value / 10, value % 10);

    if(threshold_label) {
        lv_label_set_text(threshold_label, buf);
    }

    if(lv_event_get_code(e) == LV_EVENT_RELEASED) {
        if(model_stm32_set_temp_threshold_x10(value)) {
            ui_dialog_info("阈值已更新", buf);
        } else {
            ui_dialog_error("设置失败", "串口命令发送失败。");
        }
    }
}

static void fan_switch_event_cb(lv_event_t * e)
{
    lv_obj_t * sw = lv_event_get_target_obj(e);

    if(lv_obj_has_state(sw, LV_STATE_CHECKED)) {
        printf("Fan ON\n");
    } else {
        printf("Fan OFF\n");
    }

    fflush(stdout);
}

static void slider_event_cb(lv_event_t * e)
{
    lv_obj_t * slider = lv_event_get_target_obj(e);
    lv_obj_t * label = lv_event_get_user_data(e);

    int value = lv_slider_get_value(slider);

    char buf[64];
    snprintf(buf, sizeof(buf), "亮度：%d%%", value);
    lv_label_set_text(label, buf);
}

static void mode_event_cb(lv_event_t * e)
{
    lv_obj_t * dd = lv_event_get_target_obj(e);

    char buf[64];
    lv_dropdown_get_selected_str(dd, buf, sizeof(buf));

    printf("Mode selected: %s\n", buf);
    fflush(stdout);
}

static void alarm_btn_event_cb(lv_event_t * e)
{
    (void)e;

    printf("Alarm confirmed\n");
    fflush(stdout);

    ui_dialog_info("操作提示", "报警已确认。");
}

void page_control_create(lv_obj_t * parent)
{
    lv_obj_set_style_pad_all(parent, 14, 0);
    lv_obj_set_style_pad_gap(parent, 14, 0);
    lv_obj_set_flex_flow(parent, LV_FLEX_FLOW_COLUMN);

    lv_obj_t * title = lv_label_create(parent);
    lv_label_set_text(title, "设备控制");
    lv_obj_add_style(title, ui_style_card_title(), 0);

    lv_obj_t * panel = lv_obj_create(parent);
    lv_obj_set_size(panel, LV_PCT(100), 440);
    lv_obj_add_style(panel, ui_style_card(), 0);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_gap(panel, 22, 0);

    lv_obj_t * fan_label = lv_label_create(panel);
    lv_label_set_text(fan_label, "风扇开关");
    lv_obj_add_style(fan_label, ui_style_text_main(), 0);

    lv_obj_t * fan_sw = lv_switch_create(panel);
    lv_obj_set_size(fan_sw, 90, 45);
    lv_obj_add_event_cb(fan_sw, fan_switch_event_cb, LV_EVENT_VALUE_CHANGED, NULL);

    lv_obj_t * brightness_label = lv_label_create(panel);
    lv_label_set_text(brightness_label, "亮度：50%");
    lv_obj_add_style(brightness_label, ui_style_text_main(), 0);

    lv_obj_t * slider = lv_slider_create(panel);
    lv_obj_set_size(slider, 520, 28);
    lv_slider_set_range(slider, 0, 100);
    lv_slider_set_value(slider, 50, LV_ANIM_OFF);
    lv_obj_add_style(slider, ui_style_bar_main(), LV_PART_MAIN);
    lv_obj_add_style(slider, ui_style_bar_indic(), LV_PART_INDICATOR);
    lv_obj_add_event_cb(slider, slider_event_cb, LV_EVENT_VALUE_CHANGED, brightness_label);

    lv_obj_t * mode_label = lv_label_create(panel);
    lv_label_set_text(mode_label, "工作模式");
    lv_obj_add_style(mode_label, ui_style_text_main(), 0);

    lv_obj_t * dropdown = lv_dropdown_create(panel);
    lv_dropdown_set_options(dropdown, "自动\n手动\n节能\n调试");
    lv_obj_set_width(dropdown, 260);
    lv_obj_set_style_text_font(dropdown, ui_font_cn_20(), 0);
    lv_obj_add_event_cb(dropdown, mode_event_cb, LV_EVENT_VALUE_CHANGED, NULL);

    lv_obj_t * alarm_btn = lv_button_create(panel);
    lv_obj_set_size(alarm_btn, 220, 58);
    lv_obj_add_style(alarm_btn, ui_style_btn_danger(), 0);
    lv_obj_add_event_cb(alarm_btn, alarm_btn_event_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t * alarm_label = lv_label_create(alarm_btn);
    lv_label_set_text(alarm_label, "确认报警");
    lv_obj_center(alarm_label);
    
    lv_obj_t * stm32_card = lv_obj_create(parent);
lv_obj_set_size(stm32_card, LV_PCT(100), 230);
lv_obj_add_style(stm32_card, ui_style_card(), 0);
lv_obj_set_flex_flow(stm32_card, LV_FLEX_FLOW_COLUMN);
lv_obj_set_style_pad_gap(stm32_card, 12, 0);

lv_obj_t * stm32_title = lv_label_create(stm32_card);
lv_label_set_text(stm32_title, "STM32 反向控制");
lv_obj_add_style(stm32_title, ui_style_card_title(), 0);

lv_obj_t * row = lv_obj_create(stm32_card);
lv_obj_set_size(row, LV_PCT(100), 48);
lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
lv_obj_set_style_border_width(row, 0, 0);
lv_obj_set_style_pad_all(row, 0, 0);
lv_obj_set_style_pad_gap(row, 12, 0);
lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);

lv_obj_t * btn_auto = lv_btn_create(row);
lv_obj_set_size(btn_auto, 120, 42);
lv_obj_add_style(btn_auto, ui_style_btn_primary(), 0);
lv_obj_add_event_cb(btn_auto, btn_auto_cb, LV_EVENT_CLICKED, NULL);

lv_obj_t * label_auto = lv_label_create(btn_auto);
lv_label_set_text(label_auto, "自动模式");
lv_obj_center(label_auto);

lv_obj_t * btn_manual = lv_btn_create(row);
lv_obj_set_size(btn_manual, 120, 42);
lv_obj_add_style(btn_manual, ui_style_btn_primary(), 0);
lv_obj_add_event_cb(btn_manual, btn_manual_cb, LV_EVENT_CLICKED, NULL);

lv_obj_t * label_manual = lv_label_create(btn_manual);
lv_label_set_text(label_manual, "手动模式");
lv_obj_center(label_manual);

lv_obj_t * btn_on = lv_btn_create(row);
lv_obj_set_size(btn_on, 120, 42);
lv_obj_add_style(btn_on, ui_style_btn_danger(), 0);
lv_obj_add_event_cb(btn_on, btn_buzzer_on_cb, LV_EVENT_CLICKED, NULL);

lv_obj_t * label_on = lv_label_create(btn_on);
lv_label_set_text(label_on, "蜂鸣器开");
lv_obj_center(label_on);

lv_obj_t * btn_off = lv_btn_create(row);
lv_obj_set_size(btn_off, 120, 42);
lv_obj_add_style(btn_off, ui_style_btn_primary(), 0);
lv_obj_add_event_cb(btn_off, btn_buzzer_off_cb, LV_EVENT_CLICKED, NULL);

lv_obj_t * label_off = lv_label_create(btn_off);
lv_label_set_text(label_off, "蜂鸣器关");
lv_obj_center(label_off);

threshold_label = lv_label_create(stm32_card);
lv_label_set_text(threshold_label, "温度阈值：33.0 ℃");
lv_obj_add_style(threshold_label, ui_style_text_main(), 0);

lv_obj_t * threshold_slider = lv_slider_create(stm32_card);
lv_obj_set_size(threshold_slider, LV_PCT(90), 28);
lv_slider_set_range(threshold_slider, 250, 450);
lv_slider_set_value(threshold_slider, 330, LV_ANIM_OFF);
lv_obj_add_style(threshold_slider, ui_style_bar_main(), LV_PART_MAIN);
lv_obj_add_style(threshold_slider, ui_style_bar_indic(), LV_PART_INDICATOR);
lv_obj_add_event_cb(threshold_slider, threshold_slider_cb, LV_EVENT_VALUE_CHANGED, NULL);
lv_obj_add_event_cb(threshold_slider, threshold_slider_cb, LV_EVENT_RELEASED, NULL);
}

void page_control_destroy(void)
{
}
