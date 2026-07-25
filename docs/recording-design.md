# 录像设计

## 目标

录像必须在资源有限的 i.MX6ULL 上满足三个条件：LVGL/Web/串口保持响应，手动与报警不会启动相互争抢的编码器，失败文件不会伪装成完成录像。

## 状态机

`recording_state_t` 只有四个公开状态：

```mermaid
stateDiagram-v2
    [*] --> IDLE
    IDLE --> STARTING: 手动开始或报警上升沿
    STARTING --> RECORDING: 空间与编码准备成功
    STARTING --> FINALIZING: 启动失败
    RECORDING --> RECORDING: 加入/延长报警原因
    RECORDING --> FINALIZING: 所有活动原因结束或关闭
    FINALIZING --> IDLE: 记录结果并发布完成状态
```

状态和 `active_reasons` 受互斥锁保护，工作线程通过条件变量等待新会话。`reason_history` 保留本次会话曾经出现过的全部原因，用于最终日志和 Web 分类。

## 原因合并

原因位为 `MANUAL=1`、`ALARM=2`：

- 空闲时手动开始：创建 `manual-*.mkv.part`，设置 600 秒手动截止时间。
- 空闲时报警：创建 `alarm-*.mkv.part`，设置报警后 10 秒保护窗口。
- 手动录像中报警：不创建第二个 FFmpeg，给当前会话加入 `ALARM` 并延长保护窗口；报警日志写 `video_result=LINKED`。
- 报警保护期内停止手动：只清除 `MANUAL`，继续录到 `ALARM` 截止。
- 同一会话最终写为 `reason=MANUAL+ALARM`，Web 同时归入手动和报警筛选。

这种设计避免两个编码器争用摄像头/麦克风，也保证报警上升沿附近的视频不会因为用户立即停止手动录像而丢失。

## 媒体管线

```text
v4l2_camera_capture_snapshot_rgb565()
    -> RGB565 640x360 帧
    -> FFmpeg stdin pipe

ALSA plughw:CARD=Camera,DEV=0
    -> 16 kHz / mono / S16_LE
    -> 同一个 FFmpeg 进程

FFmpeg
    -> MJPEG video + PCM S16LE audio
    -> Matroska .mkv.part
```

父进程按配置帧率取 RGB565 快照并写入管道；子进程通过 `execlp()` 启动 FFmpeg，以 `rgb565le` 读取标准输入并以 ALSA 读取声音，使用 `-shortest` 在视频输入结束后收尾。选择 PCM 而不是 AAC，是为了减少编码 CPU 和设备端 FFmpeg 编码器依赖。

## 音频降级与异常收尾

首次编码包含音频。管道写入或 FFmpeg 进程失败且会话仍应继续时，服务删除失败的临时文件并重新运行无音频编码：

- 成功：`audio_result=FALLBACK_NO_AUDIO`。
- 再次失败：`audio_result=FAILED`，不生成正式 MKV。
- FFmpeg 不存在：映射为 `FFMPEG_START_FAILED`。
- 摄像头、写管道、子进程或改名失败：使用对应 `recording_result_t` 记录。

只有取帧循环完成、管道关闭、FFmpeg 正常退出码为 0 后才执行 `rename(temporary, final)`。失败和改名失败都会删除 `.part`，因此正常运行路径不应残留临时文件。

## 空间与保留策略

- 新会话前用 `statvfs()` 检查可用空间，低于 100 MB 返回 `NO_SPACE`。
- 手动原因最多持续 600 秒；报警原因由 10 秒保护窗口控制。
- 报警 MKV、手动 MKV 和历史 AVI 合计只保留最近 20 个视频文件。
- PPM、`events.log` 和 `.part` 不计入 20 文件配额。
- 录像完成后再执行最旧文件清理，活动 `.part` 不参与下载目录。

## 目录与 Web 视图

录像目录把三类信息合并为只读页面：已完成文件、`events.log` 中的时长/音频/原因、当前活动会话。文件按开始时间倒序，每页 20 条。活动录像可见但不可下载，原子改名完成后才变为正式下载项。

下载只接受标准 `manual-*.mkv` 和 `alarm-*.mkv`。目录在初始化时打开，下载使用 `openat()`、`O_NOFOLLOW` 与 `fstat()` 确认普通文件；Web 线程不拼接用户提供的任意路径，也不调用 `ffprobe`。

## 已验收场景

- 普通手动 MKV：MJPEG + PCM S16LE，VLC 可播放到结尾。
- 报警 MKV：同一事件生成 PPM、MKV 和成功日志。
- 手动中报警：只新增一个手动 MKV，报警日志链接同一文件，最终原因为 `MANUAL+ALARM`。
- 录像期间 LVGL 约 25 FPS，Web 和 STM32 保持响应。
- 600 秒自动停止、20 文件保留和正常路径无残留 `.part`。
