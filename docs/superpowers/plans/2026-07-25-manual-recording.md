# Manual Audio/Video Recording Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan inline. The user explicitly forbids creating subagents. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 在 LVGL 视频页增加带音频手动录像，并用一个后台录像状态机合并手动与报警原因，生成可正常收尾的单一 MKV。

**Architecture:** 新增 `recording_service` 作为唯一录像会话所有者，工作线程通过通用 `recording_encoder` 驱动 FFmpeg；LVGL 和报警服务只提交原因并读取快照。手动原因、10 秒报警期限和 600 秒手动期限在同一状态机中合并，成功文件经过 `.mkv.part` 原子改名后写入统一事件日志。

**Tech Stack:** C11、pthread、POSIX pipe/fork/exec/waitpid、V4L2、FFmpeg 3.0、ALSA `plughw:CARD=Camera,DEV=0`、LVGL 9、Matroska、MJPEG、PCM S16LE。

## Global Constraints

- Motion 只作架构对照，不复制、移植或链接 Motion 源码。
- 不创建子代理。
- 中文注释解释线程所有权、资源生命周期、状态约束和恢复路径，不逐行翻译语法。
- 视频固定为 640x360 RGB565、5 FPS；音频固定为 S16LE、16000 Hz、单声道。
- 手动录像从同一会话首次加入手动原因起最多 600 秒；报警原因从上升沿起保留 10 秒。
- 手动与报警原因共用同一个 FFmpeg 会话，不允许并行打开摄像头麦克风。
- 成功文件使用 `.mkv`，编码期间使用 `.mkv.part`；失败临时文件必须删除。
- 手动 MKV、报警 MKV 和历史报警 AVI 合计最多保留最近 20 段。
- 可用空间低于 100 MB 时拒绝开始新会话。
- 不改变 STM32 协议、蜂鸣器、PPM 截图、LVGL/Web 预览和报警上升沿判断。
- 本模块不加入 Web 录像控制、Web 录像列表、浏览器播放或 GStreamer。
- 按用户要求不新增或运行 CTest；使用静态检查、Ubuntu 交叉编译和开发板实物现象验收。
- 不提交、删除或修改 `stm32/edge_av_stm32/.metadata/`。
- 不把未跟踪的工作树根目录 `progress.md` 加入功能提交。

## File Structure

- Create `integrations/lvgl_hmi_lab/src/event_log.h`: 提供线程安全的单行追加接口。
- Create `integrations/lvgl_hmi_lab/src/event_log.c`: 串行化报警线程与录像线程对 `events.log` 的写入。
- Create `integrations/lvgl_hmi_lab/src/recording_encoder.h`: 定义一次 FFmpeg 编码尝试的配置、继续回调和结果。
- Create `integrations/lvgl_hmi_lab/src/recording_encoder.c`: 管理 pipe/fork/exec、逐帧写入、`waitpid()`、失败清理和原子改名。
- Create `integrations/lvgl_hmi_lab/src/recording_service.h`: 定义手动/报警请求、状态快照、完成结果和名称接口。
- Create `integrations/lvgl_hmi_lab/src/recording_service.c`: 拥有后台线程、原因状态机、文件名、空间保护、音频降级、保留策略和录像结果日志。
- Modify `integrations/lvgl_hmi_lab/src/alarm_event_service.c`: 保留截图与报警字段，改为向统一服务提交报警原因。
- Modify `integrations/lvgl_hmi_lab/src/alarm_event_service.h`: 继续导出事件目录和报警投递接口，不暴露录像内部状态。
- Delete `integrations/lvgl_hmi_lab/src/alarm_video_recorder.c`: 功能迁移到通用编码器与录像服务。
- Delete `integrations/lvgl_hmi_lab/src/alarm_video_recorder.h`: 移除报警专用录像接口。
- Create `integrations/lvgl_hmi_lab/src/page_video.c`: 以原视频页为基线加入录像按钮、状态和计时。
- Create `integrations/lvgl_hmi_lab/src/page_video.h`: 保留现有页面生命周期接口。
- Modify `integrations/lvgl_hmi_lab/src/model.c`: 初始化/关闭录像服务并向报警服务提供可用依赖。
- Modify `integrations/lvgl_hmi_lab/src/model.h`: 导出手动录像请求与状态快照包装接口。
- Create `integrations/lvgl_hmi_lab/main.c`: 保留原 LVGL 启动逻辑，加入 SIGINT/SIGTERM 安全退出和 `model_shutdown()`。
- Modify `integrations/lvgl_hmi_lab/CMakeLists.txt`: 编译新服务并移除报警专用录像器。
- Modify `integrations/lvgl_hmi_lab/apply.sh`: 覆盖 `main.c`、视频页和新服务源码。
- Modify `integrations/lvgl_hmi_lab/README.md`: 记录手动录像、报警合并、部署和验收命令。

---

### Task 1: 通用编码器与统一录像服务

**Files:**
- Create: `integrations/lvgl_hmi_lab/src/event_log.h`
- Create: `integrations/lvgl_hmi_lab/src/event_log.c`
- Create: `integrations/lvgl_hmi_lab/src/recording_encoder.h`
- Create: `integrations/lvgl_hmi_lab/src/recording_encoder.c`
- Create: `integrations/lvgl_hmi_lab/src/recording_service.h`
- Create: `integrations/lvgl_hmi_lab/src/recording_service.c`
- Modify: `integrations/lvgl_hmi_lab/CMakeLists.txt`

**Interfaces:**
- Consumes: `v4l2_camera_capture_snapshot_rgb565(const char *, int, int, uint16_t *)`。
- Produces: `recording_encoder_run(...)`，在调用线程中完成一次带音频或无音频编码尝试。
- Produces: `recording_service_start_manual()`、`recording_service_stop_manual()`、`recording_service_trigger_alarm(...)`。
- Produces: `recording_service_get_status(...)` 和 `recording_service_wait_for_session(...)`，只复制固定大小结构。
- Produces: `event_log_append_line(...)`，供 Task 2 的报警服务复用。

- [ ] **Step 1: 定义线程安全日志接口**

`event_log.h` 使用以下完整接口：

```c
#ifndef EVENT_LOG_H
#define EVENT_LOG_H

#include <stdbool.h>

bool event_log_append_line(const char *path, const char *line);

#endif
```

`event_log.c` 使用进程内静态 `pthread_mutex_t` 保护 `fopen(path, "a")`、`fputs(line)`、`fputc('\n')` 和 `fclose()` 的完整序列。参数为空、打开失败、任一写入失败或关闭失败均返回 `false`；输入 `line` 不允许自带换行，保证每次调用只产生一条完整记录。

- [ ] **Step 2: 定义通用编码器接口**

`recording_encoder.h` 定义：

```c
#ifndef RECORDING_ENCODER_H
#define RECORDING_ENCODER_H

#include <stdbool.h>

typedef enum {
    RECORDING_ENCODER_OK = 0,
    RECORDING_ENCODER_INVALID_ARGUMENT,
    RECORDING_ENCODER_ALLOC_FAILED,
    RECORDING_ENCODER_PIPE_FAILED,
    RECORDING_ENCODER_FORK_FAILED,
    RECORDING_ENCODER_FFMPEG_START_FAILED,
    RECORDING_ENCODER_CAPTURE_FAILED,
    RECORDING_ENCODER_WRITE_FAILED,
    RECORDING_ENCODER_PROCESS_FAILED,
    RECORDING_ENCODER_RENAME_FAILED
} recording_encoder_result_t;

typedef bool (*recording_encoder_continue_fn)(void *context);

typedef struct {
    const char *camera_device;
    const char *audio_device;
    int width;
    int height;
    unsigned int fps;
    const char *temporary_path;
    const char *final_path;
    bool include_audio;
    recording_encoder_continue_fn should_continue;
    void *continue_context;
} recording_encoder_config_t;

recording_encoder_result_t recording_encoder_run(
    const recording_encoder_config_t *config);

#endif
```

- [ ] **Step 3: 实现一次动态时长编码尝试**

从现有 `alarm_video_recorder.c` 提取已经验收的 `SIGPIPE`、`write_all()`、`fork()`、文件描述符关闭和 `waitpid()` 逻辑。`recording_encoder_run()` 必须按以下顺序执行：

```text
校验 width/height/fps/路径/回调与乘法溢出
删除旧 temporary_path
分配 width * height * sizeof(uint16_t) 帧缓冲
启动 FFmpeg 子进程
while should_continue(context):
    v4l2_camera_capture_snapshot_rgb565(...)
    write_all(ffmpeg_stdin, frame, frame_bytes)
    按 1/fps 使用 nanosleep 节流
关闭 ffmpeg_stdin
waitpid(child)
退出码为 0时 rename(temporary_path, final_path)
失败时 unlink(temporary_path)
释放帧缓冲并返回精确结果
```

带音频子进程执行与下列参数等价的 `execlp()`：

```text
ffmpeg -hide_banner -loglevel error
  -f rawvideo -pixel_format rgb565le -video_size 640x360 -framerate 5
  -i pipe:0
  -f alsa -ac 1 -ar 16000 -i plughw:CARD=Camera,DEV=0
  -map 0:v:0 -map 1:a:0
  -c:v mjpeg -q:v 5 -pix_fmt yuvj422p
  -c:a pcm_s16le -shortest
  -f matroska -y config->temporary_path
```

无音频分支必须显式使用 `-map 0:v:0 -an`。子进程 `exec` 失败以退出码 127 区分为 `RECORDING_ENCODER_FFMPEG_START_FAILED`。

- [ ] **Step 4: 定义统一服务公共类型与接口**

`recording_service.h` 定义下列稳定接口；文件名数组由服务复制，调用方不得持有内部指针：

```c
#ifndef RECORDING_SERVICE_H
#define RECORDING_SERVICE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RECORDING_FILENAME_CAPACITY 128u

typedef enum {
    RECORDING_STATE_IDLE = 0,
    RECORDING_STATE_STARTING,
    RECORDING_STATE_RECORDING,
    RECORDING_STATE_FINALIZING
} recording_state_t;

typedef enum {
    RECORDING_RESULT_NONE = 0,
    RECORDING_RESULT_OK,
    RECORDING_RESULT_INVALID_ARGUMENT,
    RECORDING_RESULT_NOT_RUNNING,
    RECORDING_RESULT_NOT_ACTIVE,
    RECORDING_RESULT_BUSY,
    RECORDING_RESULT_SHUTTING_DOWN,
    RECORDING_RESULT_NO_SPACE,
    RECORDING_RESULT_ALLOC_FAILED,
    RECORDING_RESULT_PIPE_FAILED,
    RECORDING_RESULT_FORK_FAILED,
    RECORDING_RESULT_FFMPEG_START_FAILED,
    RECORDING_RESULT_CAPTURE_FAILED,
    RECORDING_RESULT_WRITE_FAILED,
    RECORDING_RESULT_ENCODER_FAILED,
    RECORDING_RESULT_RENAME_FAILED,
    RECORDING_RESULT_LOG_FAILED
} recording_result_t;

typedef enum {
    RECORDING_AUDIO_NOT_ATTEMPTED = 0,
    RECORDING_AUDIO_OK,
    RECORDING_AUDIO_FALLBACK_NO_AUDIO,
    RECORDING_AUDIO_FAILED
} recording_audio_result_t;

enum {
    RECORDING_REASON_NONE = 0u,
    RECORDING_REASON_MANUAL = 1u,
    RECORDING_REASON_ALARM = 2u
};

typedef struct {
    recording_state_t state;
    unsigned int active_reasons;
    unsigned int reason_history;
    unsigned int elapsed_seconds;
    unsigned int alarm_seconds_remaining;
    uint64_t session_id;
    char filename[RECORDING_FILENAME_CAPACITY];
    recording_result_t last_result;
    recording_audio_result_t last_audio_result;
} recording_status_t;

typedef struct {
    recording_result_t result;
    bool joined_existing;
    uint64_t session_id;
    char filename[RECORDING_FILENAME_CAPACITY];
} recording_alarm_request_t;

typedef struct {
    uint64_t session_id;
    unsigned int reason_history;
    unsigned int duration_seconds;
    char filename[RECORDING_FILENAME_CAPACITY];
    recording_result_t video_result;
    recording_audio_result_t audio_result;
} recording_completion_t;

bool recording_service_init(const char *directory,
                            const char *event_log_path,
                            const char *camera_device,
                            const char *audio_device,
                            int width,
                            int height,
                            unsigned int fps,
                            unsigned int manual_limit_seconds,
                            unsigned int alarm_duration_seconds,
                            size_t maximum_files);
void recording_service_shutdown(void);
recording_result_t recording_service_start_manual(void);
recording_result_t recording_service_stop_manual(void);
recording_result_t recording_service_trigger_alarm(
    recording_alarm_request_t *request);
void recording_service_get_status(recording_status_t *status);
bool recording_service_wait_for_session(
    uint64_t session_id,
    unsigned int timeout_seconds,
    recording_completion_t *completion);
const char *recording_result_name(recording_result_t result);
const char *recording_audio_result_name(recording_audio_result_t result);

#endif
```

- [ ] **Step 5: 实现原因状态机与后台线程**

`recording_service.c` 使用一个静态服务实例，包含互斥锁、条件变量、线程、配置副本、当前状态、当前/历史原因、单调时钟起点、首次手动截止时间、报警截止时间、会话编号、当前文件名和最近完成结果。

请求函数在锁内执行以下精确规则：

```text
start_manual:
  IDLE -> 创建 manual-* 会话，设置首次手动截止时间，唤醒线程
  STARTING/RECORDING 且 manual 未出现过 -> 加入 manual 并固定截止时间
  STARTING/RECORDING 且 manual 曾出现 -> 重新加入 manual，不改变截止时间
  FINALIZING -> BUSY

stop_manual:
  manual 未激活 -> NOT_ACTIVE
  manual 激活 -> 清除 manual；alarm 仍有效时保持同一会话

trigger_alarm:
  IDLE -> 创建 alarm-* 会话，joined_existing=false
  STARTING/RECORDING -> 更新 alarm_deadline，joined_existing=true
  FINALIZING -> BUSY
```

工作线程在 `STARTING` 状态检查 `statvfs()` 的可用字节不低于 `100 * 1024 * 1024`，随后执行带音频的 `recording_encoder_run()`。继续回调在锁内清除过期手动/报警原因，并在仍有原因且未关闭服务时返回 `true`。

带音频尝试返回 `WRITE_FAILED` 或 `PROCESS_FAILED` 且原因仍有效时，删除失败 `.part` 并以无音频重新执行；成功结果映射为 `RECORDING_AUDIO_FALLBACK_NO_AUDIO`。其他编码结果不进行无意义降级。

完成后更新 `recording_completion_t`、广播条件变量、追加 `RECORDING` 日志，并仅在最终视频成功时执行保留清理。保留清理必须读取候选文件的修改时间比较全局最旧项，不能因为 `alarm-` 与 `manual-` 前缀不同而使用文件名字典序。

- [ ] **Step 6: 接入构建但暂不替换报警路径**

在 `CMakeLists.txt` 的 `lvgl_hmi_lab` 源文件中加入：

```cmake
src/event_log.c
src/recording_encoder.c
src/recording_service.c
```

本任务暂时保留 `src/alarm_video_recorder.c`，使现有报警路径保持可编译；Task 2 接入统一服务后再删除旧文件。

- [ ] **Step 7: 静态检查 Task 1**

运行：

```powershell
git diff --check
git status --short
$placeholderPatterns = @('TO' + 'DO', 'TB' + 'D')
Select-String -Path integrations/lvgl_hmi_lab/src/recording_*.c -Pattern $placeholderPatterns
```

预期：`git diff --check` 无输出；新源码中没有占位符；只出现本任务文件和既有未跟踪 `progress.md`、`.metadata/`。

- [ ] **Step 8: 提交通用录像服务**

```sh
git add integrations/lvgl_hmi_lab/src/event_log.h \
  integrations/lvgl_hmi_lab/src/event_log.c \
  integrations/lvgl_hmi_lab/src/recording_encoder.h \
  integrations/lvgl_hmi_lab/src/recording_encoder.c \
  integrations/lvgl_hmi_lab/src/recording_service.h \
  integrations/lvgl_hmi_lab/src/recording_service.c \
  integrations/lvgl_hmi_lab/CMakeLists.txt
git commit -m "refactor: add shared recording service"
```

---

### Task 2: 报警录像兼容接入与日志关联

**Files:**
- Modify: `integrations/lvgl_hmi_lab/src/alarm_event_service.c`
- Modify: `integrations/lvgl_hmi_lab/src/model.c`
- Modify: `integrations/lvgl_hmi_lab/src/model.h`
- Modify: `integrations/lvgl_hmi_lab/CMakeLists.txt`
- Delete: `integrations/lvgl_hmi_lab/src/alarm_video_recorder.c`
- Delete: `integrations/lvgl_hmi_lab/src/alarm_video_recorder.h`

**Interfaces:**
- Consumes: `recording_service_trigger_alarm(...)` 和 `recording_service_wait_for_session(...)`。
- Consumes: `event_log_append_line(ALARM_EVENT_LOG_PATH, line)`。
- Preserves: `alarm_event_service_record(const alarm_event_t *)` 的异步队列语义。
- Preserves: 普通报警的 `video_result=OK audio=1 audio_result=OK` 日志字段。

- [ ] **Step 1: 在模型层初始化统一服务**

在 `model.c` 中先于 `alarm_event_service_init()` 调用：

```c
recording_service_init(ALARM_EVENT_DIRECTORY,
                       ALARM_EVENT_LOG_PATH,
                       "/dev/video2",
                       "plughw:CARD=Camera,DEV=0",
                       640,
                       360,
                       5u,
                       600u,
                       10u,
                       20u);
```

新增 `model_shutdown()`，关闭顺序固定为：

```c
web_monitor_service_shutdown();
recording_service_shutdown();
alarm_event_service_shutdown();
serial_comm_shutdown();
v4l2_camera_close();
```

录像服务先关闭并广播完成结果，使可能等待报警录像结果的事件线程不会在退出时死锁。所有 shutdown 接口必须保持幂等，以兼容现有 `atexit()` 注册。

- [ ] **Step 2: 报警上升沿立即提交录像原因**

`alarm_event_service.c` 的 `save_event()` 在生成时间戳后立即调用 `recording_service_trigger_alarm()`，再保存 PPM。请求返回的 `session_id` 和文件名必须复制到当前事件的栈变量，不能保存服务内部指针。

如果请求创建新的报警会话，保存截图后进行 12 秒有界等待：

```c
recording_service_wait_for_session(request.session_id, 12u, &completion);
```

等待期间完成时按现有格式写最终 `video_result`、`audio` 和 `audio_result`。12 秒后同一会话仍因随后加入的手动原因继续时，改写 `video_result=LINKED`，不能一直阻塞到 600 秒上限。

如果请求加入已有手动会话，不等待最长 10 分钟的手动会话完成，立即记录：

```text
video=manual-....mkv video_result=LINKED
```

报警行仍包含 `snapshot=` 和 `result=`，保证日志页可以立即显示并打开 PPM。最终音视频结果由相同文件名的 `RECORDING` 行提供。

- [ ] **Step 3: 覆盖报警请求失败路径**

`recording_service_trigger_alarm()` 返回 `BUSY`、`NO_SPACE`、`SHUTTING_DOWN` 或其他失败时仍保存 PPM，并写：

```text
video=NONE video_result=BUSY
```

其他失败分别写 `NO_SPACE`、`SHUTTING_DOWN` 或 `recording_result_name()` 返回的确定名称。

终端 `alarm event saved` 输出同时包含快照结果、录像请求/完成结果和是否关联已有会话。日志构造必须先用有界 `snprintf()` 写入固定数组，再调用 `event_log_append_line()`；不得让两个线程各自直接 `fprintf()` 同一个日志文件。

- [ ] **Step 4: 删除报警专用录像器**

删除 `alarm_video_recorder.c/.h`，从 `CMakeLists.txt` 移除 `src/alarm_video_recorder.c`。确认仓库中不存在 `alarm_video_record(`、`alarm_video_prune_oldest(` 或 `ALARM_AUDIO_` 引用：

```powershell
Get-ChildItem integrations/lvgl_hmi_lab -Recurse -File |
  Select-String -Pattern "alarm_video_record\(|alarm_video_prune_oldest\(|ALARM_AUDIO_"
```

预期：无输出。

- [ ] **Step 5: 静态检查报警兼容行为**

运行：

```powershell
git diff --check
Select-String -Path integrations/lvgl_hmi_lab/src/alarm_event_service.c \
  -Pattern "snapshot=|video_result=LINKED|recording_service_wait_for_session"
```

预期：格式检查无输出；三个兼容关键字均存在。

- [ ] **Step 6: 提交报警接入**

```sh
git add integrations/lvgl_hmi_lab/src/alarm_event_service.c \
  integrations/lvgl_hmi_lab/src/model.c \
  integrations/lvgl_hmi_lab/src/model.h \
  integrations/lvgl_hmi_lab/src/alarm_video_recorder.c \
  integrations/lvgl_hmi_lab/src/alarm_video_recorder.h \
  integrations/lvgl_hmi_lab/CMakeLists.txt
git commit -m "refactor: merge alarm recording sessions"
```

---

### Task 3: LVGL 手动录像控制与安全退出

**Files:**
- Create: `integrations/lvgl_hmi_lab/src/page_video.c`
- Create: `integrations/lvgl_hmi_lab/src/page_video.h`
- Create: `integrations/lvgl_hmi_lab/main.c`
- Modify: `integrations/lvgl_hmi_lab/src/model.c`
- Modify: `integrations/lvgl_hmi_lab/src/model.h`
- Modify: `integrations/lvgl_hmi_lab/apply.sh`

**Interfaces:**
- Consumes: `recording_service_start_manual()`、`recording_service_stop_manual()` 和 `recording_service_get_status()`。
- Produces: `model_recording_start_manual()`、`model_recording_stop_manual()` 和 `model_get_recording_status()`，供 LVGL 页面使用。
- Preserves: `page_video_create/start/stop/destroy` 现有生命周期符号。
- Preserves: `./lvgl_hmi_lab /dev/input/event1` 启动方式。

- [ ] **Step 1: 增加模型层手动录像包装接口**

`model.h` 包含 `recording_service.h` 并声明：

```c
recording_result_t model_recording_start_manual(void);
recording_result_t model_recording_stop_manual(void);
void model_get_recording_status(recording_status_t *status);
void model_shutdown(void);
```

`model.c` 直接转发前三个接口，不复制录像状态机逻辑。

- [ ] **Step 2: 把原视频页纳入覆盖层**

以 `E:\edge-av-monitor-workspace\original\imx6ull-stm32-lvgl-video-hmi-main\src\page_video.c` 和同目录 `page_video.h` 为基线复制到覆盖层，保留以下行为：

```text
640x360 RGB565 图像描述符
100 ms 摄像头刷新
温度、光照、模式、报警与 FPS
page_video_create/start/stop/destroy 符号
v4l2_camera 的共享访问
```

不能在录像功能之外重构摄像头预览。

- [ ] **Step 3: 加入稳定尺寸的录像控制区**

新增以下页面对象：

```c
static lv_obj_t *record_button;
static lv_obj_t *record_button_label;
static lv_obj_t *record_status_label;
static lv_obj_t *record_led;
static lv_timer_t *record_timer;
```

底部布局使用确定尺寸：录像按钮 `180x44` 并右下对齐 `(-24, -4)`；状态标签左下对齐 `(24, -16)`；信息和 FPS 保留在按钮上方。页面不能因状态文字长度改变视频框位置。

按钮回调执行：

```c
recording_status_t status;
model_get_recording_status(&status);
if((status.active_reasons & RECORDING_REASON_MANUAL) != 0u) {
    model_recording_stop_manual();
} else {
    model_recording_start_manual();
}
```

500 ms 定时器按状态设置：

```text
IDLE: LV_SYMBOL_VIDEO + 开始录像
STARTING: 正在启动，按钮禁用
RECORDING + MANUAL: LV_SYMBOL_STOP + 停止录像，红灯，显示 HH:MM:SS
RECORDING + ALARM: 开始录像仍可用，显示报警剩余秒数
RECORDING + MANUAL + ALARM: 显示手动 + 报警
FINALIZING: 正在保存，按钮禁用
last_result 非 NONE/OK: 空闲区显示 recording_result_name(last_result)
```

`page_video_destroy()` 必须删除两个页面定时器并清空所有对象指针，但不能调用 `recording_service_stop_manual()`。

- [ ] **Step 4: 增加 SIGINT/SIGTERM 安全退出**

覆盖层 `main.c` 保留原初始化，只增加异步信号安全的标志：

```c
static volatile sig_atomic_t stop_requested;

static void request_stop(int signal_number)
{
    (void)signal_number;
    stop_requested = 1;
}
```

注册 SIGINT/SIGTERM，将无限循环改为 `while(!stop_requested)`。循环退出后调用 `model_shutdown()` 并返回 0。信号处理器中不得调用 pthread、stdio、LVGL 或文件函数。

- [ ] **Step 5: 更新覆盖脚本**

`apply.sh` 在复制基线 `main.c` 后使用覆盖层版本替换输出 `main.c`。源码复制列表加入：

```text
event_log.c event_log.h
recording_encoder.c recording_encoder.h
recording_service.c recording_service.h
page_video.c page_video.h
```

从列表移除 `alarm_video_recorder.c/.h`。脚本仍拒绝覆盖已存在的输出目录。

- [ ] **Step 6: 静态检查 UI 和退出路径**

运行：

```powershell
git diff --check
Select-String -Path integrations/lvgl_hmi_lab/src/page_video.c \
  -Pattern "recording_service_stop_manual|model_recording_stop_manual|lv_timer_delete"
Select-String -Path integrations/lvgl_hmi_lab/main.c \
  -Pattern "sig_atomic_t|SIGINT|SIGTERM|model_shutdown"
```

预期：页面中不存在直接调用 `recording_service_stop_manual`；存在模型包装、定时器销毁和四个安全退出关键字。

- [ ] **Step 7: 提交 LVGL 控制**

```sh
git add integrations/lvgl_hmi_lab/src/page_video.c \
  integrations/lvgl_hmi_lab/src/page_video.h \
  integrations/lvgl_hmi_lab/src/model.c \
  integrations/lvgl_hmi_lab/src/model.h \
  integrations/lvgl_hmi_lab/main.c \
  integrations/lvgl_hmi_lab/apply.sh
git commit -m "feat: add LVGL manual recording control"
```

---

### Task 4: 文档、交叉编译包与实物验收

**Files:**
- Modify: `integrations/lvgl_hmi_lab/README.md`
- Verify: all files under `integrations/lvgl_hmi_lab/`

**Interfaces:**
- Consumes: Task 1-3 的完整覆盖层。
- Produces: 可传到 Ubuntu 的源码包和开发板手动录像验收步骤。

- [ ] **Step 1: 更新部署文档**

README 增加以下事实：

```text
视频页可开始/停止手动录像
单次手动原因最长 600 秒
报警加入当前会话而不启动第二个 FFmpeg
manual-* 与 alarm-* 共用 events 目录和 20 段上限
video_result=LINKED 的含义
```

明确本阶段没有 Web 录像按钮或录像列表。

- [ ] **Step 2: 执行完整静态检查**

```powershell
git diff --check
git status --short
$placeholderPatterns = @('TO' + 'DO', 'TB' + 'D', 'alarm_video_recorder')
Get-ChildItem integrations/lvgl_hmi_lab -Recurse -File |
  Select-String -Pattern $placeholderPatterns
```

预期：格式检查无输出；没有占位符或旧录像器引用；只保留用户原有未跟踪文件。

- [ ] **Step 3: 提交文档检查点**

```sh
git add integrations/lvgl_hmi_lab/README.md
git commit -m "docs: document manual recording deployment"
```

- [ ] **Step 4: 生成可复现源码包**

从当前提交导出仓库跟踪文件，包名固定为：

```text
edge-av-monitor-manual-recording.zip
```

生成后计算 SHA256，并确认 ZIP 不包含 `.git`、`.metadata`、`progress.md`、构建目录、录像或截图。把包路径、SHA256 和最终短提交写入交接信息，不把 ZIP 提交到 Git。

- [ ] **Step 5: Ubuntu 生成工程并交叉编译**

```sh
cd ~/edge-av-monitor-manual-recording
chmod +x integrations/lvgl_hmi_lab/apply.sh

./integrations/lvgl_hmi_lab/apply.sh \
  ~/imx6ull_lvgl/lvgl_hmi_lab_alarm_audio_bf13fd5 \
  ~/imx6ull_lvgl/lvgl_hmi_lab_manual_recording

cd ~/imx6ull_lvgl/lvgl_hmi_lab_manual_recording
cmake -S . -B build-manual-recording \
  -DCMAKE_TOOLCHAIN_FILE=toolchain-imx6ull.cmake
cmake --build build-manual-recording \
  --target lvgl_hmi_lab --parallel
file build-manual-recording/lvgl_hmi_lab
```

预期 `file` 输出包含 `ELF 32-bit LSB executable, ARM, EABI5`。编译失败时收集第一条 `error:` 起的完整上下文；不运行 CTest。

- [ ] **Step 6: 正常手动录像实物验收**

将产物上传为 `/home/root/lvgl_hmi_lab_manual_recording` 并运行：

```sh
cd /home/root
chmod +x ./lvgl_hmi_lab_manual_recording
./lvgl_hmi_lab_manual_recording /dev/input/event1
```

在视频页开始录像 20 至 30 秒后停止，检查：

```sh
ls -lt /root/edge-av-monitor/events | head
tail -n 3 /root/edge-av-monitor/events/events.log
```

预期只有一个正式 `manual-*.mkv`，无同名 `.part`；`RECORDING reason=MANUAL` 行为 `video_result=OK audio=1 audio_result=OK`。VLC 可以播放到结尾，画面连续且声音清楚。

- [ ] **Step 7: 报警合并实物验收**

开始手动录像，制造一次报警上升沿，在报警保护期内点击停止手动录像。预期：

```text
生成一个 alarm-*.ppm
不生成第二个 alarm-*.mkv
ALARM 行通过 video_result=LINKED 指向当前 manual-*.mkv
录像继续到 10 秒保护期结束后收尾
RECORDING 行给出该 manual-*.mkv 的最终音视频结果
```

录像期间确认 LVGL/Web 继续刷新，STM32 未进入重连。

- [ ] **Step 8: 600 秒上限与页面生命周期验收**

开始一次手动录像后切换到其他 LVGL 页面再返回，确认状态和计时连续。保持录像达到 600 秒，确认自动进入“正在保存”并回到空闲，生成的 MKV 可以播放到结尾且没有残留 `.part`。

- [ ] **Step 9: 更新交接后停止**

实物验收全部通过后更新工作树根目录 `progress.md`，记录最终提交、源码包 SHA256、Ubuntu 构建输出和板端验收结果。该交接文件保持未跟踪，不加入功能提交。随后停止，不自动开始 Web 录像控制或录像列表。
