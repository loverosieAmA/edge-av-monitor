#include "lvgl/lvgl.h"

#include "hal_fb.h"
#include "app.h"
#include "model.h"

#include <stdio.h>
#include <unistd.h>
#include <time.h>

static uint32_t get_tick_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

int main(int argc, char ** argv)
{
    const char * fb_path = "/dev/fb0";
    const char * input_path = "/dev/input/event0";

    if(argc >= 2) {
        input_path = argv[1];
    }

    printf("LVGL app start\n");
    fflush(stdout);

    lv_init();
    printf("lv_init ok\n");
    fflush(stdout);

    lv_tick_set_cb(get_tick_ms);
    printf("tick ok\n");
    fflush(stdout);

    lv_display_t * disp = hal_fb_init(fb_path);
    if(disp == NULL) {
        printf("hal_fb_init failed\n");
        fflush(stdout);
        return -1;
    }

    printf("framebuffer init ok\n");
    fflush(stdout);

#if LV_USE_EVDEV
    lv_indev_t * touch = lv_evdev_create(LV_INDEV_TYPE_POINTER, input_path);
    lv_indev_set_display(touch, disp);

    printf("evdev init ok: %s\n", input_path);
    fflush(stdout);
#endif

    model_init();

    app_create();

    printf("app create ok\n");
    fflush(stdout);

    while(1) {
        lv_timer_handler();
        usleep(5000);
    }

    return 0;
}
