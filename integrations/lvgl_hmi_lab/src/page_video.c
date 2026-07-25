#include "page_video.h"

#include "model.h"
#include "ui_theme.h"
#include "v4l2_camera.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define VIDEO_DEV "/dev/video2"
#define VIDEO_W 640
#define VIDEO_H 360
#define VIDEO_BUF_SIZE (VIDEO_W * VIDEO_H)

static lv_obj_t *video_img;
static lv_obj_t *status_label;
static lv_obj_t *status_led;
static lv_obj_t *info_label;
static lv_obj_t *fps_label;
static lv_obj_t *record_button;
static lv_obj_t *record_button_icon;
static lv_obj_t *record_button_label;
static lv_obj_t *record_status_label;
static lv_obj_t *record_led;

static lv_timer_t *video_timer;
static lv_timer_t *record_timer;

static bool camera_ready;
static bool video_running;
static recording_result_t last_command_result = RECORDING_RESULT_NONE;

static uint16_t video_rgb565[VIDEO_BUF_SIZE];
static lv_image_dsc_t video_dsc;

static uint32_t frame_count;
static uint32_t fps_last_tick;
static uint32_t fps_value;

static void set_camera_status(const char *text, lv_color_t color)
{
    if(status_label == NULL || status_led == NULL) {
        return;
    }
    lv_label_set_text(status_label, text);
    lv_obj_set_style_text_color(status_label, color, 0);
    lv_led_set_color(status_led, color);
    lv_led_on(status_led);
}

static void video_update_info(void)
{
    sensor_data_t data;
    model_get_sensor_data(&data);

    int temp_x10 = (int)(data.stm32_temp * 10.0f + 0.5f);
    lv_label_set_text_fmt(info_label,
                          "温度：%d.%d℃  光照：%d  模式：%s  报警：%s",
                          temp_x10 / 10,
                          temp_x10 % 10,
                          data.stm32_light,
                          data.stm32_mode ? "自动" : "手动",
                          data.stm32_alarm ? "触发" : "正常");
}

static void video_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    if(!video_running) {
        return;
    }
    if(!camera_ready) {
        set_camera_status("摄像头：未初始化", lv_color_hex(0xFFB84D));
        return;
    }

    printf("video: before capture\n");
    fflush(stdout);
    if(v4l2_camera_capture_rgb565(video_rgb565, VIDEO_W, VIDEO_H)) {
        printf("video: capture ok\n");
        fflush(stdout);
        frame_count++;

        /* 数据地址不变但像素已经更新，需要显式使图像对象失效。 */
        lv_obj_invalidate(video_img);
        set_camera_status("摄像头：运行中", lv_color_hex(0x47D99B));

        uint32_t now = lv_tick_get();
        if(fps_last_tick == 0u) {
            fps_last_tick = now;
        }
        if(now - fps_last_tick >= 1000u) {
            fps_value = frame_count;
            frame_count = 0u;
            fps_last_tick = now;
            lv_label_set_text_fmt(fps_label, "FPS：%d", (int)fps_value);
        }
        video_update_info();
    } else {
        char message[192];
        (void)snprintf(message,
                       sizeof(message),
                       "摄像头采集失败：%s",
                       v4l2_camera_last_error());
        set_camera_status(message, lv_color_hex(0xFF7474));
    }
}

static void set_record_button(bool danger,
                              bool enabled,
                              const char *icon,
                              const char *text)
{
    lv_obj_remove_style(record_button, ui_style_btn_primary(), 0);
    lv_obj_remove_style(record_button, ui_style_btn_danger(), 0);
    lv_obj_add_style(record_button,
                     danger ? ui_style_btn_danger()
                            : ui_style_btn_primary(),
                     0);
    if(enabled) {
        lv_obj_remove_state(record_button, LV_STATE_DISABLED);
    } else {
        lv_obj_add_state(record_button, LV_STATE_DISABLED);
    }
    lv_label_set_text(record_button_icon, icon);
    lv_label_set_text(record_button_label, text);
}

static void show_elapsed(unsigned int seconds,
                         const char *prefix,
                         unsigned int alarm_remaining)
{
    unsigned int hours = seconds / 3600u;
    unsigned int minutes = (seconds % 3600u) / 60u;
    unsigned int remaining_seconds = seconds % 60u;
    if(alarm_remaining > 0u) {
        lv_label_set_text_fmt(record_status_label,
                              "%s  %02u:%02u:%02u  报警：%us",
                              prefix,
                              hours,
                              minutes,
                              remaining_seconds,
                              alarm_remaining);
    } else {
        lv_label_set_text_fmt(record_status_label,
                              "%s  %02u:%02u:%02u",
                              prefix,
                              hours,
                              minutes,
                              remaining_seconds);
    }
}

static void record_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    recording_status_t status;
    model_get_recording_status(&status);

    bool manual = (status.active_reasons & RECORDING_REASON_MANUAL) != 0u;
    bool alarm = (status.active_reasons & RECORDING_REASON_ALARM) != 0u;
    switch(status.state) {
        case RECORDING_STATE_STARTING:
            set_record_button(false,
                              false,
                              LV_SYMBOL_VIDEO,
                              "正在启动");
            lv_label_set_text(record_status_label, "录像：正在启动");
            lv_led_off(record_led);
            break;

        case RECORDING_STATE_RECORDING:
            if(!manual && !alarm) {
                set_record_button(false,
                                  false,
                                  LV_SYMBOL_STOP,
                                  "正在保存");
                lv_label_set_text(record_status_label, "录像：正在保存");
                lv_led_on(record_led);
                break;
            }
            set_record_button(manual,
                              true,
                              manual ? LV_SYMBOL_STOP : LV_SYMBOL_VIDEO,
                              manual ? "关闭录像" : "开始录像");
            if(manual && alarm) {
                show_elapsed(status.elapsed_seconds,
                             "手动 + 报警",
                             status.alarm_seconds_remaining);
            } else if(manual) {
                show_elapsed(status.elapsed_seconds, "手动录像中", 0u);
            } else {
                show_elapsed(status.elapsed_seconds,
                             "报警录像中",
                             status.alarm_seconds_remaining);
            }
            lv_led_on(record_led);
            break;

        case RECORDING_STATE_FINALIZING:
            set_record_button(false,
                              false,
                              LV_SYMBOL_STOP,
                              "正在保存");
            lv_label_set_text(record_status_label, "录像：正在保存");
            lv_led_on(record_led);
            break;

        case RECORDING_STATE_IDLE:
        default:
            set_record_button(false,
                              true,
                              LV_SYMBOL_VIDEO,
                              "开始录像");
            lv_led_off(record_led);
            if(last_command_result != RECORDING_RESULT_NONE
               && last_command_result != RECORDING_RESULT_OK) {
                lv_label_set_text_fmt(
                    record_status_label,
                    "录像失败：%s",
                    recording_result_name(last_command_result));
            } else if(status.last_result != RECORDING_RESULT_NONE
                      && status.last_result != RECORDING_RESULT_OK) {
                lv_label_set_text_fmt(
                    record_status_label,
                    "录像失败：%s",
                    recording_result_name(status.last_result));
            } else if(status.last_result == RECORDING_RESULT_OK) {
                lv_label_set_text(record_status_label, "录像已保存");
            } else {
                lv_label_set_text(record_status_label, "录像：--");
            }
            break;
    }
}

static void record_button_cb(lv_event_t *event)
{
    (void)event;
    recording_status_t status;
    model_get_recording_status(&status);
    if((status.active_reasons & RECORDING_REASON_MANUAL) != 0u) {
        last_command_result = model_recording_stop_manual();
    } else {
        last_command_result = model_recording_start_manual();
    }
    record_timer_cb(NULL);
}

static void create_record_controls(lv_obj_t *parent)
{
    record_led = lv_led_create(parent);
    lv_led_set_color(record_led, lv_color_hex(0xFF4D5A));
    lv_obj_set_size(record_led, 18, 18);
    lv_obj_align(record_led, LV_ALIGN_BOTTOM_LEFT, 24, -18);
    lv_led_off(record_led);

    record_status_label = lv_label_create(parent);
    lv_obj_set_width(record_status_label, 520);
    lv_obj_align(record_status_label, LV_ALIGN_BOTTOM_LEFT, 52, -14);
    lv_obj_add_style(record_status_label, ui_style_text_main(), 0);
    lv_label_set_text(record_status_label, "录像：--");

    record_button = lv_button_create(parent);
    lv_obj_set_size(record_button, 180, 44);
    lv_obj_align(record_button, LV_ALIGN_BOTTOM_RIGHT, -24, -4);
    lv_obj_add_style(record_button, ui_style_btn_primary(), 0);
    lv_obj_set_flex_flow(record_button, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(record_button,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(record_button, 8, 0);
    lv_obj_add_event_cb(record_button,
                        record_button_cb,
                        LV_EVENT_CLICKED,
                        NULL);

    record_button_icon = lv_label_create(record_button);
    lv_obj_set_style_text_font(record_button_icon, ui_font_icon(), 0);
    lv_label_set_text(record_button_icon, LV_SYMBOL_VIDEO);

    record_button_label = lv_label_create(record_button);
    lv_obj_set_style_text_font(record_button_label, ui_font_cn_20(), 0);
    lv_label_set_text(record_button_label, "开始录像");

    record_timer = lv_timer_create(record_timer_cb, 500, NULL);
    record_timer_cb(record_timer);
}

void page_video_create(lv_obj_t *parent)
{
    lv_obj_set_style_bg_color(parent, lv_color_hex(0x0F172A), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);

    lv_obj_t *header = lv_obj_create(parent);
    lv_obj_set_size(header, LV_PCT(100), 52);
    lv_obj_align(header, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(header, lv_color_hex(0x151B22), 0);
    lv_obj_set_style_bg_opa(header, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(header, 0, 0);
    lv_obj_set_style_radius(header, 0, 0);
    lv_obj_set_style_pad_all(header, 0, 0);

    lv_obj_t *title = lv_label_create(header);
    lv_label_set_text(title, "视频监控");
    lv_obj_set_style_text_font(title, ui_font_cn_28(), 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0xFFFFFF), 0);
    lv_obj_align(title, LV_ALIGN_LEFT_MID, 24, 0);

    status_led = lv_led_create(header);
    lv_obj_set_size(status_led, 12, 12);
    lv_obj_align(status_led, LV_ALIGN_RIGHT_MID, -196, 0);
    lv_led_set_color(status_led, lv_color_hex(0xFFB84D));
    lv_led_on(status_led);

    status_label = lv_label_create(header);
    lv_label_set_text(status_label, "摄像头：初始化中");
    lv_obj_set_width(status_label, 176);
    lv_label_set_long_mode(status_label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(status_label, ui_font_cn_20(), 0);
    lv_obj_set_style_text_color(status_label, lv_color_hex(0xFFB84D), 0);
    lv_obj_align(status_label, LV_ALIGN_RIGHT_MID, -16, 0);

    lv_obj_t *video_panel = lv_obj_create(parent);
    lv_obj_set_size(video_panel, VIDEO_W + 20, VIDEO_H + 20);
    lv_obj_align(video_panel, LV_ALIGN_TOP_MID, 0, 56);
    lv_obj_set_style_bg_color(video_panel, lv_color_hex(0x111827), 0);
    lv_obj_set_style_border_color(video_panel, lv_color_hex(0x38BDF8), 0);
    lv_obj_set_style_border_width(video_panel, 2, 0);
    lv_obj_set_style_radius(video_panel, 8, 0);
    lv_obj_set_style_pad_all(video_panel, 10, 0);

    memset(video_rgb565, 0, sizeof(video_rgb565));
    memset(&video_dsc, 0, sizeof(video_dsc));
    video_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    video_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    video_dsc.header.w = VIDEO_W;
    video_dsc.header.h = VIDEO_H;
    video_dsc.header.stride = VIDEO_W * 2;
    video_dsc.data_size = VIDEO_W * VIDEO_H * 2;
    video_dsc.data = (const uint8_t *)video_rgb565;

    video_img = lv_image_create(video_panel);
    lv_image_set_src(video_img, &video_dsc);
    lv_obj_center(video_img);

    lv_obj_t *info_bar = lv_obj_create(parent);
    lv_obj_set_size(info_bar, LV_PCT(100), 44);
    lv_obj_align(info_bar, LV_ALIGN_BOTTOM_MID, 0, -54);
    lv_obj_set_style_bg_color(info_bar, lv_color_hex(0x151B22), 0);
    lv_obj_set_style_bg_opa(info_bar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(info_bar, 0, 0);
    lv_obj_set_style_radius(info_bar, 0, 0);
    lv_obj_set_style_pad_all(info_bar, 0, 0);

    info_label = lv_label_create(info_bar);
    lv_label_set_text(info_label,
                      "温度：--  光照：--  模式：--  报警：--");
    lv_obj_set_width(info_label, VIDEO_W - 24);
    lv_label_set_long_mode(info_label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(info_label, ui_font_cn_20(), 0);
    lv_obj_set_style_text_color(info_label, lv_color_hex(0xD8E2F0), 0);
    lv_obj_align(info_label, LV_ALIGN_LEFT_MID, 24, 0);

    fps_label = lv_label_create(info_bar);
    lv_label_set_text(fps_label, "FPS：--");
    lv_obj_set_width(fps_label, 96);
    lv_obj_set_style_text_font(fps_label, ui_font_cn_20(), 0);
    lv_obj_set_style_text_color(fps_label, lv_color_hex(0xFFFFFF), 0);
    lv_obj_align(fps_label, LV_ALIGN_RIGHT_MID, -24, 0);

    lv_obj_t *record_bar = lv_obj_create(parent);
    lv_obj_set_size(record_bar, LV_PCT(100), 54);
    lv_obj_align(record_bar, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(record_bar, lv_color_hex(0x10161D), 0);
    lv_obj_set_style_bg_opa(record_bar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(record_bar, 0, 0);
    lv_obj_set_style_radius(record_bar, 0, 0);
    lv_obj_set_style_pad_all(record_bar, 0, 0);

    create_record_controls(record_bar);

    camera_ready = v4l2_camera_is_open()
        || v4l2_camera_open(VIDEO_DEV, VIDEO_W, VIDEO_H);
    if(camera_ready) {
        set_camera_status("摄像头：已打开", lv_color_hex(0x47D99B));
    } else {
        char message[192];
        (void)snprintf(message,
                       sizeof(message),
                       "摄像头打开失败：%s",
                       v4l2_camera_last_error());
        set_camera_status(message, lv_color_hex(0xFF7474));
    }

    video_running = true;
    video_timer = lv_timer_create(video_timer_cb, 100, NULL);
}

void page_video_start(void)
{
    video_running = true;
    if(video_timer != NULL) {
        lv_timer_resume(video_timer);
    }
}

void page_video_stop(void)
{
    video_running = false;
    if(video_timer != NULL) {
        lv_timer_pause(video_timer);
    }
}

void page_video_destroy(void)
{
    video_running = false;
    if(record_timer != NULL) {
        lv_timer_delete(record_timer);
        record_timer = NULL;
    }
    if(video_timer != NULL) {
        lv_timer_delete(video_timer);
        video_timer = NULL;
    }

    recording_status_t recording_status;
    model_get_recording_status(&recording_status);
    if(recording_status.state == RECORDING_STATE_IDLE) {
        v4l2_camera_close();
    }
    camera_ready = false;

    video_img = NULL;
    status_label = NULL;
    status_led = NULL;
    info_label = NULL;
    fps_label = NULL;
    record_button = NULL;
    record_button_icon = NULL;
    record_button_label = NULL;
    record_status_label = NULL;
    record_led = NULL;

    frame_count = 0u;
    fps_last_tick = 0u;
    fps_value = 0u;

    printf("video page destroyed\n");
    fflush(stdout);
}
