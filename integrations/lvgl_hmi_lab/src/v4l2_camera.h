#ifndef V4L2_CAMERA_H
#define V4L2_CAMERA_H

#include <stdbool.h>
#include <stdint.h>

bool v4l2_camera_open(const char *dev, int width, int height);
bool v4l2_camera_capture_rgb565(uint16_t *out_rgb565, int out_width, int out_height);
bool v4l2_camera_capture_snapshot_rgb565(const char *dev,
                                         int width,
                                         int height,
                                         uint16_t *out_rgb565);
bool v4l2_camera_save_snapshot_ppm(const char *dev,
                                   int width,
                                   int height,
                                   const char *path);
bool v4l2_camera_is_open(void);
void v4l2_camera_close(void);

int v4l2_camera_width(void);
int v4l2_camera_height(void);
const char *v4l2_camera_last_error(void);

#endif
