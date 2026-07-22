#include "v4l2_camera.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdint.h>
#include <pthread.h>

#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/select.h>

#include <linux/videodev2.h>

typedef struct {
    void *start;
    size_t length;
} camera_buffer_t;

static int cam_fd = -1;
static camera_buffer_t *cam_buffers = NULL;
static unsigned int cam_buffer_count = 0;

static int cam_width = 0;
static int cam_height = 0;

static char last_error[256];
static pthread_mutex_t camera_lock = PTHREAD_MUTEX_INITIALIZER;

static void camera_close_unlocked(void);

static void set_error(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    vsnprintf(last_error, sizeof(last_error), fmt, args);
    va_end(args);
}

const char *v4l2_camera_last_error(void)
{
    return last_error;
}

int v4l2_camera_width(void)
{
    return cam_width;
}

int v4l2_camera_height(void)
{
    return cam_height;
}

static int xioctl(int fd, unsigned long request, void *arg)
{
    int r;

    do {
        r = ioctl(fd, request, arg);
    } while(r == -1 && errno == EINTR);

    return r;
}

static int clamp_u8(int v)
{
    if(v < 0) {
        return 0;
    }

    if(v > 255) {
        return 255;
    }

    return v;
}

static uint16_t rgb_to_rgb565(int r, int g, int b)
{
    r = clamp_u8(r);
    g = clamp_u8(g);
    b = clamp_u8(b);

    return (uint16_t)(((r & 0xF8) << 8) |
                      ((g & 0xFC) << 3) |
                      ((b & 0xF8) >> 3));
}

static void yuv_to_rgb(int y, int u, int v, int *r, int *g, int *b)
{
    int c = y - 16;
    int d = u - 128;
    int e = v - 128;

    if(c < 0) {
        c = 0;
    }

    *r = (298 * c + 409 * e + 128) >> 8;
    *g = (298 * c - 100 * d - 208 * e + 128) >> 8;
    *b = (298 * c + 516 * d + 128) >> 8;

    *r = clamp_u8(*r);
    *g = clamp_u8(*g);
    *b = clamp_u8(*b);
}

static void yuyv_to_rgb565(const unsigned char *src, uint16_t *dst, int width, int height)
{
    int pixel_count = width * height;
    int dst_index = 0;

    for(int i = 0; i < pixel_count * 2; i += 4) {
        int y0 = src[i + 0];
        int u  = src[i + 1];
        int y1 = src[i + 2];
        int v  = src[i + 3];

        int r, g, b;

        yuv_to_rgb(y0, u, v, &r, &g, &b);
        dst[dst_index++] = rgb_to_rgb565(r, g, b);

        yuv_to_rgb(y1, u, v, &r, &g, &b);
        dst[dst_index++] = rgb_to_rgb565(r, g, b);
    }
}

static bool camera_open_unlocked(const char *dev, int width, int height)
{
    struct v4l2_capability cap;
    struct v4l2_format fmt;
    struct v4l2_requestbuffers req;

    if(dev == NULL) {
        set_error("camera dev is NULL");
        return false;
    }

    camera_close_unlocked();

    cam_fd = open(dev, O_RDWR);

    if(cam_fd < 0) {
        set_error("open %s failed: %s", dev, strerror(errno));
        return false;
    }

    memset(&cap, 0, sizeof(cap));

    if(xioctl(cam_fd, VIDIOC_QUERYCAP, &cap) < 0) {
        set_error("VIDIOC_QUERYCAP failed: %s", strerror(errno));
        camera_close_unlocked();
        return false;
    }

    if(!(cap.capabilities & V4L2_CAP_VIDEO_CAPTURE)) {
        set_error("%s is not a video capture device", dev);
        camera_close_unlocked();
        return false;
    }

    if(!(cap.capabilities & V4L2_CAP_STREAMING)) {
        set_error("%s does not support streaming I/O", dev);
        camera_close_unlocked();
        return false;
    }

    memset(&fmt, 0, sizeof(fmt));
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    fmt.fmt.pix.width = width;
    fmt.fmt.pix.height = height;
    fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_YUYV;
    fmt.fmt.pix.field = V4L2_FIELD_NONE;

    if(xioctl(cam_fd, VIDIOC_S_FMT, &fmt) < 0) {
        set_error("VIDIOC_S_FMT failed: %s", strerror(errno));
        camera_close_unlocked();
        return false;
    }

    if(fmt.fmt.pix.pixelformat != V4L2_PIX_FMT_YUYV) {
        set_error("camera does not accept YUYV format");
        camera_close_unlocked();
        return false;
    }

    cam_width = fmt.fmt.pix.width;
    cam_height = fmt.fmt.pix.height;

    memset(&req, 0, sizeof(req));
    req.count = 4;
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    req.memory = V4L2_MEMORY_MMAP;

    if(xioctl(cam_fd, VIDIOC_REQBUFS, &req) < 0) {
        set_error("VIDIOC_REQBUFS failed: %s", strerror(errno));
        camera_close_unlocked();
        return false;
    }

    if(req.count < 2) {
        set_error("insufficient buffer memory");
        camera_close_unlocked();
        return false;
    }

    cam_buffers = calloc(req.count, sizeof(camera_buffer_t));

    if(cam_buffers == NULL) {
        set_error("calloc camera buffers failed");
        camera_close_unlocked();
        return false;
    }

    cam_buffer_count = req.count;

    for(unsigned int i = 0; i < cam_buffer_count; i++) {
        struct v4l2_buffer buf;

        memset(&buf, 0, sizeof(buf));
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = i;

        if(xioctl(cam_fd, VIDIOC_QUERYBUF, &buf) < 0) {
            set_error("VIDIOC_QUERYBUF failed: %s", strerror(errno));
            camera_close_unlocked();
            return false;
        }

        cam_buffers[i].length = buf.length;
        cam_buffers[i].start = mmap(NULL,
                                    buf.length,
                                    PROT_READ | PROT_WRITE,
                                    MAP_SHARED,
                                    cam_fd,
                                    buf.m.offset);

        if(cam_buffers[i].start == MAP_FAILED) {
            set_error("mmap failed: %s", strerror(errno));
            cam_buffers[i].start = NULL;
            camera_close_unlocked();
            return false;
        }
    }

    for(unsigned int i = 0; i < cam_buffer_count; i++) {
        struct v4l2_buffer buf;

        memset(&buf, 0, sizeof(buf));
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = i;

        if(xioctl(cam_fd, VIDIOC_QBUF, &buf) < 0) {
            set_error("VIDIOC_QBUF failed: %s", strerror(errno));
            camera_close_unlocked();
            return false;
        }
    }

    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;

    if(xioctl(cam_fd, VIDIOC_STREAMON, &type) < 0) {
        set_error("VIDIOC_STREAMON failed: %s", strerror(errno));
        camera_close_unlocked();
        return false;
    }

    printf("camera open ok: %s %dx%d YUYV\n", dev, cam_width, cam_height);
    fflush(stdout);

    return true;
}

static bool camera_capture_rgb565_unlocked(uint16_t *out_rgb565,
                                           int out_width,
                                           int out_height)
{
    if(cam_fd < 0 || out_rgb565 == NULL) {
        set_error("camera not opened");
        return false;
    }

    if(out_width != cam_width || out_height != cam_height) {
        set_error("output buffer size mismatch");
        return false;
    }

    fd_set fds;
    struct timeval tv;

    FD_ZERO(&fds);
    FD_SET(cam_fd, &fds);

    tv.tv_sec = 2;
    tv.tv_usec = 0;

    int r = select(cam_fd + 1, &fds, NULL, NULL, &tv);

    if(r < 0) {
        set_error("select failed: %s", strerror(errno));
        return false;
    }

    if(r == 0) {
        set_error("camera capture timeout");
        return false;
    }

    struct v4l2_buffer buf;

    memset(&buf, 0, sizeof(buf));
    buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    buf.memory = V4L2_MEMORY_MMAP;

    if(xioctl(cam_fd, VIDIOC_DQBUF, &buf) < 0) {
        set_error("VIDIOC_DQBUF failed: %s", strerror(errno));
        return false;
    }

    if(buf.index >= cam_buffer_count) {
        set_error("bad buffer index");
        return false;
    }

    yuyv_to_rgb565((const unsigned char *)cam_buffers[buf.index].start,
                   out_rgb565,
                   cam_width,
                   cam_height);

    if(xioctl(cam_fd, VIDIOC_QBUF, &buf) < 0) {
        set_error("VIDIOC_QBUF requeue failed: %s", strerror(errno));
        return false;
    }

    return true;
}

static void camera_close_unlocked(void)
{
    if(cam_fd >= 0) {
        enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        xioctl(cam_fd, VIDIOC_STREAMOFF, &type);
    }

    if(cam_buffers != NULL) {
        for(unsigned int i = 0; i < cam_buffer_count; i++) {
            if(cam_buffers[i].start != NULL) {
                munmap(cam_buffers[i].start, cam_buffers[i].length);
            }
        }

        free(cam_buffers);
        cam_buffers = NULL;
    }

    cam_buffer_count = 0;

    if(cam_fd >= 0) {
        close(cam_fd);
        cam_fd = -1;
    }

    cam_width = 0;
    cam_height = 0;
}

bool v4l2_camera_open(const char *dev, int width, int height)
{
    pthread_mutex_lock(&camera_lock);
    bool opened = camera_open_unlocked(dev, width, height);
    pthread_mutex_unlock(&camera_lock);
    return opened;
}

bool v4l2_camera_capture_rgb565(uint16_t *out_rgb565,
                                int out_width,
                                int out_height)
{
    pthread_mutex_lock(&camera_lock);
    bool captured = camera_capture_rgb565_unlocked(
        out_rgb565, out_width, out_height);
    pthread_mutex_unlock(&camera_lock);
    return captured;
}

bool v4l2_camera_is_open(void)
{
    pthread_mutex_lock(&camera_lock);
    bool opened = cam_fd >= 0;
    pthread_mutex_unlock(&camera_lock);
    return opened;
}

static bool write_rgb565_ppm(const char *path,
                             const uint16_t *pixels,
                             int width,
                             int height)
{
    FILE *file = fopen(path, "wb");
    if(file == NULL) {
        set_error("open snapshot %s failed: %s", path, strerror(errno));
        return false;
    }

    if(fprintf(file, "P6\n%d %d\n255\n", width, height) < 0) {
        set_error("write snapshot header failed: %s", strerror(errno));
        fclose(file);
        return false;
    }

    size_t row_size = (size_t)width * 3u;
    unsigned char *row = malloc(row_size);
    if(row == NULL) {
        set_error("allocate snapshot row failed");
        fclose(file);
        return false;
    }

    bool ok = true;
    for(int y = 0; y < height; ++y) {
        for(int x = 0; x < width; ++x) {
            uint16_t pixel = pixels[(size_t)y * (size_t)width + (size_t)x];
            row[(size_t)x * 3u] =
                (unsigned char)(((pixel >> 11) & 0x1Fu) * 255u / 31u);
            row[(size_t)x * 3u + 1u] =
                (unsigned char)(((pixel >> 5) & 0x3Fu) * 255u / 63u);
            row[(size_t)x * 3u + 2u] =
                (unsigned char)((pixel & 0x1Fu) * 255u / 31u);
        }
        if(fwrite(row, row_size, 1u, file) != 1u) {
            set_error("write snapshot pixels failed: %s", strerror(errno));
            ok = false;
            break;
        }
    }
    free(row);

    if(fclose(file) != 0 && ok) {
        set_error("close snapshot failed: %s", strerror(errno));
        ok = false;
    }
    return ok;
}

bool v4l2_camera_capture_snapshot_rgb565(const char *dev,
                                         int width,
                                         int height,
                                         uint16_t *out_rgb565)
{
    if(dev == NULL || out_rgb565 == NULL || width <= 0 || height <= 0) {
        set_error("invalid snapshot arguments");
        return false;
    }

    pthread_mutex_lock(&camera_lock);
    bool opened_here = cam_fd < 0;
    bool ok = true;
    if(opened_here && !camera_open_unlocked(dev, width, height)) {
        ok = false;
    }
    if(ok) {
        ok = camera_capture_rgb565_unlocked(out_rgb565, width, height);
    }
    if(opened_here) {
        camera_close_unlocked();
    }
    pthread_mutex_unlock(&camera_lock);
    return ok;
}

bool v4l2_camera_save_snapshot_ppm(const char *dev,
                                   int width,
                                   int height,
                                   const char *path)
{
    if(path == NULL || width <= 0 || height <= 0) {
        set_error("invalid snapshot arguments");
        return false;
    }

    size_t pixel_count = (size_t)width * (size_t)height;
    uint16_t *pixels = malloc(pixel_count * sizeof(*pixels));
    if(pixels == NULL) {
        set_error("allocate snapshot buffer failed");
        return false;
    }

    /* 取帧后立即释放设备锁，较慢的磁盘写入不会暂停视频页刷新。 */
    bool ok = v4l2_camera_capture_snapshot_rgb565(
        dev, width, height, pixels);
    if(ok) {
        ok = write_rgb565_ppm(path, pixels, width, height);
    }
    free(pixels);
    return ok;
}

void v4l2_camera_close(void)
{
    pthread_mutex_lock(&camera_lock);
    camera_close_unlocked();
    pthread_mutex_unlock(&camera_lock);
}
