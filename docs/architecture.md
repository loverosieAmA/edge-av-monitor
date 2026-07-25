# 系统架构

## 设计目标

系统把实时硬件控制、用户界面、媒体采集和网络文件传输分开。STM32 只处理确定性的采集与控制；i.MX6ULL 负责需要 Linux 设备、文件系统和网络能力的工作。跨线程读取采用快照，摄像头通过统一模块串行化访问，耗时操作不进入 LVGL 主线程。

## 组件边界

| 组件 | 主要职责 | 关键路径 |
| --- | --- | --- |
| 共享协议 | 帧编码、CRC、流解析、类型化消息 | `shared/protocol/` |
| STM32 应用 | 遥测采集、命令校验、设备控制、ACK 缓存 | `stm32/edge_av_stm32/` |
| Linux 串口服务 | 串口重连、收发、命令队列、在线状态 | `linux/services/av_serial_service.c` |
| 状态仓库 | 发布遥测并提供完整快照 | `linux/core/av_state_store.c` |
| LVGL 模型与页面 | UI 刷新、控制意图、录像状态显示 | `integrations/lvgl_hmi_lab/src/model.c`、`page_*.c` |
| V4L2 摄像头 | 设备打开、mmap 缓冲、YUYV 转 RGB565、互斥访问 | `integrations/lvgl_hmi_lab/src/v4l2_camera.c` |
| 录像服务 | 会话状态机、原因合并、空间/保留策略 | `integrations/lvgl_hmi_lab/src/recording_service.c` |
| 录像编码 | FFmpeg 子进程、管道写帧、音频降级、原子收尾 | `integrations/lvgl_hmi_lab/src/recording_encoder.c` |
| 报警事件 | 上升沿队列、PPM、事件日志、报警录像关联 | `integrations/lvgl_hmi_lab/src/alarm_event_service.c` |
| Web 服务 | 实时页面、录像目录、受限下载工作线程 | `integrations/lvgl_hmi_lab/src/web_monitor_service.c` |
| 时间同步 | NTP 子进程、超时、退避、RTC 写回 | `integrations/lvgl_hmi_lab/src/time_sync_service.c` |

## 数据流

```mermaid
flowchart LR
    STM["STM32F103\n传感器与控制"]
    UART["二进制 UART\nCRC16 + 序列号"]
    SERIAL["Linux 串口线程"]
    STORE["状态快照"]
    LVGL["LVGL 主线程"]
    WEB["Web 服务线程"]
    CAM["V4L2 摄像头\n统一互斥访问"]
    REC["录像服务线程"]
    FFMPEG["FFmpeg 子进程\nMJPEG + PCM -> MKV"]
    EVENTS["PPM / MKV / events.log"]
    CATALOG["录像目录与下载线程"]
    TIME["NTP/RTC 线程"]

    STM <--> UART <--> SERIAL
    SERIAL --> STORE
    STORE --> LVGL
    STORE --> WEB
    LVGL -->|"控制命令入队"| SERIAL
    CAM --> LVGL
    CAM --> WEB
    CAM --> REC --> FFMPEG --> EVENTS
    STORE -->|"报警上升沿"| REC
    EVENTS --> CATALOG --> WEB
    TIME -. "录像空闲时校时" .-> EVENTS
```

## 线程与资源所有权

| 执行单元 | 独占/管理的资源 | 与其他线程的交互 |
| --- | --- | --- |
| LVGL 主线程 | LVGL 对象、页面定时器、触摸事件 | 读取模型快照，只提交控制/录像请求；不执行文件或长时媒体 I/O |
| 串口服务线程 | 串口打开/关闭、协议解析器、命令发送 | 向状态仓库发布遥测；断线后标记离线并重连 |
| 录像工作线程 | 录像状态机、当前会话、FFmpeg 生命周期 | 通过 V4L2 模块取帧，完成后发布结果和日志 |
| 报警事件线程 | 报警队列、PPM 与报警日志 | 保存截图，并触发或加入统一录像会话 |
| Web 服务线程 | HTTP 接受、实时 JSON/BMP、录像列表请求 | 只读状态和目录，不直接控制硬件或录像 |
| Web 下载线程 | 一个正在发送的 MKV、最多两个等待任务 | 64 KiB 分块发送，避免连接线程被大文件长期占用 |
| 时间同步线程 | `ntpdate`/`hwclock` 子进程和退避状态 | 录像非空闲时等待，避免录制中改变墙上时间 |

`v4l2_camera.c` 内部互斥锁保护摄像头设备与 mmap 缓冲，因此 LVGL、Web、截图和录像不会各自打开同一设备并争抢状态。录像需要连续帧时会增加锁竞争，但不会把 FFmpeg 或磁盘 I/O放进 UI 线程。

## 一致性策略

- `av_state_store_get_snapshot()` 返回完整副本，不把锁内指针泄露给 LVGL/Web。
- UI 中的“命令已入队”不等于硬件状态已改变；页面以随后回传的 STM32 遥测更新最终状态。
- 录像活动原因使用位标志保存，手动与报警可以共享同一个编码进程和文件。
- 正式录像只在 FFmpeg 正常退出并完成 `rename()` 后出现；活动与失败状态不会伪装成可下载完成文件。
- 时间戳用于文件名和人类日志，录像持续时间和截止逻辑使用单调时钟。

## 启停顺序

应用先初始化 framebuffer、输入和 LVGL，再启动串口、录像、校时、报警与 Web 服务。关闭时先阻止新请求并 join 后台线程，再销毁状态仓库、摄像头和 UI 依赖，保证线程不会访问已释放资源。
