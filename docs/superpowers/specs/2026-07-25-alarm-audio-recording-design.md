# 带音频报警录像设计

## 目标

在已经实物验证的 10 秒报警视频基础上加入摄像头麦克风，生成 VLC 可直接播放的带声音 MKV。保持 STM32 报警、PPM 截图、LVGL 预览和 Web 监控现有行为不变。

板端已经确认：

- 摄像头录音设备为 `plughw:CARD=Camera,DEV=0`。
- `S16_LE`、16000 Hz、单声道录音可以清楚回放。
- FFmpeg 3.0 包含 MJPEG 编码器和 Matroska 封装器。
- 当前无音频 AVI 为 640x360、5 FPS、50 帧，VLC 播放时长为 10 秒。

## 本阶段边界

本阶段只给报警录像加入音频。不加入手动录像、浏览器录像列表、在线播放、报警前预录、音量控制、音频波形或 ALSA C API。Web 和 LVGL 暂不显示麦克风状态，音频结果先写入事件日志。

## 方案比较

### 方案 A：同一 FFmpeg 进程同步封装（采用）

父进程继续把 RGB565 视频帧写入 FFmpeg 标准输入；FFmpeg 同时从 ALSA 打开摄像头麦克风，将 MJPEG 视频和 PCM 音频封装为 MKV。它复用已经验证的录像线程、摄像头锁和进程收尾逻辑，不引入新的链接依赖。

### 方案 B：分别生成 AVI 和 WAV 后二次封装

音频和视频容易单独排查，但需要额外临时文件、第二次 FFmpeg 执行和更多存储空间。两次独立采集也更容易产生起点偏差。

### 方案 C：GStreamer 统一媒体主管线

这是最终扩展能力最强的方案，但会同时替换现有 V4L2、Web 取帧和录像路径。当前三个路径均已实物验证，本阶段不承担这项整体迁移风险。

## 数据流与线程所有权

```text
STM32 报警上升沿
  -> model 投递报警事件
  -> alarm_event_service 后台线程
     -> 保存 PPM
     -> alarm_video_recorder 创建 FFmpeg 子进程
        -> stdin: RGB565 640x360 @ 5 FPS
        -> ALSA: plughw:CARD=Camera,DEV=0, S16LE 16kHz mono
        -> Matroska: MJPEG + PCM
     -> 等待 FFmpeg 收尾
     -> 原子改名并写 events.log
```

`v4l2_camera` 继续独占摄像头文件描述符、V4L2 缓冲区和摄像头互斥锁。报警录像器只在取一帧时通过该接口短暂使用摄像头，接口返回后再写 FFmpeg 管道。

FFmpeg 子进程在单次报警录像期间独占 ALSA 录音设备。LVGL 主线程、串口线程和 Web 线程不打开 ALSA，也不等待录像完成。事件后台线程拥有 FFmpeg 子进程、管道写端、帧缓冲、临时文件和本次音频结果。

## FFmpeg 输入与输出约束

带音频录像使用以下等价参数：

```text
-f rawvideo -pixel_format rgb565le -video_size 640x360 -framerate 5
-i pipe:0
-f alsa -ac 1 -ar 16000 -i plughw:CARD=Camera,DEV=0
-map 0:v:0 -map 1:a:0
-c:v mjpeg -q:v 5 -pix_fmt yuvj422p
-c:a pcm_s16le
-shortest -f matroska
```

视频仍固定为 50 帧。`-shortest` 使视频管道 EOF 后以视频时长结束输出，避免持续打开的 ALSA 输入阻止 FFmpeg 退出。音频不压缩，降低 i.MX6ULL 的 CPU 风险；预计每段文件约 1 至 2 MB。

## 文件和日志

- 新成功文件名为 `alarm-时间-编号.mkv`。
- 编码期间使用 `alarm-时间-编号.mkv.part`。
- 只有 FFmpeg 正常退出且 `waitpid()` 得到退出码 0，才使用 `rename()` 原子改名。
- 旧 `.avi` 保留且继续可播放。
- 清理策略同时统计成功的 `.avi` 和 `.mkv`，合计最多保留最近 20 段。
- PPM、`events.log` 和 `.part` 不计入成功录像数量。

成功日志追加：

```text
video=alarm-....mkv video_result=OK audio=1 audio_result=OK
```

音频降级成功时记录：

```text
video=alarm-....mkv video_result=OK audio=0 audio_result=FALLBACK_NO_AUDIO
```

## 错误处理与恢复

1. 首次尝试使用 ALSA 音频输入。
2. 如果 FFmpeg 无法打开麦克风、麦克风中途掉线、管道写入失败或封装器异常退出，则关闭管道并等待子进程，不能把 `.part` 改名为成功文件。
3. 对编码器或写管道类失败，删除失败的临时输出并立即重新录制一段无音频 MKV。降级尝试继续使用相同事件编号。
4. 如果无音频降级成功，事件仍为成功录像，但日志明确标记 `FALLBACK_NO_AUDIO`。
5. 如果摄像头取帧失败、磁盘不足、内存分配失败或进程创建失败，不执行无意义的音频降级，保留现有截图并记录原错误码。
6. 如果两次尝试都失败，保留最后一次 `.mkv.part` 供排查，日志写 `video=NONE`。
7. 录像失败不得改变 STM32 报警、蜂鸣器、串口重连、LVGL 或 Web 状态。

音频失败后的无音频录像从降级开始时重新采集 10 秒，因此它记录的是报警发生后的稍晚时间段。这是当前最小实现的明确取舍；报警前预录和无缝续录留到统一媒体管线阶段。

## 实物验收

按用户要求不新增自动化测试工程，通过目标板现象验收：

1. 交叉编译生成 ARM 32 位 EABI5 可执行文件。
2. 制造一次明确的温度报警上升沿并等待至少 15 秒。
3. 同一事件编号生成 PPM 和 MKV，日志为 `video_result=OK audio_result=OK`。
4. VLC 播放 MKV，画面约 10 秒且可以听清报警现场声音。
5. 录像期间 LVGL 和 Web 画面继续刷新，STM32 遥测不进入重连。
6. 本模块通过后停止，不自动开始手动录像或 Web 录像列表。
