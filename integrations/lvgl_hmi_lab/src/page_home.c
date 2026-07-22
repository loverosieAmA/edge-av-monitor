#include "page_home.h"
#include "model.h"
#include "ui_theme.h"

#include <stdio.h>

static lv_obj_t * stm32_status_label = NULL;
static lv_obj_t * stm32_temp_label = NULL;
static lv_obj_t * stm32_light_label = NULL;
static lv_obj_t * stm32_mode_label = NULL;
static lv_obj_t * stm32_buzzer_label = NULL;
static lv_obj_t * stm32_alarm_label = NULL;
static lv_obj_t * stm32_fault_label = NULL;

static lv_obj_t * temp_label = NULL;
static lv_obj_t * hum_label = NULL;
static lv_obj_t * voltage_bar = NULL;
static lv_obj_t * cpu_arc = NULL;
static lv_obj_t * mem_bar = NULL;
static lv_obj_t * uptime_label = NULL;

static lv_obj_t * mpu_status_label = NULL;
static lv_obj_t * mpu_pitch_label = NULL;
static lv_obj_t * mpu_roll_label = NULL;
static lv_obj_t * mpu_acc_label = NULL;
static lv_obj_t * attitude_dot = NULL;

static lv_obj_t * alarm_led = NULL;
static lv_timer_t * home_timer = NULL;

static int clamp_int(int value, int min, int max)
{
    if(value < min) return min;
    if(value > max) return max;
    return value;
}

static lv_obj_t * create_card(lv_obj_t * parent, const char * title_text)
{
    lv_obj_t * card = lv_obj_create(parent);
    lv_obj_add_style(card, ui_style_card(), 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_gap(card, 8, 0);

    lv_obj_t * title = lv_label_create(card);
    lv_label_set_text(title, title_text);
    lv_obj_add_style(title, ui_style_text_muted(), 0);

    return card;
}

static lv_obj_t * create_plain_row(lv_obj_t * parent, int height)
{
    lv_obj_t * row = lv_obj_create(parent);
    lv_obj_set_size(row, LV_PCT(100), height);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_gap(row, 14, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    return row;
}

static lv_obj_t * create_attitude_frame(lv_obj_t * parent)
{
    lv_obj_t * frame = lv_obj_create(parent);
    lv_obj_set_size(frame, 260, 120);
    lv_obj_set_style_bg_color(frame, lv_color_hex(0x0B1018), 0);
    lv_obj_set_style_bg_opa(frame, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(frame, 1, 0);
    lv_obj_set_style_border_color(frame, lv_color_hex(0x26364D), 0);
    lv_obj_set_style_radius(frame, 8, 0);
    lv_obj_clear_flag(frame, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t * h_line = lv_obj_create(frame);
    lv_obj_set_size(h_line, 230, 2);
    lv_obj_set_pos(h_line, 15, 59);
    lv_obj_set_style_bg_color(h_line, lv_color_hex(0x26364D), 0);
    lv_obj_set_style_bg_opa(h_line, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(h_line, 0, 0);
    lv_obj_clear_flag(h_line, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t * v_line = lv_obj_create(frame);
    lv_obj_set_size(v_line, 2, 100);
    lv_obj_set_pos(v_line, 129, 10);
    lv_obj_set_style_bg_color(v_line, lv_color_hex(0x26364D), 0);
    lv_obj_set_style_bg_opa(v_line, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(v_line, 0, 0);
    lv_obj_clear_flag(v_line, LV_OBJ_FLAG_SCROLLABLE);

    attitude_dot = lv_obj_create(frame);
    lv_obj_set_size(attitude_dot, 18, 18);
    lv_obj_set_pos(attitude_dot, 121, 51);
    lv_obj_set_style_radius(attitude_dot, 9, 0);
    lv_obj_set_style_bg_color(attitude_dot, lv_color_hex(0x26D9FF), 0);
    lv_obj_set_style_bg_opa(attitude_dot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(attitude_dot, 2, 0);
    lv_obj_set_style_border_color(attitude_dot, lv_color_hex(0xFFFFFF), 0);
    lv_obj_clear_flag(attitude_dot, LV_OBJ_FLAG_SCROLLABLE);

    return frame;
}

static void update_attitude_ui(const sensor_data_t * data)
{
    char buf[128];

    if(data->mpu_online) {
        lv_label_set_text(mpu_status_label, "MPU6050：在线");
        lv_obj_set_style_text_color(mpu_status_label, lv_color_hex(0x35F29A), 0);

        snprintf(buf, sizeof(buf), "俯仰 Pitch：%.1f 度", data->mpu_pitch);
        lv_label_set_text(mpu_pitch_label, buf);

        snprintf(buf, sizeof(buf), "横滚 Roll：%.1f 度", data->mpu_roll);
        lv_label_set_text(mpu_roll_label, buf);

        snprintf(buf, sizeof(buf), "加速度 X %.2f  Y %.2f  Z %.2f",
                 data->mpu_ax, data->mpu_ay, data->mpu_az);
        lv_label_set_text(mpu_acc_label, buf);

        int x = 130 + (int)(data->mpu_roll * 2.0f) - 9;
        int y = 60 - (int)(data->mpu_pitch * 1.2f) - 9;

        x = clamp_int(x, 5, 237);
        y = clamp_int(y, 5, 97);

        lv_obj_set_pos(attitude_dot, x, y);
        lv_obj_set_style_bg_color(attitude_dot, lv_color_hex(0x26D9FF), 0);
    } else {
        lv_label_set_text(mpu_status_label, "MPU6050：离线");
        lv_obj_set_style_text_color(mpu_status_label, lv_color_hex(0xFF4D5A), 0);

        lv_label_set_text(mpu_pitch_label, "俯仰 Pitch：--");
        lv_label_set_text(mpu_roll_label, "横滚 Roll：--");
        lv_label_set_text(mpu_acc_label, "加速度：--");

        lv_obj_set_pos(attitude_dot, 121, 51);
        lv_obj_set_style_bg_color(attitude_dot, lv_color_hex(0xFF4D5A), 0);
    }
}

static void home_timer_cb(lv_timer_t * timer)
{
    (void)timer;

if(temp_label == NULL || hum_label == NULL || voltage_bar == NULL ||
   cpu_arc == NULL || mem_bar == NULL || uptime_label == NULL ||
   mpu_status_label == NULL || mpu_pitch_label == NULL ||
   mpu_roll_label == NULL || mpu_acc_label == NULL ||
   attitude_dot == NULL ||
   stm32_status_label == NULL || stm32_temp_label == NULL ||
   stm32_light_label == NULL || stm32_mode_label == NULL ||
   stm32_buzzer_label == NULL || stm32_alarm_label == NULL ||
   stm32_fault_label == NULL ||
   alarm_led == NULL) {
    return;
}
    sensor_data_t data;
    model_get_sensor_data(&data);

    char buf[128];

    snprintf(buf, sizeof(buf), "%.1f ℃", data.temp);
    lv_label_set_text(temp_label, buf);

    snprintf(buf, sizeof(buf), "%.1f %%", data.humidity);
    lv_label_set_text(hum_label, buf);

    lv_bar_set_value(voltage_bar, (int)data.voltage, LV_ANIM_ON);
    lv_arc_set_value(cpu_arc, (int)data.cpu_usage);
    lv_bar_set_value(mem_bar, (int)data.mem_usage, LV_ANIM_ON);

    int uptime = (int)data.uptime_sec;
    int hours = uptime / 3600;
    int minutes = (uptime % 3600) / 60;
    int seconds = uptime % 60;

    snprintf(buf, sizeof(buf), "运行时间：%02d:%02d:%02d", hours, minutes, seconds);
    lv_label_set_text(uptime_label, buf);

    update_attitude_ui(&data);

    if(data.stm32_online) {
        lv_label_set_text(stm32_status_label, "STM32：在线");
        lv_obj_set_style_text_color(
            stm32_status_label, lv_color_hex(0x35F29A), 0);
    } else {
        lv_label_set_text(stm32_status_label, "STM32：重连中");
        lv_obj_set_style_text_color(
            stm32_status_label, lv_color_hex(0xFFB84D), 0);
    }

    snprintf(buf, sizeof(buf), "外部温度：%.1f ℃", data.stm32_temp);
    lv_label_set_text(stm32_temp_label, buf);

    snprintf(buf, sizeof(buf), "光照强度：%d", data.stm32_light);
    lv_label_set_text(stm32_light_label, buf);

    snprintf(buf, sizeof(buf), "模式：%s",
             data.stm32_mode ? "自动" : "手动");
    lv_label_set_text(stm32_mode_label, buf);

    snprintf(buf, sizeof(buf), "蜂鸣器：%s",
             data.stm32_buzzer ? "开启" : "关闭");
    lv_label_set_text(stm32_buzzer_label, buf);

    if(data.stm32_alarm) {
        lv_label_set_text(stm32_alarm_label, "报警：触发");
        lv_obj_set_style_text_color(
            stm32_alarm_label, lv_color_hex(0xFF4D5A), 0);
    } else {
        lv_label_set_text(stm32_alarm_label, "报警：正常");
        lv_obj_set_style_text_color(
            stm32_alarm_label, lv_color_hex(0x35F29A), 0);
    }

    snprintf(buf, sizeof(buf), "故障：0x%04X", data.stm32_fault_flags);
    lv_label_set_text(stm32_fault_label, buf);
    lv_obj_set_style_text_color(
        stm32_fault_label,
        data.stm32_fault_flags == 0u
            ? lv_color_hex(0x35F29A)
            : lv_color_hex(0xFF4D5A),
        0);

    if(data.alarm) {
        lv_led_on(alarm_led);
    } else {
        lv_led_off(alarm_led);
    }
}

void page_home_create(lv_obj_t * parent)
{
    lv_obj_set_style_pad_all(parent, 14, 0);
    lv_obj_set_style_pad_gap(parent, 14, 0);
    lv_obj_set_flex_flow(parent, LV_FLEX_FLOW_COLUMN);

    lv_obj_t * title = lv_label_create(parent);
    lv_label_set_text(title, "设备仪表盘");
    lv_obj_add_style(title, ui_style_card_title(), 0);

    lv_obj_t * row1 = create_plain_row(parent, 135);

    lv_obj_t * temp_card = create_card(row1, "温度");
    lv_obj_set_size(temp_card, 0, LV_PCT(100));
    lv_obj_set_flex_grow(temp_card, 1);

    temp_label = lv_label_create(temp_card);
    lv_label_set_text(temp_label, "--.- ℃");
    lv_obj_set_style_text_font(temp_label, ui_font_cn_28(), 0);
    lv_obj_set_style_text_color(temp_label, lv_color_hex(0x26D9FF), 0);

    lv_obj_t * hum_card = create_card(row1, "湿度");
    lv_obj_set_size(hum_card, 0, LV_PCT(100));
    lv_obj_set_flex_grow(hum_card, 1);

    hum_label = lv_label_create(hum_card);
    lv_label_set_text(hum_label, "--.- %");
    lv_obj_set_style_text_font(hum_label, ui_font_cn_28(), 0);
    lv_obj_set_style_text_color(hum_label, lv_color_hex(0x35F29A), 0);

    lv_obj_t * volt_card = create_card(row1, "电压");
    lv_obj_set_size(volt_card, 0, LV_PCT(100));
    lv_obj_set_flex_grow(volt_card, 1);

    voltage_bar = lv_bar_create(volt_card);
    lv_obj_set_size(voltage_bar, LV_PCT(100), 28);
    lv_bar_set_range(voltage_bar, 0, 100);
    lv_obj_add_style(voltage_bar, ui_style_bar_main(), LV_PART_MAIN);
    lv_obj_add_style(voltage_bar, ui_style_bar_indic(), LV_PART_INDICATOR);

    lv_obj_t * row2 = create_plain_row(parent, 250);

    lv_obj_t * cpu_card = create_card(row2, "CPU 负载");
    lv_obj_set_size(cpu_card, 0, LV_PCT(100));
    lv_obj_set_flex_grow(cpu_card, 1);

    cpu_arc = lv_arc_create(cpu_card);
    lv_obj_set_size(cpu_arc, 185, 185);
    lv_obj_center(cpu_arc);
    lv_arc_set_range(cpu_arc, 0, 100);
    lv_arc_set_value(cpu_arc, 0);
    lv_obj_set_style_arc_color(cpu_arc, lv_color_hex(0x1D2A3B), LV_PART_MAIN);
    lv_obj_set_style_arc_color(cpu_arc, lv_color_hex(0x26D9FF), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(cpu_arc, lv_color_hex(0x26D9FF), LV_PART_KNOB);

    lv_obj_t * cpu_hint = lv_label_create(cpu_card);
    lv_label_set_text(cpu_hint, "真实数据：/proc/stat");
    lv_obj_add_style(cpu_hint, ui_style_text_muted(), 0);

    lv_obj_t * sys_card = create_card(row2, "系统与姿态");
    lv_obj_set_size(sys_card, 0, LV_PCT(100));
    lv_obj_set_flex_grow(sys_card, 1);

    lv_obj_t * mem_label = lv_label_create(sys_card);
    lv_label_set_text(mem_label, "内存占用");
    lv_obj_add_style(mem_label, ui_style_text_main(), 0);

    mem_bar = lv_bar_create(sys_card);
    lv_obj_set_size(mem_bar, LV_PCT(100), 22);
    lv_bar_set_range(mem_bar, 0, 100);
    lv_obj_add_style(mem_bar, ui_style_bar_main(), LV_PART_MAIN);
    lv_obj_add_style(mem_bar, ui_style_bar_indic(), LV_PART_INDICATOR);

    uptime_label = lv_label_create(sys_card);
    lv_label_set_text(uptime_label, "运行时间：--:--:--");
    lv_obj_add_style(uptime_label, ui_style_text_main(), 0);

    mpu_status_label = lv_label_create(sys_card);
    lv_label_set_text(mpu_status_label, "MPU6050：--");
    lv_obj_add_style(mpu_status_label, ui_style_text_main(), 0);

    create_attitude_frame(sys_card);

    mpu_pitch_label = lv_label_create(sys_card);
    lv_label_set_text(mpu_pitch_label, "俯仰 Pitch：--");
    lv_obj_add_style(mpu_pitch_label, ui_style_text_main(), 0);

    mpu_roll_label = lv_label_create(sys_card);
    lv_label_set_text(mpu_roll_label, "横滚 Roll：--");
    lv_obj_add_style(mpu_roll_label, ui_style_text_main(), 0);

    mpu_acc_label = lv_label_create(sys_card);
    lv_label_set_text(mpu_acc_label, "加速度：--");
    lv_obj_add_style(mpu_acc_label, ui_style_text_muted(), 0);

    alarm_led = lv_led_create(sys_card);
    lv_led_set_color(alarm_led, lv_palette_main(LV_PALETTE_RED));
    lv_obj_set_size(alarm_led, 28, 28);

    lv_obj_t * row3 = create_plain_row(parent, 150);

    lv_obj_t * stm32_card = create_card(row3, "STM32 实时遥测");
    lv_obj_set_size(stm32_card, LV_PCT(100), LV_PCT(100));

    lv_obj_t * telemetry_row = create_plain_row(stm32_card, 86);
    lv_obj_set_flex_flow(telemetry_row, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_gap(telemetry_row, 10, 0);

    stm32_status_label = lv_label_create(telemetry_row);
    lv_obj_set_width(stm32_status_label, 135);
    lv_label_set_text(stm32_status_label, "STM32：--");
    lv_obj_add_style(stm32_status_label, ui_style_text_main(), 0);

    stm32_temp_label = lv_label_create(telemetry_row);
    lv_obj_set_width(stm32_temp_label, 175);
    lv_label_set_text(stm32_temp_label, "外部温度：--");
    lv_obj_add_style(stm32_temp_label, ui_style_text_main(), 0);

    stm32_light_label = lv_label_create(telemetry_row);
    lv_obj_set_width(stm32_light_label, 150);
    lv_label_set_text(stm32_light_label, "光照强度：--");
    lv_obj_add_style(stm32_light_label, ui_style_text_main(), 0);

    stm32_mode_label = lv_label_create(telemetry_row);
    lv_obj_set_width(stm32_mode_label, 120);
    lv_label_set_text(stm32_mode_label, "模式：--");
    lv_obj_add_style(stm32_mode_label, ui_style_text_main(), 0);

    stm32_buzzer_label = lv_label_create(telemetry_row);
    lv_obj_set_width(stm32_buzzer_label, 135);
    lv_label_set_text(stm32_buzzer_label, "蜂鸣器：--");
    lv_obj_add_style(stm32_buzzer_label, ui_style_text_main(), 0);

    stm32_alarm_label = lv_label_create(telemetry_row);
    lv_obj_set_width(stm32_alarm_label, 120);
    lv_label_set_text(stm32_alarm_label, "报警：--");
    lv_obj_add_style(stm32_alarm_label, ui_style_text_main(), 0);

    stm32_fault_label = lv_label_create(telemetry_row);
    lv_obj_set_width(stm32_fault_label, 150);
    lv_label_set_text(stm32_fault_label, "故障：----");
    lv_obj_add_style(stm32_fault_label, ui_style_text_main(), 0);

    home_timer = lv_timer_create(home_timer_cb, 500, NULL);
    home_timer_cb(home_timer);
}

void page_home_destroy(void)
{
    if(home_timer) {
        lv_timer_delete(home_timer);
        home_timer = NULL;
    }

    stm32_status_label = NULL;
    stm32_temp_label = NULL;
    stm32_light_label = NULL;
    stm32_mode_label = NULL;
    stm32_buzzer_label = NULL;
    stm32_alarm_label = NULL;
    stm32_fault_label = NULL;

    temp_label = NULL;
    hum_label = NULL;
    voltage_bar = NULL;
    cpu_arc = NULL;
    mem_bar = NULL;
    uptime_label = NULL;

    mpu_status_label = NULL;
    mpu_pitch_label = NULL;
    mpu_roll_label = NULL;
    mpu_acc_label = NULL;
    attitude_dot = NULL;

    alarm_led = NULL;
}
