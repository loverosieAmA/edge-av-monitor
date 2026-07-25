# i.MX6ULL + STM32 Edge Audio-Video Monitor

> 基于 i.MX6ULL、STM32F103 与 LVGL 的边缘音视频监控终端，完成传感器采集、设备控制、报警联动、带音频录像和局域网录像管理闭环。<br>
> An embedded Linux edge monitor combining a binary MCU protocol, LVGL HMI, V4L2 video, FFmpeg/ALSA recording, and a read-only LAN Web console.

![Web 录像管理页面](docs/assets/web-recordings.png)

## 项目亮点

- 设计 `A5 5A` 二进制 UART 帧协议，采用 CRC16-CCITT-FALSE、增量流解析、类型化载荷和序列号 ACK，能够处理分片、粘包、坏帧与重新同步。
- STM32F103 负责传感器采集和蜂鸣器/模式/阈值控制，i.MX6ULL 负责 LVGL、摄像头、录像、Web 和时间同步；两端共享无堆内存的协议实现。
- V4L2 统一管理摄像头，LVGL 显示 `640x360` YUYV 预览；录像工作在线程中完成，不阻塞 UI、Web 或串口服务。
- 统一手动与报警录像状态机，使用 FFmpeg 将 MJPEG 视频和 `16 kHz` 单声道 PCM 音频封装为 MKV；手动期间报警会合并为 `MANUAL + ALARM` 会话。
- 使用 `.mkv.part`、成功后原子改名、100 MB 空间门槛、600 秒手动上限和 20 文件保留策略管理录像生命周期。
- Web 提供实时监控、录像筛选/分页和原始 MKV 下载；下载路径由 `openat`、`O_NOFOLLOW` 与 `fstat` 约束，并限制并发资源占用。
- 后台 NTP/RTC 校时不阻塞应用启动，录像期间暂缓改时，失败采用有界退避。

## 实测结果

| 项目 | 实物验收结果 |
| --- | --- |
| HMI | `1024x600` RGB565 framebuffer + LVGL |
| 视频预览 | `640x360` YUYV |
| Release 录像期间页面 | 约 `25 FPS` |
| MKV 媒体流 | MJPEG 视频 + PCM S16LE 单声道 `16 kHz` 音频 |
| 手动录像上限 | `600` 秒 |
| 录像保留 | 最近 `20` 个视频文件 |
| 交叉编译产物 | ARM 32-bit EABI5 Release |

验收还覆盖了普通手动录像、报警录像、手动期间报警合并、Web 活动记录转完成记录、原始 MKV 下载、录像正常收尾以及正常路径无残留 `.part`。

## 系统架构

```text
STM32F103                         i.MX6ULL
传感器/蜂鸣器                     Linux + LVGL
     |                                |
     +---- UART + CRC16 binary -------+
                                      +-- V4L2 camera -> LVGL/Web preview
                                      +-- FFmpeg + ALSA -> MKV recordings
                                      +-- event log/catalog -> Web download
                                      +-- NTP -> RTC persistence
```

线程、资源所有权和完整数据流见 [系统架构](docs/architecture.md)。

## 硬件组成

- 正点原子 i.MX6ULL Alpha 开发板，`1024x600` RGB565 LCD 与触摸输入。
- STM32F103C8T6，负责遥测、模式、阈值和蜂鸣器控制。
- CH340 USB 转串口，设备节点为 `/dev/ttyUSB0`。
- USB 摄像头，验收节点为 `/dev/video2`，麦克风使用 `plughw:CARD=Camera,DEV=0`。
- MPU6050 属于可选输入；未接线时的重连日志不影响已验收功能。

## 软件栈

- C11、POSIX Threads、termios、V4L2、Linux framebuffer。
- STM32 HAL、LVGL 9.5.0。
- FFmpeg、ALSA、MJPEG、PCM S16LE、Matroska。
- CMake、ARM hard-float 交叉工具链、Shell、GitHub Actions。

## 功能说明

- STM32 遥测：温度、光照 ADC、阈值、模式、报警、蜂鸣器和故障位。
- Linux 控制：自动/手动模式、蜂鸣器、温度阈值；最终状态以 STM32 回传遥测为准。
- LVGL：首页、控制、曲线、设置、日志、报警截图预览和视频/录像页面。
- 报警联动：上升沿保存 PPM，并触发或加入带音频录像会话。
- Web：可信局域网中的实时状态/摄像头快照、录像筛选分页和原始 MKV 下载。
- 时间：`Asia/Shanghai` 进程时区、后台 `ntpdate`、成功后 `hwclock -w`。

## 仓库结构

```text
shared/protocol/            STM32/Linux 共用二进制协议
stm32/edge_av_stm32/        STM32CubeIDE 工程与命令处理
linux/                      状态仓库、串口服务和 POSIX 适配
integrations/lvgl_hmi_lab/  LVGL 覆盖层、录像、Web 与校时服务
vendor/lvgl-baseline/       已验收的 LVGL 9.5.0 基线和许可证
scripts/                    主机检查与 LVGL 工程生成入口
tests/                      协议、STM32、Linux 与端到端测试
docs/                       设计、构建、排障和发布文档
```

## 快速开始

Ubuntu 主机检查直接运行测试程序，不调用 CTest：

```sh
sh scripts/check-host.sh
```

从仓库内基线生成完整、独立的 LVGL 工程：

```sh
./scripts/generate-lvgl-hmi.sh /tmp/edge-av-monitor-lvgl
```

ARM Release 交叉编译和部署步骤见 [构建与部署](docs/build-deploy.md)。

## 测试与验证

- 协议 CRC、编码/解析、消息序列化和错误恢复。
- STM32 命令校验、重复序列处理与 ACK。
- Linux 串口状态、控制台命令、PTY 串口端到端链路。
- POSIX 录像目录、Web API 和时间同步策略的独立严格警告构建。
- ARM Release 交叉编译、二进制类型/编译参数检查和开发板实物验收。

统一入口为 `scripts/check-host.sh`，CI 配置位于 `.github/workflows/ci.yml`。

## 安全边界与已知限制

- Web 端口 `8080` 没有认证和 TLS，只允许在可信局域网使用，不应映射到互联网。
- 第一版仅下载原始 MKV，不提供浏览器播放、转码、删除或远程开始/停止录像。
- 录像元数据由文件名、事件日志和活动状态合并得到，没有数据库索引。
- 当前没有 RTSP 输出；USB Hub 供电不足可能同时影响 CH340 与摄像头。

## 深入文档

- [系统架构](docs/architecture.md)
- [串口协议](docs/protocol.md)
- [录像设计](docs/recording-design.md)
- [构建与部署](docs/build-deploy.md)
- [排障指南](docs/troubleshooting.md)
- [发布检查清单](docs/release-checklist.md)
- [安全策略](SECURITY.md)
- [贡献指南](CONTRIBUTING.md)

## License

项目自有代码采用 [MIT License](LICENSE)。LVGL、CMSIS、STM32 HAL 和字体等第三方内容继续遵循各自目录中的许可证文件。
