#include "page_video.h"
#include "v4l2_camera.h"
#include "model.h"

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#define VIDEO_DEV       "/dev/video2"
#define VIDEO_W         640
#define VIDEO_H         360
#define VIDEO_BUF_SIZE  (VIDEO_W * VIDEO_H)

static lv_obj_t * video_img = NULL;
static lv_obj_t * status_label = NULL;
static lv_obj_t * info_label = NULL;
static lv_obj_t * fps_label = NULL;

static lv_timer_t * video_timer = NULL;

static bool camera_ready = false;
static bool video_running = false;

static uint16_t video_rgb565[VIDEO_BUF_SIZE];
static lv_image_dsc_t video_dsc;

static uint32_t frame_count = 0;
static uint32_t fps_last_tick = 0;
static uint32_t fps_value = 0;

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

static void video_timer_cb(lv_timer_t * timer)
{
    (void)timer;

    if(!video_running) {
        return;
    }

    if(!camera_ready) {
        lv_label_set_text(status_label, "摄像头：未初始化");
        return;
    }

    printf("video: before capture\n");
    fflush(stdout);

   if(v4l2_camera_capture_rgb565(video_rgb565, VIDEO_W, VIDEO_H)) {
    printf("video: capture ok\n");
    fflush(stdout);
        frame_count++;

        /*
         * 数据指针不变，但图像内容变了，所以要让 LVGL 重绘这个对象。
         */
        lv_obj_invalidate(video_img);

        lv_label_set_text(status_label, "摄像头：运行中");

        uint32_t now = lv_tick_get();

        if(fps_last_tick == 0) {
            fps_last_tick = now;
        }

        if(now - fps_last_tick >= 1000) {
            fps_value = frame_count;
            frame_count = 0;
            fps_last_tick = now;

            lv_label_set_text_fmt(fps_label, "FPS：%d", (int)fps_value);
        }

        video_update_info();
    } else {
        lv_label_set_text_fmt(status_label,
                              "摄像头采集失败：%s",
                              v4l2_camera_last_error());
    }
}

void page_video_create(lv_obj_t * parent)
{
    lv_obj_set_style_bg_color(parent, lv_color_hex(0x0F172A), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);

    lv_obj_t * title = lv_label_create(parent);
    lv_label_set_text(title, "视频监控");
    lv_obj_align(title, LV_ALIGN_TOP_LEFT, 24, 16);

    status_label = lv_label_create(parent);
    lv_label_set_text(status_label, "摄像头：初始化中");
    lv_obj_align(status_label, LV_ALIGN_TOP_RIGHT, -24, 16);

    /*
     * 视频外框
     */
    lv_obj_t * video_panel = lv_obj_create(parent);
    lv_obj_set_size(video_panel, VIDEO_W + 20, VIDEO_H + 20);
    lv_obj_align(video_panel, LV_ALIGN_TOP_MID, 0, 60);
    lv_obj_set_style_bg_color(video_panel, lv_color_hex(0x111827), 0);
    lv_obj_set_style_border_color(video_panel, lv_color_hex(0x38BDF8), 0);
    lv_obj_set_style_border_width(video_panel, 2, 0);
    lv_obj_set_style_radius(video_panel, 8, 0);
    lv_obj_set_style_pad_all(video_panel, 10, 0);

    memset(video_rgb565, 0, sizeof(video_rgb565));
    memset(&video_dsc, 0, sizeof(video_dsc));

    /*
     * LVGL v9 图像描述符
     * RGB565 每个像素 2 字节
     */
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

    /*
     * 底部信息栏
     */
    info_label = lv_label_create(parent);
    lv_label_set_text(info_label, "温度：--  光照：--  模式：--  报警：--");
    lv_obj_align(info_label, LV_ALIGN_BOTTOM_LEFT, 24, -48);

    fps_label = lv_label_create(parent);
    lv_label_set_text(fps_label, "FPS：--");
    lv_obj_align(fps_label, LV_ALIGN_BOTTOM_RIGHT, -24, -48);

    /*
     * 打开摄像头
     */
    camera_ready = v4l2_camera_open(VIDEO_DEV, VIDEO_W, VIDEO_H);

    if(camera_ready) {
        lv_label_set_text(status_label, "摄像头：已打开");
    } else {
        lv_label_set_text_fmt(status_label,
                              "摄像头打开失败：%s",
                              v4l2_camera_last_error());
    }

    video_running = true;

    /*
     * 100ms 刷新一次，理论约 10 FPS。
     * i.MX6ULL 性能有限，先不要追求 30 FPS。
     */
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

    if(video_timer != NULL) {
        lv_timer_delete(video_timer);
        video_timer = NULL;
    }

    v4l2_camera_close();

    camera_ready = false;

    video_img = NULL;
    status_label = NULL;
    info_label = NULL;
    fps_label = NULL;

    frame_count = 0;
    fps_last_tick = 0;
    fps_value = 0;

    printf("video page destroyed\n");
    fflush(stdout);
}
