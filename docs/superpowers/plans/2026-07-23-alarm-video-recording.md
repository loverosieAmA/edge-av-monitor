# Alarm Video Recording Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan inline. The user explicitly forbids creating new subagents. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 在温度报警上升沿保存 10 秒、640x360、5 FPS 的 MJPEG AVI，同时保留现有截图、LVGL 和 Web 功能。

**Architecture:** 新增独立的 `alarm_video_recorder`，由它拥有单次 FFmpeg 子进程、RGB565 帧缓冲和临时录像文件。现有 `alarm_event_service` 仍拥有事件队列和后台线程，只调用录像器并把结果追加到事件日志；摄像头文件描述符继续只由 `v4l2_camera` 拥有。

**Tech Stack:** C11、POSIX pipe/fork/exec/waitpid、V4L2 RGB565 取帧、FFmpeg MJPEG AVI、pthread、CMake。

## Global Constraints

- Motion 只作架构对照，不复制或移植任何 Motion 源码。
- 中文注释解释设计原因、线程所有权、资源生命周期和恢复路径，不逐行翻译语法。
- 本阶段只实现报警视频，不加入音频、Web 录像列表、在线播放或手动录像。
- 输出固定为 640x360、5 FPS、50 帧，播放时长 10 秒。
- 成功文件先写 `.avi.part`，FFmpeg 正常退出后才原子重命名为 `.avi`。
- 可用空间低于 100 MB 时拒绝录像；最多保留最近 20 个成功 AVI。
- 按用户要求不新增自动化测试，使用交叉编译和开发板实物现象验收。
- 不提交或删除 `stm32/edge_av_stm32/.metadata/`。

---

### Task 1: 报警短视频完整闭环

**Files:**
- Create: `integrations/lvgl_hmi_lab/src/alarm_video_recorder.h`
- Create: `integrations/lvgl_hmi_lab/src/alarm_video_recorder.c`
- Modify: `integrations/lvgl_hmi_lab/src/alarm_event_service.c`
- Modify: `integrations/lvgl_hmi_lab/CMakeLists.txt`
- Modify: `integrations/lvgl_hmi_lab/apply.sh`
- Modify: `integrations/lvgl_hmi_lab/README.md`

**Interfaces:**
- Consumes: `v4l2_camera_capture_snapshot_rgb565(const char *, int, int, uint16_t *)`。
- Produces: `alarm_video_record(...)`，同步完成单次录像并返回明确结果枚举。
- Produces: `alarm_video_result_name(...)`，将枚举转换为日志中的稳定 ASCII 名称。
- Produces: `alarm_video_prune_oldest(...)`，成功录像后把 AVI 数量收敛到固定上限。

- [ ] **Step 1: 定义录像器接口和稳定结果码**

创建 `alarm_video_recorder.h`：

```c
#ifndef ALARM_VIDEO_RECORDER_H
#define ALARM_VIDEO_RECORDER_H

#include <stddef.h>

typedef enum {
    ALARM_VIDEO_OK = 0,
    ALARM_VIDEO_INVALID_ARGUMENT,
    ALARM_VIDEO_NO_SPACE,
    ALARM_VIDEO_ALLOC_FAILED,
    ALARM_VIDEO_PIPE_FAILED,
    ALARM_VIDEO_FORK_FAILED,
    ALARM_VIDEO_FFMPEG_START_FAILED,
    ALARM_VIDEO_CAPTURE_FAILED,
    ALARM_VIDEO_WRITE_FAILED,
    ALARM_VIDEO_ENCODER_FAILED,
    ALARM_VIDEO_RENAME_FAILED
} alarm_video_result_t;

alarm_video_result_t alarm_video_record(const char *directory,
                                        const char *camera_device,
                                        int width,
                                        int height,
                                        unsigned int fps,
                                        unsigned int frame_count,
                                        const char *temporary_path,
                                        const char *final_path);
const char *alarm_video_result_name(alarm_video_result_t result);
void alarm_video_prune_oldest(const char *directory, size_t maximum_files);

#endif
```

- [ ] **Step 2: 实现磁盘保护、FFmpeg 生命周期和按帧写入**

创建 `alarm_video_recorder.c`，包含以下明确行为：

```c
#define _POSIX_C_SOURCE 200809L

/*
 * 父进程只持有管道写端；子进程把读端变成标准输入并 execlp FFmpeg。
 * 不经过 shell，文件名不会被解释成命令。父进程关闭写端后，FFmpeg
 * 收到 EOF 并写完 AVI 索引；只有 waitpid 得到退出码 0 才允许改名。
 */
execlp("ffmpeg", "ffmpeg",
       "-hide_banner", "-loglevel", "error",
       "-f", "rawvideo", "-pixel_format", "rgb565le",
       "-video_size", size_text, "-framerate", fps_text,
       "-i", "pipe:0", "-an", "-c:v", "mjpeg",
       "-q:v", "5", "-pix_fmt", "yuvj422p",
       "-f", "avi", "-y", temporary_path, (char *)NULL);
```

实现要求：

1. 使用 `statvfs(directory, ...)`，可用字节少于 `100 * 1024 * 1024` 时返回 `ALARM_VIDEO_NO_SPACE`。
2. 使用 `pthread_once` 将 `SIGPIPE` 设为忽略，使编码器提前退出时 `write()` 返回 `EPIPE`，而不是杀死整个监控进程。
3. 使用 `pipe()`、`fork()`、`dup2()` 和 `execlp()` 启动 FFmpeg，不调用 shell。
4. 父进程分配一个 `width * height * sizeof(uint16_t)` 的帧缓冲。
5. 循环 50 次：调用摄像头接口取帧；取帧函数返回后摄像头锁已经释放，再把完整帧写入管道；每帧间隔 `1000 / fps` ms。
6. 任一取帧或写入失败都关闭管道、等待子进程并保留 `.part`，返回对应错误。
7. 完成全部帧后关闭管道并 `waitpid()`；退出码 `127` 映射为 `FFMPEG_START_FAILED`，其他非零退出码映射为 `ENCODER_FAILED`。
8. 只有退出码 0 才执行 `rename(temporary_path, final_path)`。
9. `alarm_video_prune_oldest()` 反复扫描目录，按文件名找到最旧的 `alarm-*.avi` 并删除超出 20 个的部分；不处理 `.ppm` 和 `.avi.part`。

- [ ] **Step 3: 把录像结果接入报警事件日志**

修改 `alarm_event_service.c`：

```c
#define ALARM_VIDEO_FPS 5u
#define ALARM_VIDEO_FRAME_COUNT 50u
#define ALARM_VIDEO_MAX_FILES 20u
```

在 `save_event()` 中沿用同一时间戳和事件编号生成：

```text
alarm-YYYY-MM-DD_HH-MM-SS-NNNN.ppm
alarm-YYYY-MM-DD_HH-MM-SS-NNNN.avi.part
alarm-YYYY-MM-DD_HH-MM-SS-NNNN.avi
```

先保存截图，再同步调用 `alarm_video_record()`。日志行保留原字段并追加：

```text
video=alarm-...avi video_result=OK
```

失败时写入：

```text
video=NONE video_result=NO_SPACE
```

录像成功后调用 `alarm_video_prune_oldest(service.directory, 20u)`。终端打印包含最终文件名和稳定结果码。录像和文件 I/O 仍只发生在 `alarm_event_service` 后台线程，`model` 与 LVGL 主线程不等待录像。

- [ ] **Step 4: 接入构建并补充部署说明**

在 `integrations/lvgl_hmi_lab/CMakeLists.txt` 的 `lvgl_hmi_lab` 源文件中加入：

```cmake
src/alarm_video_recorder.c
```

在 `integrations/lvgl_hmi_lab/apply.sh` 的覆盖源文件列表中加入：

```sh
alarm_video_recorder.c \
alarm_video_recorder.h \
```

在 `integrations/lvgl_hmi_lab/README.md` 记录：

```sh
ffmpeg -version
ls -lh /root/edge-av-monitor/events
tail -n 3 /root/edge-av-monitor/events/events.log
```

并说明成功 AVI 可复制到电脑后使用 VLC 播放。

- [ ] **Step 5: 做不运行测试的静态与构建检查**

本机执行：

```powershell
git diff --check
git diff -- integrations/lvgl_hmi_lab
```

Ubuntu 交叉编译机执行：

```sh
cmake -S . -B build-alarm-video \
  -DCMAKE_TOOLCHAIN_FILE=toolchain-imx6ull.cmake
cmake --build build-alarm-video --target lvgl_hmi_lab --parallel
file build-alarm-video/lvgl_hmi_lab
```

预期 `file` 显示 ARM 32-bit EABI5 可执行文件；不运行 CTest。

- [ ] **Step 6: 提交单一模块检查点**

```sh
git add integrations/lvgl_hmi_lab/src/alarm_video_recorder.c \
  integrations/lvgl_hmi_lab/src/alarm_video_recorder.h \
  integrations/lvgl_hmi_lab/src/alarm_event_service.c \
  integrations/lvgl_hmi_lab/CMakeLists.txt \
  integrations/lvgl_hmi_lab/apply.sh \
  integrations/lvgl_hmi_lab/README.md \
  docs/superpowers/plans/2026-07-23-alarm-video-recording.md
git commit -m "feat: record alarm video clips"
```

- [ ] **Step 7: 开发板实物验收后停止**

运行新程序并制造一次温度报警，等待至少 12 秒：

```sh
ls -lh /root/edge-av-monitor/events
tail -n 3 /root/edge-av-monitor/events/events.log
```

预期同一编号存在 `.ppm` 和 `.avi`，日志包含 `video_result=OK`。复制 AVI 到电脑播放，并观察录像期间 LVGL 与 `http://192.168.137.2:8080/` 是否继续刷新。完成这一步后停止，不自动加入音频或 Web 录像列表。
