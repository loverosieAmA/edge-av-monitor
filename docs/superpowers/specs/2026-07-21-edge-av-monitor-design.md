# Edge AV Monitor V2 设计规格

日期：2026-07-21

状态：已完成需求澄清，等待用户对书面规格做最终审阅

## 1. 项目摘要

本项目从零实现一套基于 i.MX6ULL 与 STM32F103 的嵌入式音视频监控终端。i.MX6ULL 负责 LVGL 本地 HMI、GStreamer 音视频采集、浏览器 MJPEG 预览、录像、事件与配置管理；STM32F103 负责传感器采集、报警判断和蜂鸣器控制。

项目面向个人作品升级、成熟开源架构学习和面试表达。首版开发周期为 10 个全职工作日。主体代码由 Codex 实现，用户负责跟随模块讲解完成构建、烧录、上板验证和小型修改任务。

## 2. 现有项目结论

原项目具有真实的双控制器闭环，不是空壳：

- Linux 端已实现 LVGL、Framebuffer、evdev、V4L2、UART 协议和多页面 HMI。
- STM32 端已实现 ADC、GPIO、USART1 中断接收、自动/手动模式和温度报警。
- 两端已经在 i.MX6ULL 与 STM32F103 实机上联调。

原项目仍属于可演示原型，主要工程缺口如下：

- 视频采集在 LVGL 定时器中同步执行，摄像头超时可能冻结界面。
- 数据读取依赖页面刷新，模型层混合真实数据、模拟数据和硬件访问。
- README 描述的截图、音频、网络预览和真实事件日志与源码不完全一致。
- 串口协议没有序号、命令去重和超时重传；STM32 当前实现会发送重复 ACK。
- 摄像头、串口和麦克风缺少断线恢复。
- 没有协议单元测试、集成测试和长期运行验证。
- 仓库包含构建产物，并缺少明确的依赖与发布管理方式。

V2 不在旧仓库上继续叠加功能。旧代码仅作为硬件行为和问题背景参考。

## 3. 开源参考项目

主要参考项目为 [Motion](https://github.com/Motion-Project/motion)，官方文档位于 [motion-project.github.io](https://motion-project.github.io/)。

选择 Motion 的原因：

- 直接支持 V4L2 摄像头。
- 具有事件生命周期、录像、帧环形缓冲、摄像头恢复和 MJPEG Web 流。
- 采集、事件、录像和 Web 模块边界清晰。
- 相比 ZoneMinder 和 Kerberos Agent，更接近 i.MX6ULL 可承受的部署规模。

Motion 采用 GPL-3.0，V2 不复制或链接 Motion 源码，只借鉴其模块边界、事件模型、重连策略和有界帧缓冲思想。V2 保留本地 LVGL HMI、STM32 控制闭环和本地 ALSA 音频采集，这些是与 Motion 的主要差异。

## 4. 目标

首版必须实现：

1. STM32 传感器采集、报警判断、蜂鸣器控制和可靠 UART 通信。
2. i.MX6ULL 上的五页面 LVGL 工业 HMI。
3. UVC 摄像头 MJPEG 采集以及 640x360 RGB565 本地预览。
4. USB 摄像头麦克风 ALSA 采集。
5. MJPEG 视频与 PCM 音频封装为 MKV。
6. 手动录像以及 STM32 报警后自动录像 15 秒。
7. 局域网浏览器 MJPEG 预览、状态查询和远程控制。
8. 摄像头、串口和麦克风状态监测与自动恢复。
9. 配置、事件日志、录像索引和磁盘空间保护。
10. 主机单元测试、板端集成测试和 8 小时运行测试。

## 5. 非目标

首版明确不实现：

- H.264/H.265 软件编码。
- RTSP、WebRTC、HLS 或公网访问。
- 报警前预录。
- 图像运动检测、人脸识别或其他 AI 推理。
- 多摄像头管理。
- 云端存储、用户账户系统、TLS 和 OTA。
- 录像播放器；录像通过下载后使用 VLC 等工具播放。
- 旧 `$CMD/$DATA` 文本协议兼容。

这些功能只能在首版验收通过后进入后续迭代。

## 6. 已确认环境

硬件：

- 正点原子 i.MX6ULL 开发板，约 494 MB RAM，无 Swap。
- 1024x600 LCD 与触摸屏。
- STM32F103C8T6。
- UVC 摄像头 `/dev/video2`，支持 640x360 MJPEG 30 FPS。
- USB 摄像头麦克风 `plughw:CARD=Camera,DEV=0`。
- 光敏、热敏传感器与低电平有效蜂鸣器。

软件：

- 目标机已有 GStreamer、FFmpeg 和 ALSA 工具。
- GStreamer 已确认包含 appsrc、appsink、tee、queue、jpegdec、videoconvert、videoscale、videorate、audioconvert、audioresample、matroskamux 和 filesink。
- Yocto SDK 已包含 GStreamer、GStreamer App 和 ALSA 的头文件及 pkg-config 文件。

## 7. 总体架构

```mermaid
flowchart LR
    subgraph MCU[STM32F103]
        Sensors[ADC 传感器] --> Control[控制状态机]
        Control --> Buzzer[蜂鸣器]
        Control <--> ProtoM[协议编解码器]
    end

    ProtoM <-- UART --> Serial[串口服务]
    Serial --> State[中心状态仓库]
    UI[LVGL 主线程] --> Commands[命令队列]
    Web[HTTP 服务] --> Commands
    Commands --> Serial
    State --> UI
    State --> Web
    Serial --> Events[事件状态机]

    Camera[UVC MJPEG 摄像头] --> Media[GStreamer 采集服务]
    Media --> Preview[RGB565 预览]
    Preview --> UI
    Media --> LatestJpeg[最新 JPEG]
    LatestJpeg --> Web
    Media --> Recorder[录像服务]
    Audio[ALSA 麦克风] --> Recorder
    Events --> Recorder
    Recorder --> Files[MKV 文件]
```

Linux 端使用一个进程和多个职责明确的服务。单进程避免服务间复制视频帧和复杂部署；线程与队列隔离阻塞 I/O，避免重现旧项目的 UI 卡顿。

## 8. 模块与线程所有权

### 8.1 UI 主线程

- 唯一允许调用 LVGL API 的线程。
- 每 200 ms 获取一次中心状态快照并刷新可见页面。
- UI 回调只投递命令，不执行串口、文件或媒体 I/O。
- 页面首次进入时创建，后续使用显示与隐藏切换。

中心状态仓库使用 `pthread_rwlock_t` 保护固定大小的状态结构。UI 和 Web 只能复制快照，不能持有跨函数调用的内部指针。普通命令队列容量为 32，事件队列容量为 64；队列满时返回忙状态，不进行无界内存分配。

### 8.2 串口线程

- 独占串口文件描述符和协议解析器。
- 使用 `poll` 等待输入、输出和断线事件。
- 维护待确认命令表、序号、超时和重试。
- 将遥测和命令结果写入中心状态仓库。

### 8.3 媒体服务

- 独占摄像头主管线。
- 保存最新压缩 JPEG 帧供 Web 和录像使用。
- 保存最新 RGB565 预览帧供 UI 复制。
- 帧缓冲有固定上限；慢消费者只丢弃旧帧。

### 8.4 录像服务

- 拥有录像管线、输出文件和录像状态机。
- 接收手动或报警录像请求。
- 在 EOS 正常收尾后将 `.mkv.part` 原子重命名为 `.mkv`。

### 8.5 Web 服务

- 使用 CivetWeb 的工作线程处理 HTTP。
- 只读取状态快照和最新 JPEG，控制请求进入命令队列。
- 最多允许两个 MJPEG 客户端。

### 8.6 事件服务

- 识别报警状态上升沿与恢复沿。
- 报警上升沿触发 15 秒录像。
- 录像期间再次报警时，将结束时间延长至最后一次报警后的 15 秒。
- 记录设备离线、恢复、录像开始、录像完成和录像失败事件。

## 9. UART 协议

### 9.1 帧格式

```text
A5 5A | Version | Type | Sequence | PayloadLength | Payload | CRC16-CCITT
 2B       1B       1B       1B          2B          0-64B       2B
```

- 多字节整数采用小端编码。
- CRC 覆盖 `Version` 到 `Payload`。
- 最大 Payload 为 64 字节。
- 解析器按长度读取完整帧；CRC 失败后重新搜索 `A5 5A`。

### 9.2 消息

- `TELEMETRY`：运行时间、温度 x10、光照 ADC、热敏 ADC、阈值 x10、模式、报警、蜂鸣器和故障标志。
- `SET_MODE`：自动或手动。
- `SET_BUZZER`：只允许在手动模式执行。
- `SET_THRESHOLD`：允许范围 200 至 800，分别表示 20.0 至 80.0 摄氏度。
- `ACK`：原命令序号和状态码。

### 9.3 可靠性

- Linux 命令等待 ACK 200 ms，最多重试 3 次。
- STM32 缓存最近 4 个已处理命令序号及结果。
- 重复命令只重发缓存 ACK，不重复执行副作用。
- 遥测每 500 ms 发送一次，不需要 ACK。
- 连续 3 秒没有合法遥测时判定 STM32 离线。
- Linux 与 STM32 使用同一份协议编解码源码和测试向量。

## 10. STM32 软件设计

CubeMX 生成代码保留在 `Core`，业务代码放在 `App`：

- `scheduler`：基于 HAL Tick 的非阻塞周期任务，不使用长时间 `HAL_Delay`。
- `adc_sampler`：每通道 8 次采样并计算平均值。
- `sensor_convert`：热敏 ADC 到温度 x10 的可校准转换。
- `control`：自动/手动模式、阈值报警和低电平蜂鸣器输出。
- `protocol_port`：UART 接收环形缓冲、协议解析和发送。
- `telemetry`：每 500 ms 生成遥测帧。
- `watchdog`：独立看门狗；主调度完成一轮后喂狗。

串口中断只将字节写入环形缓冲，不在中断中解析协议或发送 ACK。

## 11. GStreamer 媒体设计

主管线：

```text
v4l2src device=/dev/video2 do-timestamp=true
  -> image/jpeg,width=640,height=360,framerate=30/1
  -> tee
     -> queue(leaky,1) -> appsink(jpeg_sink)
     -> queue(leaky,1) -> jpegdec -> videorate
        -> video/x-raw,framerate=10/1
        -> videoconvert -> video/x-raw,format=RGB16
        -> appsink(preview_sink)
```

- `jpeg_sink` 保存最新 JPEG 的引用和递增帧序号。
- Web 客户端最多每 100 ms 获取一次最新 JPEG。
- 录像活动时，JPEG 帧同时推送到录像 `appsrc`。
- `preview_sink` 只保留最新 RGB565 帧。
- RGB16 与 LCD 字节序在首个板端测试中用测试色块验证；必要时在预览拷贝时交换字节。

录像管线：

```text
appsrc(image/jpeg) -> jpegparse -> queue -----+
                                                -> matroskamux -> filesink
alsasrc -> audioconvert -> audioresample ------+
          -> S16LE,16000 Hz,mono -> queue
```

录像不进行 H.264 或音频压缩，以降低 CPU 风险。视频时间戳以录像开始时的单调时钟为零点；音频与视频共用 GStreamer 系统时钟。

## 12. 录像与存储

- 手动录像由用户开始和停止，默认最长 600 秒。
- 报警录像固定为最后一次报警后的 15 秒。
- 同一时间只存在一个录像会话；手动与报警请求合并为同一状态机。
- 手动录像期间发生报警时继续写入同一文件，并记录手动和报警两个原因。
- 用户在报警有效期内点击停止时，只撤销手动原因；录像仍持续到最后一次报警后的 15 秒。
- 文件名格式为 `YYYYMMDD/HHMMSS_manual.mkv` 或 `YYYYMMDD/HHMMSS_alarm.mkv`。
- 截图直接保存最新 JPEG，文件名使用相同时间规则。
- 录像开始前检查磁盘；可用空间低于 100 MB 时拒绝开始。
- 事件索引记录原因、开始时间、结束时间、文件名、字节数和音频是否存在。
- 默认存储目录为 `/root/edge-av-monitor/data`，可通过配置修改。

## 13. HTTP 与浏览器界面

第三方依赖使用 Git submodule 固定到发布标签对应的提交：

- LVGL `v9.5.0`。
- CivetWeb `v1.16`。
- cJSON `v1.7.19`。

构建不跟踪移动分支。GStreamer、GStreamer App、ALSA 和 pthread 从 Yocto SDK sysroot 链接。

接口：

- `GET /`：监控页面。
- `GET /stream.mjpg`：MJPEG 流。
- `GET /api/v1/status`：系统、设备、传感器和录像状态。
- `GET /api/v1/events`：最近事件。
- `GET /api/v1/recordings`：录像列表。
- `POST /api/v1/control/mode`：设置模式。
- `POST /api/v1/control/buzzer`：设置蜂鸣器。
- `POST /api/v1/control/threshold`：设置阈值。
- `POST /api/v1/recordings/start`：开始手动录像。
- `POST /api/v1/recordings/stop`：停止手动录像。

控制接口要求 `X-API-Token`。示例配置中的令牌值为 `change-me`；当服务绑定到非回环地址且令牌仍为该值时，程序拒绝启动 Web 控制接口。首版仅用于可信局域网，不实现 TLS。

## 14. HMI 设计

已确认视觉方案：固定左侧导航，石墨色导航与浅灰工作区，绿色表示正常，琥珀色表示注意，红色表示报警。

布局：

- 顶部状态栏 48 px。
- 左侧导航 144 px。
- 内容区约 880x552。
- 导航包含总览、控制、趋势、事件和监控。

页面：

1. 总览：温度、光照、模式、报警、CPU、内存、磁盘、设备状态和最近事件。
2. 控制：自动/手动分段控件、蜂鸣器开关、温度阈值滑块与数值输入、命令结果。
3. 趋势：温度与光照曲线，支持最近 1、5、15 分钟，标记报警区间。
4. 事件：时间、级别、来源、描述和关联录像，支持类型筛选。
5. 监控：640x360 画面、温度、光照、录像、磁盘、手动录像、截图和蜂鸣器控制。

顶部状态栏始终显示 STM32、摄像头、麦克风、网络、磁盘和当前时间。离线、重连、录像和磁盘不足均有独立状态，不使用弹窗遮挡实时视频。

## 15. 配置与日志

配置文件默认位置为 `/etc/edge-av-monitor/monitor.ini`，开发时允许通过命令行参数覆盖。

关键配置包括：

- Framebuffer 与触摸设备。
- 串口、波特率和离线超时。
- 摄像头、音频设备、分辨率和帧率。
- 存储目录、报警录像时长、手动录像上限和最小磁盘空间。
- Web 监听地址、端口和控制令牌。
- 温度阈值、默认模式和重连退避时间。

配置保存使用临时文件、`fsync` 和 `rename`。运行日志写入 syslog；结构化事件使用 JSON Lines 文件，达到 5 MB 后轮转，保留 3 个历史文件。

## 16. 故障处理

- 摄像头 ERROR 或 EOS：立即请求当前录像正常收尾；若无法收尾则保留 `.part`。随后销毁主管线并按 1、2、5、10 秒退避重建。报警截止时间尚未到达时，恢复后创建带 `_part2` 后缀的续录文件。
- 串口 EIO、HUP 或设备消失：关闭文件描述符并按相同策略重开。
- 录像开始前没有麦克风：允许创建明确标记为无音频的视频录像。
- 麦克风在录像中途掉线：结束并收尾当前文件，立即创建带 `_part2` 后缀的无音频续录文件，同时生成告警事件。
- 录像封装失败：保留 `.part` 文件并生成失败事件，不写成功索引。
- Web 慢客户端：只丢该客户端的帧；连续 5 秒无法发送时断开。
- 命令队列满：拒绝新命令并返回明确的忙状态。
- 应用退出：停止 Web 接收、结束录像、停止媒体、关闭串口、回收线程，最后释放 LVGL 与显示资源。

## 17. 目录结构

```text
edge-av-monitor/
|-- CMakeLists.txt
|-- cmake/toolchain-imx6ull.cmake
|-- config/monitor.ini
|-- shared/protocol/
|-- linux/
|   |-- core/
|   |-- services/
|   |-- platform/
|   |-- ui/
|   |-- web/
|   `-- main.c
|-- stm32/
|   |-- Core/
|   `-- App/
|-- third_party/
|-- tests/
|-- tools/
`-- docs/
```

仓库禁止提交 `build`、STM32 `Debug`、Eclipse `.metadata`、SDK、录像、截图、临时文件和本地密钥。

## 18. 测试策略

所有可在主机验证的纯逻辑先写失败测试，再写实现。

主机单元测试：

- CRC16 标准向量。
- 协议完整帧、半帧、粘包、噪声、CRC 错误和超长帧。
- 命令超时、重试和序号去重。
- 报警上升沿、重复报警延长和手动/报警录像合并。
- 配置边界值、缺失字段和原子保存。

集成测试：

- 伪终端 STM32 模拟器与 Linux 串口服务联调。
- 摄像头预览、浏览器 MJPEG、手动录像和报警录像。
- 拔插摄像头、串口和麦克风。
- 磁盘空间不足、目录不可写和录像 EOS 失败。
- 两个浏览器客户端，其中一个模拟慢速接收。

## 19. 验收标准

- 应用启动后 5 秒内进入可操作界面。
- LVGL 640x360 预览稳定不低于 8 FPS，目标 10 FPS。
- 单浏览器客户端不低于 10 FPS；两个客户端不阻塞 HMI。
- 手动录像与报警后 15 秒录像均生成可由 VLC 播放的 MKV。
- 正常硬件条件下音视频同步误差不超过 200 ms。
- 95% 控制命令在 500 ms 内获得确认。
- 摄像头和串口重新接入后 15 秒内自动恢复。
- 进程 RSS 低于 160 MB。
- 连续运行 8 小时，RSS 增长不超过 5 MB，无死锁、崩溃和界面冻结。
- 磁盘空间不足时拒绝新录像，已存在文件不被破坏。

## 20. 十天实施顺序

1. 仓库基础、构建系统、配置与主机测试框架。
2. CRC16 协议、解析器测试和 STM32 非阻塞调度。
3. Linux 串口线程、状态仓库和 STM32 模拟器联调。
4. GStreamer 摄像头主管线与 LVGL RGB565 预览。
5. ALSA 与 MJPEG 的 MKV 手动录像。
6. CivetWeb MJPEG 页面和状态/控制 API。
7. 报警事件状态机、15 秒录像和事件持久化。
8. 五个 LVGL 页面与浏览器控制界面。
9. 摄像头、串口、麦克风和磁盘故障恢复。
10. 8 小时运行测试、性能记录、文档和面试演示脚本。

如果硬件或 SDK 暴露新的阻塞问题，只允许缩减 Web 视觉装饰和非关键 HMI 动画，不允许删除协议可靠性、录像收尾、故障恢复和测试。

## 21. 学习协作方式

每个模块按以下循环推进：

1. Codex 先说明模块目标、接口、数据流和测试点。
2. Codex 编写失败测试或最小验证程序。
3. Codex 实现带中文注释的可运行基线。
4. 用户在 Linux 主机或开发板构建运行并反馈真实输出。
5. Codex 给出一个小型修改或排错任务，由用户完成。
6. Codex 审查用户修改，解释问题并形成 Git 检查点。

注释用于解释设计原因、线程所有权、资源生命周期、协议约束和错误路径。不会对显而易见的赋值和语法逐行重复解释。

## 22. 完成定义

只有满足以下条件才认为首版完成：

- Linux 与 STM32 源码均可从干净仓库构建。
- 五个 HMI 页面和浏览器界面可完成约定流程。
- 手动与报警音视频录像通过验收。
- UART 可靠性、设备重连和磁盘保护通过故障测试。
- 8 小时运行测试通过并保存资源使用记录。
- 构建、烧录、接线、运行、协议、测试和演示文档齐全。
- 用户能够根据文档解释各模块职责、关键数据流、主要取舍和至少三个真实调试问题。
