#include "page_chart.h"
#include "model.h"
#include "ui_theme.h"

#include <stdio.h>

static lv_obj_t * temp_chart = NULL;
static lv_obj_t * light_chart = NULL;

static lv_chart_series_t * ser_temp = NULL;
static lv_chart_series_t * ser_light = NULL;

static lv_timer_t * chart_timer = NULL;

static lv_obj_t * status_label = NULL;
static lv_obj_t * temp_value_label = NULL;
static lv_obj_t * light_value_label = NULL;
static lv_obj_t * alarm_value_label = NULL;

static void chart_timer_cb(lv_timer_t * timer)
{
    (void)timer;

    if(temp_chart == NULL || light_chart == NULL ||
       ser_temp == NULL || ser_light == NULL ||
       status_label == NULL || temp_value_label == NULL ||
       light_value_label == NULL || alarm_value_label == NULL) {
        return;
    }

    sensor_data_t data;
    model_get_sensor_data(&data);

    char buf[128];

    if(data.stm32_online) {
        lv_label_set_text(status_label, "STM32：在线");
        lv_obj_set_style_text_color(status_label, lv_color_hex(0x35F29A), 0);
    } else {
        lv_label_set_text(status_label, "STM32：离线");
        lv_obj_set_style_text_color(status_label, lv_color_hex(0xFF4D5A), 0);
    }

    lv_chart_set_next_value(temp_chart, ser_temp, (int)(data.stm32_temp * 10.0f));
    lv_chart_set_next_value(light_chart, ser_light, data.stm32_light);

    snprintf(buf, sizeof(buf), "外部温度：%.1f ℃", data.stm32_temp);
    lv_label_set_text(temp_value_label, buf);

    snprintf(buf, sizeof(buf), "光照 ADC：%d", data.stm32_light);
    lv_label_set_text(light_value_label, buf);

    if(data.stm32_alarm) {
        lv_label_set_text(alarm_value_label, "报警状态：触发");
        lv_obj_set_style_text_color(alarm_value_label, lv_color_hex(0xFF4D5A), 0);
    } else {
        lv_label_set_text(alarm_value_label, "报警状态：正常");
        lv_obj_set_style_text_color(alarm_value_label, lv_color_hex(0x35F29A), 0);
    }
}

static lv_obj_t * create_chart_card(lv_obj_t * parent, const char * title_text)
{
    lv_obj_t * card = lv_obj_create(parent);
    lv_obj_add_style(card, ui_style_card(), 0);
    lv_obj_set_size(card, LV_PCT(100), 190);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_gap(card, 8, 0);

    lv_obj_t * title = lv_label_create(card);
    lv_label_set_text(title, title_text);
    lv_obj_add_style(title, ui_style_text_main(), 0);

    return card;
}

void page_chart_create(lv_obj_t * parent)
{
    lv_obj_set_style_pad_all(parent, 14, 0);
    lv_obj_set_style_pad_gap(parent, 12, 0);
    lv_obj_set_flex_flow(parent, LV_FLEX_FLOW_COLUMN);

    lv_obj_t * title = lv_label_create(parent);
    lv_label_set_text(title, "STM32 外部传感器曲线");
    lv_obj_add_style(title, ui_style_card_title(), 0);

    status_label = lv_label_create(parent);
    lv_label_set_text(status_label, "STM32：--");
    lv_obj_add_style(status_label, ui_style_text_main(), 0);

    lv_obj_t * temp_card = create_chart_card(parent, "热敏温度曲线");

    temp_chart = lv_chart_create(temp_card);
    lv_obj_set_size(temp_chart, 760, 130);
    lv_chart_set_type(temp_chart, LV_CHART_TYPE_LINE);
    lv_chart_set_point_count(temp_chart, 80);
    lv_chart_set_range(temp_chart, LV_CHART_AXIS_PRIMARY_Y, 150, 500);
    lv_chart_set_update_mode(temp_chart, LV_CHART_UPDATE_MODE_SHIFT);

    lv_obj_set_style_bg_color(temp_chart, lv_color_hex(0x0B1018), 0);
    lv_obj_set_style_bg_opa(temp_chart, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(temp_chart, 1, 0);
    lv_obj_set_style_border_color(temp_chart, lv_color_hex(0x26364D), 0);
    lv_obj_set_style_radius(temp_chart, 8, 0);

    ser_temp = lv_chart_add_series(
        temp_chart,
        lv_color_hex(0xFF4D5A),
        LV_CHART_AXIS_PRIMARY_Y
    );

    lv_obj_t * light_card = create_chart_card(parent, "光敏 ADC 曲线");

    light_chart = lv_chart_create(light_card);
    lv_obj_set_size(light_chart, 760, 130);
    lv_chart_set_type(light_chart, LV_CHART_TYPE_LINE);
    lv_chart_set_point_count(light_chart, 80);
    lv_chart_set_range(light_chart, LV_CHART_AXIS_PRIMARY_Y, 0, 4095);
    lv_chart_set_update_mode(light_chart, LV_CHART_UPDATE_MODE_SHIFT);

    lv_obj_set_style_bg_color(light_chart, lv_color_hex(0x0B1018), 0);
    lv_obj_set_style_bg_opa(light_chart, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(light_chart, 1, 0);
    lv_obj_set_style_border_color(light_chart, lv_color_hex(0x26364D), 0);
    lv_obj_set_style_radius(light_chart, 8, 0);

    ser_light = lv_chart_add_series(
        light_chart,
        lv_color_hex(0x26D9FF),
        LV_CHART_AXIS_PRIMARY_Y
    );

    lv_obj_t * value_row = lv_obj_create(parent);
    lv_obj_set_size(value_row, LV_PCT(100), 40);
    lv_obj_set_style_bg_opa(value_row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(value_row, 0, 0);
    lv_obj_set_style_pad_all(value_row, 0, 0);
    lv_obj_set_style_pad_gap(value_row, 28, 0);
    lv_obj_set_flex_flow(value_row, LV_FLEX_FLOW_ROW);

    temp_value_label = lv_label_create(value_row);
    lv_label_set_text(temp_value_label, "外部温度：--");
    lv_obj_add_style(temp_value_label, ui_style_text_main(), 0);

    light_value_label = lv_label_create(value_row);
    lv_label_set_text(light_value_label, "光照 ADC：--");
    lv_obj_add_style(light_value_label, ui_style_text_main(), 0);

    alarm_value_label = lv_label_create(value_row);
    lv_label_set_text(alarm_value_label, "报警状态：--");
    lv_obj_add_style(alarm_value_label, ui_style_text_main(), 0);

    chart_timer = lv_timer_create(chart_timer_cb, 500, NULL);

    for(int i = 0; i < 10; i++) {
        chart_timer_cb(chart_timer);
    }
}

void page_chart_destroy(void)
{
    if(chart_timer) {
        lv_timer_delete(chart_timer);
        chart_timer = NULL;
    }

    temp_chart = NULL;
    light_chart = NULL;
    ser_temp = NULL;
    ser_light = NULL;
    status_label = NULL;
    temp_value_label = NULL;
    light_value_label = NULL;
    alarm_value_label = NULL;
}
