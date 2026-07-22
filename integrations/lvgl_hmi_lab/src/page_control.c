#include "page_control.h"

#include "model.h"
#include "ui_dialog.h"
#include "ui_theme.h"

#include <stdio.h>

static lv_obj_t *connection_label;
static lv_obj_t *threshold_label;
static lv_obj_t *threshold_slider;
static lv_timer_t *control_timer;

static lv_obj_t *create_control_row(lv_obj_t *parent)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_size(row, LV_PCT(100), 54);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_gap(row, 14, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    return row;
}

static lv_obj_t *create_command_button(lv_obj_t *parent,
                                        const char *text,
                                        lv_event_cb_t callback,
                                        bool danger)
{
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_set_size(button, 170, 48);
    lv_obj_add_style(
        button, danger ? ui_style_btn_danger() : ui_style_btn_primary(), 0);
    lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, NULL);

    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    return button;
}

static void show_command_result(bool queued, const char *command)
{
    if(queued) {
        /* 入队不等于硬件已经执行，最终结果只以 STM32 回传遥测为准。 */
        ui_dialog_info("命令已发送", command);
    } else {
        ui_dialog_error("发送失败", "串口服务未启动或命令队列已满。");
    }
}

static void btn_auto_cb(lv_event_t *event)
{
    (void)event;
    show_command_result(
        model_stm32_set_auto_mode(1), "等待 STM32 回传自动模式状态。");
}

static void btn_manual_cb(lv_event_t *event)
{
    (void)event;
    show_command_result(
        model_stm32_set_auto_mode(0), "等待 STM32 回传手动模式状态。");
}

static void btn_buzzer_on_cb(lv_event_t *event)
{
    (void)event;
    show_command_result(
        model_stm32_set_buzzer(1), "等待 STM32 回传蜂鸣器开启状态。");
}

static void btn_buzzer_off_cb(lv_event_t *event)
{
    (void)event;
    show_command_result(
        model_stm32_set_buzzer(0), "等待 STM32 回传蜂鸣器关闭状态。");
}

static void threshold_slider_cb(lv_event_t *event)
{
    lv_obj_t *slider = lv_event_get_target_obj(event);
    int value = lv_slider_get_value(slider);

    char text[64];
    snprintf(text, sizeof(text),
             "温度阈值：%d.%d ℃", value / 10, value % 10);
    lv_label_set_text(threshold_label, text);

    if(lv_event_get_code(event) == LV_EVENT_RELEASED) {
        show_command_result(
            model_stm32_set_temp_threshold_x10(value),
            "等待 STM32 回传新的温度阈值。");
    }
}

static void control_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    if(connection_label == NULL || threshold_label == NULL
       || threshold_slider == NULL) {
        return;
    }

    sensor_data_t data;
    model_get_sensor_data(&data);

    char status_text[128];
    if(data.stm32_online) {
        snprintf(status_text, sizeof(status_text),
                 "STM32 在线    模式：%s    蜂鸣器：%s    故障：0x%04X",
                 data.stm32_mode ? "自动" : "手动",
                 data.stm32_buzzer ? "开启" : "关闭",
                 data.stm32_fault_flags);
        lv_obj_set_style_text_color(
            connection_label, lv_color_hex(0x35F29A), 0);

        /* 用户拖动期间不反写控件，避免 500 ms 遥测刷新抢走手指的位置。 */
        if(!lv_obj_has_state(threshold_slider, LV_STATE_PRESSED)) {
            lv_slider_set_value(
                threshold_slider, data.stm32_threshold_x10, LV_ANIM_OFF);
            char threshold_text[64];
            snprintf(threshold_text, sizeof(threshold_text),
                     "温度阈值：%d.%d ℃",
                     data.stm32_threshold_x10 / 10,
                     data.stm32_threshold_x10 % 10);
            lv_label_set_text(threshold_label, threshold_text);
        }
    } else {
        snprintf(status_text, sizeof(status_text),
                 "STM32 重连中，当前控件保留末次状态");
        lv_obj_set_style_text_color(
            connection_label, lv_color_hex(0xFFB84D), 0);
    }
    lv_label_set_text(connection_label, status_text);
}

void page_control_create(lv_obj_t *parent)
{
    lv_obj_set_style_pad_all(parent, 14, 0);
    lv_obj_set_style_pad_gap(parent, 14, 0);
    lv_obj_set_flex_flow(parent, LV_FLEX_FLOW_COLUMN);

    lv_obj_t *title = lv_label_create(parent);
    lv_label_set_text(title, "STM32 设备控制");
    lv_obj_add_style(title, ui_style_card_title(), 0);

    lv_obj_t *panel = lv_obj_create(parent);
    lv_obj_set_size(panel, LV_PCT(100), 410);
    lv_obj_add_style(panel, ui_style_card(), 0);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_gap(panel, 18, 0);

    connection_label = lv_label_create(panel);
    lv_label_set_text(connection_label, "STM32 重连中");
    lv_obj_add_style(connection_label, ui_style_text_main(), 0);
    lv_obj_set_style_text_color(
        connection_label, lv_color_hex(0xFFB84D), 0);

    lv_obj_t *mode_title = lv_label_create(panel);
    lv_label_set_text(mode_title, "工作模式");
    lv_obj_add_style(mode_title, ui_style_text_muted(), 0);

    lv_obj_t *mode_row = create_control_row(panel);
    create_command_button(mode_row, "自动模式", btn_auto_cb, false);
    create_command_button(mode_row, "手动模式", btn_manual_cb, false);

    lv_obj_t *buzzer_title = lv_label_create(panel);
    lv_label_set_text(buzzer_title, "蜂鸣器");
    lv_obj_add_style(buzzer_title, ui_style_text_muted(), 0);

    lv_obj_t *buzzer_row = create_control_row(panel);
    create_command_button(buzzer_row, "开启蜂鸣器", btn_buzzer_on_cb, true);
    create_command_button(buzzer_row, "关闭蜂鸣器", btn_buzzer_off_cb, false);

    threshold_label = lv_label_create(panel);
    lv_label_set_text(threshold_label, "温度阈值：33.0 ℃");
    lv_obj_add_style(threshold_label, ui_style_text_main(), 0);

    threshold_slider = lv_slider_create(panel);
    lv_obj_set_size(threshold_slider, LV_PCT(90), 28);
    lv_slider_set_range(threshold_slider, 250, 450);
    lv_slider_set_value(threshold_slider, 330, LV_ANIM_OFF);
    lv_obj_add_style(threshold_slider, ui_style_bar_main(), LV_PART_MAIN);
    lv_obj_add_style(
        threshold_slider, ui_style_bar_indic(), LV_PART_INDICATOR);
    lv_obj_add_event_cb(
        threshold_slider,
        threshold_slider_cb,
        LV_EVENT_VALUE_CHANGED,
        NULL);
    lv_obj_add_event_cb(
        threshold_slider,
        threshold_slider_cb,
        LV_EVENT_RELEASED,
        NULL);

    control_timer = lv_timer_create(control_timer_cb, 500, NULL);
    control_timer_cb(control_timer);
}

void page_control_destroy(void)
{
    if(control_timer != NULL) {
        lv_timer_delete(control_timer);
        control_timer = NULL;
    }
    connection_label = NULL;
    threshold_label = NULL;
    threshold_slider = NULL;
}
