#include "hal_fb.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#include <stdint.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/fb.h>

static int fb_fd = -1;
static uint8_t * fb_mem = NULL;
static struct fb_var_screeninfo vinfo;
static struct fb_fix_screeninfo finfo;
static long fb_size = 0;

static void hal_fb_flush(lv_display_t * disp, const lv_area_t * area, uint8_t * px_map)
{
    if(fb_mem == NULL) {
        lv_display_flush_ready(disp);
        return;
    }

    int32_t x1 = area->x1;
    int32_t y1 = area->y1;
    int32_t x2 = area->x2;
    int32_t y2 = area->y2;

    if(x2 < 0 || y2 < 0 || x1 >= (int32_t)vinfo.xres || y1 >= (int32_t)vinfo.yres) {
        lv_display_flush_ready(disp);
        return;
    }

    if(x1 < 0) x1 = 0;
    if(y1 < 0) y1 = 0;
    if(x2 >= (int32_t)vinfo.xres) x2 = vinfo.xres - 1;
    if(y2 >= (int32_t)vinfo.yres) y2 = vinfo.yres - 1;

    int32_t width = x2 - x1 + 1;
    int32_t height = y2 - y1 + 1;

    int bytes_per_pixel = vinfo.bits_per_pixel / 8;

    for(int32_t y = 0; y < height; y++) {
        uint8_t * src = px_map + y * width * bytes_per_pixel;

        uint8_t * dst = fb_mem
                      + (y1 + y + vinfo.yoffset) * finfo.line_length
                      + (x1 + vinfo.xoffset) * bytes_per_pixel;

        memcpy(dst, src, width * bytes_per_pixel);
    }

    lv_display_flush_ready(disp);
}

lv_display_t * hal_fb_init(const char * fb_path)
{
    fb_fd = open(fb_path, O_RDWR);
    if(fb_fd < 0) {
        perror("open framebuffer failed");
        return NULL;
    }

    if(ioctl(fb_fd, FBIOGET_FSCREENINFO, &finfo) < 0) {
        perror("FBIOGET_FSCREENINFO failed");
        close(fb_fd);
        return NULL;
    }

    if(ioctl(fb_fd, FBIOGET_VSCREENINFO, &vinfo) < 0) {
        perror("FBIOGET_VSCREENINFO failed");
        close(fb_fd);
        return NULL;
    }

    printf("fb xres=%d, yres=%d, bpp=%d, line_length=%d\n",
           vinfo.xres, vinfo.yres, vinfo.bits_per_pixel, finfo.line_length);
    fflush(stdout);

    fb_size = finfo.line_length * vinfo.yres;

    fb_mem = (uint8_t *)mmap(NULL, fb_size, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
    if(fb_mem == MAP_FAILED) {
        perror("mmap framebuffer failed");
        close(fb_fd);
        fb_mem = NULL;
        return NULL;
    }

    memset(fb_mem, 0x00, fb_size);

    lv_display_t * disp = lv_display_create(vinfo.xres, vinfo.yres);
    if(disp == NULL) {
        printf("lv_display_create failed\n");
        fflush(stdout);
        return NULL;
    }

    size_t buf_pixels = vinfo.xres * 40;
    size_t buf_size = buf_pixels * sizeof(lv_color_t);

    uint8_t * draw_buf = malloc(buf_size);
    if(draw_buf == NULL) {
        printf("malloc draw buffer failed\n");
        fflush(stdout);
        return NULL;
    }

    lv_display_set_flush_cb(disp, hal_fb_flush);
    lv_display_set_buffers(disp, draw_buf, NULL, buf_size, LV_DISPLAY_RENDER_MODE_PARTIAL);

    return disp;
}
