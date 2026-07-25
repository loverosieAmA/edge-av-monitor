# Alarm Audio Recording Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan inline. The user explicitly forbids creating new subagents. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 把已经验证的 10 秒报警 AVI 升级为带摄像头麦克风声音的 MKV，并在音频失败时自动降级为无音频 MKV。

**Architecture:** `alarm_video_recorder` 把一次录像拆成可复用的单次编码尝试，首次启动 FFmpeg 时同时打开 RGB565 管道和 ALSA 麦克风；仅在编码器/管道类失败时重新执行无音频尝试。`alarm_event_service` 不参与 ALSA 操作，只记录视频和音频结果。

**Tech Stack:** C11、POSIX pipe/fork/exec/waitpid、FFmpeg 3.0、ALSA `plughw:CARD=Camera,DEV=0`、Matroska、MJPEG、PCM S16LE。

## Global Constraints

- Motion 只作架构对照，不复制或移植任何 Motion 源码。
- 中文注释解释设计原因、线程所有权、资源生命周期和恢复路径，不逐行翻译语法。
- 视频固定为 640x360、5 FPS、50 帧；音频固定为 S16LE、16000 Hz、单声道。
- 成功文件使用 `.mkv`，编码期间使用 `.mkv.part`。
- 音频正常时输出 MJPEG+PCM；音频失败时允许重新录制无音频 MJPEG MKV。
- 新 `.mkv` 与旧 `.avi` 合计最多保留最近 20 段。
- 不改变 STM32、PPM、LVGL、Web 和报警上升沿行为。
- 按用户要求不新增自动化测试，使用静态检查、Ubuntu 交叉编译和开发板实物播放验收。
- 不提交或删除 `stm32/edge_av_stm32/.metadata/`。

---

### Task 1: 带音频 MKV 与无音频降级闭环

**Files:**
- Modify: `integrations/lvgl_hmi_lab/src/alarm_video_recorder.h`
- Modify: `integrations/lvgl_hmi_lab/src/alarm_video_recorder.c`
- Modify: `integrations/lvgl_hmi_lab/src/alarm_event_service.c`
- Modify: `integrations/lvgl_hmi_lab/README.md`
- Create: `docs/superpowers/plans/2026-07-25-alarm-audio-recording.md`

**Interfaces:**
- Consumes: `v4l2_camera_capture_snapshot_rgb565(...)` 和板端 ALSA 设备 `plughw:CARD=Camera,DEV=0`。
- Produces: `alarm_recording_result_t`，分别携带 `video_result` 与 `audio_result`。
- Produces: `alarm_audio_result_name(...)`，用于稳定事件日志。
- Preserves: `alarm_video_result_name(...)` 与 `alarm_video_prune_oldest(...)`。

- [ ] **Step 1: 扩展录像结果接口**

在 `alarm_video_recorder.h` 增加：

```c
typedef enum {
    ALARM_AUDIO_OK = 0,
    ALARM_AUDIO_NOT_ATTEMPTED,
    ALARM_AUDIO_FALLBACK_NO_AUDIO,
    ALARM_AUDIO_FAILED
} alarm_audio_result_t;

typedef struct {
    alarm_video_result_t video_result;
    alarm_audio_result_t audio_result;
} alarm_recording_result_t;
```

将录像接口改为：

```c
alarm_recording_result_t alarm_video_record(const char *directory,
                                            const char *camera_device,
                                            const char *audio_device,
                                            int width,
                                            int height,
                                            unsigned int fps,
                                            unsigned int frame_count,
                                            const char *temporary_path,
                                            const char *final_path);

const char *alarm_audio_result_name(alarm_audio_result_t result);
```

- [ ] **Step 2: 把单次编码抽成可重试尝试**

在 `alarm_video_recorder.c` 中让 `start_encoder()` 接收 `audio_device` 和 `include_audio`。带音频分支执行等价参数：

```text
ffmpeg
  -f rawvideo -pixel_format rgb565le -video_size 640x360 -framerate 5
  -i pipe:0
  -f alsa -ac 1 -ar 16000 -i plughw:CARD=Camera,DEV=0
  -map 0:v:0 -map 1:a:0
  -c:v mjpeg -q:v 5 -pix_fmt yuvj422p
  -c:a pcm_s16le -shortest
  -f matroska -y alarm-....mkv.part
```

无音频分支执行：

```text
ffmpeg
  -f rawvideo -pixel_format rgb565le -video_size 640x360 -framerate 5
  -i pipe:0
  -map 0:v:0 -an
  -c:v mjpeg -q:v 5 -pix_fmt yuvj422p
  -f matroska -y alarm-....mkv.part
```

把当前分配帧缓冲、取 50 帧、写管道、关闭、`waitpid()` 和 `rename()` 的逻辑移动到：

```c
static alarm_video_result_t record_attempt(..., bool include_audio);
```

每次尝试开始前删除同名 `.part`；失败不得改名。

- [ ] **Step 3: 实现只针对编码类失败的音频降级**

外层 `alarm_video_record()` 执行：

```c
result.video_result = record_attempt(..., true);
if(result.video_result == ALARM_VIDEO_OK) {
    result.audio_result = ALARM_AUDIO_OK;
    return result;
}

if(result.video_result == ALARM_VIDEO_WRITE_FAILED
   || result.video_result == ALARM_VIDEO_ENCODER_FAILED) {
    result.video_result = record_attempt(..., false);
    result.audio_result = result.video_result == ALARM_VIDEO_OK
        ? ALARM_AUDIO_FALLBACK_NO_AUDIO
        : ALARM_AUDIO_FAILED;
}
```

磁盘不足、取帧失败、内存失败、pipe/fork/exec 失败和改名失败不进行第二次采集。补充 `alarm_audio_result_name()` 返回 `OK`、`NOT_ATTEMPTED`、`FALLBACK_NO_AUDIO`、`FAILED`。

- [ ] **Step 4: 让保留策略同时识别 AVI 和 MKV**

把只判断 `.avi` 的内部函数改为判断成功录像文件：

```c
return has_prefix(name, "alarm-")
    && (has_suffix(name, ".avi") || has_suffix(name, ".mkv"));
```

继续按时间戳文件名的字典序删除最旧文件，`.ppm` 和 `.part` 不参与计数。

- [ ] **Step 5: 接入报警服务和事件日志**

在 `alarm_event_service.c` 定义：

```c
#define ALARM_AUDIO_DEVICE "plughw:CARD=Camera,DEV=0"
```

文件名从 `.avi` 改为 `.mkv`。接收 `alarm_recording_result_t` 后记录：

```text
video=alarm-....mkv video_result=OK audio=1 audio_result=OK
```

降级成功记录：

```text
video=alarm-....mkv video_result=OK audio=0 audio_result=FALLBACK_NO_AUDIO
```

只有 `video_result == OK` 才写正式文件名并执行保留策略。终端输出同时显示 `video` 和 `audio` 结果。

- [ ] **Step 6: 更新部署和实物验收说明**

在 `integrations/lvgl_hmi_lab/README.md` 把报警录像格式更新为 MKV，并记录：

```sh
arecord -l
ls -lh /root/edge-av-monitor/events
tail -n 1 /root/edge-av-monitor/events/events.log
```

VLC 验收要求为画面约 10 秒、声音清楚、文件正常结束播放。

- [ ] **Step 7: 静态检查与 Ubuntu 交叉编译**

本机执行：

```powershell
git diff --check
git diff -- integrations/lvgl_hmi_lab
```

Ubuntu 生成新覆盖工程并编译：

```sh
./integrations/lvgl_hmi_lab/apply.sh \
  ~/imx6ull_lvgl/lvgl_hmi_lab_alarm_video_3ad0a9e \
  ~/imx6ull_lvgl/lvgl_hmi_lab_alarm_audio_<commit>

cd ~/imx6ull_lvgl/lvgl_hmi_lab_alarm_audio_<commit>
cmake -S . -B build-alarm-audio \
  -DCMAKE_TOOLCHAIN_FILE=toolchain-imx6ull.cmake
cmake --build build-alarm-audio --target lvgl_hmi_lab --parallel
file build-alarm-audio/lvgl_hmi_lab
```

预期输出为 ARM 32-bit EABI5；不运行 CTest。

- [ ] **Step 8: 提交模块检查点**

```sh
git add integrations/lvgl_hmi_lab/src/alarm_video_recorder.h \
  integrations/lvgl_hmi_lab/src/alarm_video_recorder.c \
  integrations/lvgl_hmi_lab/src/alarm_event_service.c \
  integrations/lvgl_hmi_lab/README.md \
  docs/superpowers/plans/2026-07-25-alarm-audio-recording.md
git commit -m "feat: record alarm audio in MKV"
```

- [ ] **Step 9: 开发板实物验收后停止**

运行新程序，制造一次正常到报警的上升沿并等待至少 15 秒：

```sh
ls -lh /root/edge-av-monitor/events/*-0001.*
tail -n 1 /root/edge-av-monitor/events/events.log
```

预期生成同编号 PPM 和 MKV，日志包含 `video_result=OK audio=1 audio_result=OK`。下载 MKV 到电脑使用 VLC 验证 10 秒画面和现场声音。完成后停止，不自动开始手动录像或 Web 录像列表。
