#include "v4l2_camera.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <unistd.h>

static bool save_ppm_from_rgb565(const char *path,
                                 const uint16_t *rgb565,
                                 int width,
                                 int height)
{
    FILE *fp = fopen(path, "wb");

    if(fp == NULL) {
        perror("fopen ppm failed");
        return false;
    }

    fprintf(fp, "P6\n%d %d\n255\n", width, height);

    for(int i = 0; i < width * height; i++) {
        uint16_t p = rgb565[i];

        unsigned char r = (unsigned char)((((p >> 11) & 0x1F) * 255) / 31);
        unsigned char g = (unsigned char)((((p >> 5) & 0x3F) * 255) / 63);
        unsigned char b = (unsigned char)(((p & 0x1F) * 255) / 31);

        fputc(r, fp);
        fputc(g, fp);
        fputc(b, fp);
    }

    fclose(fp);

    return true;
}

int main(int argc, char **argv)
{
    const char *dev = "/dev/video2";
    int width = 640;
    int height = 360;
    const char *out_path = "camera_test.ppm";

    if(argc >= 2) {
        dev = argv[1];
    }

    if(argc >= 4) {
        width = atoi(argv[2]);
        height = atoi(argv[3]);
    }

    if(argc >= 5) {
        out_path = argv[4];
    }

    printf("camera test start\n");
    printf("device: %s\n", dev);
    printf("size  : %dx%d\n", width, height);
    printf("output: %s\n", out_path);

    if(!v4l2_camera_open(dev, width, height)) {
        printf("camera open failed: %s\n", v4l2_camera_last_error());
        return 1;
    }

    int real_w = v4l2_camera_width();
    int real_h = v4l2_camera_height();

    printf("real size: %dx%d\n", real_w, real_h);

    uint16_t *rgb565 = malloc(real_w * real_h * sizeof(uint16_t));

    if(rgb565 == NULL) {
        printf("malloc rgb565 failed\n");
        v4l2_camera_close();
        return 1;
    }

    /*
     * 摄像头刚启动时前几帧可能曝光不稳定，
     * 所以连续采 5 帧，保存最后一帧。
     */
    for(int i = 0; i < 5; i++) {
        if(!v4l2_camera_capture_rgb565(rgb565, real_w, real_h)) {
            printf("capture frame %d failed: %s\n", i, v4l2_camera_last_error());
            free(rgb565);
            v4l2_camera_close();
            return 1;
        }

        printf("capture frame %d ok\n", i);
        usleep(50000);
    }

    if(!save_ppm_from_rgb565(out_path, rgb565, real_w, real_h)) {
        printf("save ppm failed\n");
        free(rgb565);
        v4l2_camera_close();
        return 1;
    }

    printf("save ok: %s\n", out_path);

    free(rgb565);
    v4l2_camera_close();

    printf("camera test done\n");

    return 0;
}
