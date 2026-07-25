#include "lvgl/lvgl.h"

#include "app.h"
#include "hal_fb.h"
#include "model.h"

#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t stop_requested;

static void request_stop(int signal_number)
{
    (void)signal_number;
    stop_requested = 1;
}

static uint32_t get_tick_ms(void)
{
    struct timespec timestamp;
    clock_gettime(CLOCK_MONOTONIC, &timestamp);
    return (uint32_t)(timestamp.tv_sec * 1000
                    + timestamp.tv_nsec / 1000000);
}

int main(int argc, char **argv)
{
    (void)setenv("TZ", "Asia/Shanghai", 1);
    tzset();

    const char *framebuffer_path = "/dev/fb0";
    const char *input_path = "/dev/input/event0";
    if(argc >= 2) {
        input_path = argv[1];
    }

    (void)signal(SIGINT, request_stop);
    (void)signal(SIGTERM, request_stop);

    printf("LVGL app start\n");
    fflush(stdout);
    lv_init();
    printf("lv_init ok\n");
    fflush(stdout);

    lv_tick_set_cb(get_tick_ms);
    printf("tick ok\n");
    fflush(stdout);

    lv_display_t *display = hal_fb_init(framebuffer_path);
    if(display == NULL) {
        printf("hal_fb_init failed\n");
        fflush(stdout);
        return -1;
    }
    printf("framebuffer init ok\n");
    fflush(stdout);

#if LV_USE_EVDEV
    lv_indev_t *touch = lv_evdev_create(LV_INDEV_TYPE_POINTER, input_path);
    lv_indev_set_display(touch, display);
    printf("evdev init ok: %s\n", input_path);
    fflush(stdout);
#endif

    model_init();
    app_create();
    printf("app create ok\n");
    fflush(stdout);

    while(!stop_requested) {
        lv_timer_handler();
        usleep(5000);
    }

    printf("shutdown requested\n");
    fflush(stdout);
    model_shutdown();
    return 0;
}
