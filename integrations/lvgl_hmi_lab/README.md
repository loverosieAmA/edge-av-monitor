# LVGL HMI 改进版覆盖层

这个覆盖层保留原工程的 framebuffer、触摸、摄像头、页面和字体，只替换
STM32 串口底层及相关页面。`original` 基线目录不会被修改。

## 生成改进工程

在 `edge-av-monitor` 源码根目录执行：

```sh
chmod +x integrations/lvgl_hmi_lab/apply.sh
./integrations/lvgl_hmi_lab/apply.sh \
  ~/imx6ull_lvgl/lvgl_hmi_lab \
  ~/imx6ull_lvgl/lvgl_hmi_lab_improved
```

输出目录必须不存在，脚本拒绝覆盖已有目录。它不会复制原工程的 `build` 和
`build-arm`，因此改进版使用全新的 CMake 缓存。

## 交叉编译

```sh
cd ~/imx6ull_lvgl/lvgl_hmi_lab_improved
cmake -S . -B build-improved \
  -DCMAKE_TOOLCHAIN_FILE=toolchain-imx6ull.cmake \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-improved --target lvgl_hmi_lab --parallel
```

未显式指定构建类型时，覆盖层 CMake 也会默认使用 `Release`。部署前仍应检查
`build-improved/CMakeFiles/lvgl_hmi_lab.dir/flags.make`，确认同时包含 Release
优化参数和 ARMv7-A、Thumb、NEON、hard-float 参数，避免无优化二进制造成视频页
严重卡顿。

生成文件为：

```text
build-improved/lvgl_hmi_lab
```

按原来的方式复制到阿尔法板并执行：

```sh
chmod +x ./lvgl_hmi_lab
./lvgl_hmi_lab /dev/input/event1
```

## 实物现象

- 顶部标题变为“工业视频监控台”，所有汉字都来自原工程已有字库。
- 顶部状态显示“STM32：在线”或“STM32：重连中”。
- 首页显示二进制遥测中的模式、蜂鸣器、报警和故障码。
- 控制页只保留真实的模式、蜂鸣器和温度阈值控制。
- 控制结果由随后回传的遥测状态确认，不再把“命令入队”误报成硬件已执行。
- 报警从未触发变为触发时，后台保存一条事件记录和一张摄像头 PPM 截图。
- 日志页自动读取 `/root/edge-av-monitor/events/events.log`。
- 点击日志中的事件，可在 LVGL 全屏预览对应的 PPM 报警截图。

报警截图保存在：

```text
/root/edge-av-monitor/events/alarm-日期_时间-编号.ppm
```

## 局域网 Web 监控

程序启动后监听 TCP `8080` 端口。在与开发板同一局域网的电脑浏览器访问：

```text
http://开发板IP:8080/
```

页面顶部提供“实时监控”和“录像记录”两个标签。实时监控显示 STM32 在线状态、
温度、光照、模式、阈值、蜂鸣器、报警、故障码和每秒刷新的摄像头画面。

录像记录页显示类型、开始时间、时长、文件大小、音频状态和下载操作，支持
“全部 / 手动录像 / 报警录像”筛选并按时间倒序分页，每页 20 条。录像页可见时
每 5 秒刷新；录制中的会话会显示但不能下载，正常收尾为正式 MKV 后才出现下载
操作。“手动 + 报警”记录同时出现在手动和报警筛选中。

下载直接返回 `/root/edge-av-monitor/events` 中的原始 MKV，不执行 `ffprobe`、
在线播放或服务器端转码。接口仍然只读，不提供远程录像、删除或控制功能。
Web 服务没有登录认证，只应在可信局域网使用，不能把 8080 端口映射到公网。

## 时区与后台校时

开发板系统时区持久设置为上海时区：

```sh
ln -sf /usr/share/zoneinfo/Asia/Shanghai /etc/localtime
date
```

应用启动时立即使用系统从 RTC 恢复的时间，不等待网络；后台线程在没有录像任务时
调用现有 `ntpdate`，成功后执行 `hwclock -w`。默认使用
`ntp.aliyun.com` 和 `pool.ntp.org`。局域网有自建时间服务器时，可在启动应用前
覆盖最多 4 个主机名：

```sh
export EDGE_NTP_SERVERS='192.168.1.1 ntp.aliyun.com'
./lvgl_hmi_lab /dev/input/event1
```

网络、DNS、`ntpdate` 或 `hwclock` 不可用时只记录限频日志并退避重试，不阻塞
LVGL、Web、STM32 或录像服务。

## 带音频报警录像

温度报警从未触发变为触发时，事件后台线程会在原有 PPM 截图之外保存一段
`640x360`、5 FPS、约 10 秒的 MKV。视频采用 MJPEG，声音来自摄像头麦克风，
格式为 16000 Hz、单声道 PCM。录像期间摄像头仍由 `v4l2_camera` 统一管理，
LVGL 和 Web 可以继续取帧。

程序依赖开发板已有的 FFmpeg、ALSA 和摄像头麦克风。替换程序前先确认：

```sh
ffmpeg -version
ffmpeg -hide_banner -devices 2>/dev/null | grep alsa
arecord -l
```

制造一次报警并等待至少 15 秒，然后检查：

```sh
ls -lh /root/edge-av-monitor/events
tail -n 1 /root/edge-av-monitor/events/events.log
```

同一事件编号应同时存在 `.ppm` 和 `.mkv`，正常日志应包含
`video_result=OK audio=1 audio_result=OK`。MKV 复制到电脑后用 VLC 验收：
画面约 10 秒、现场声音清楚，并且文件能正常播放到结尾。

程序先写 `.mkv.part`，只有 FFmpeg 正常收尾才改名为 `.mkv`。麦克风打开或
录音失败时，程序会重新录制一段无音频 MKV，日志记为
`audio=0 audio_result=FALLBACK_NO_AUDIO`；空间低于 100 MB 时只保留截图并
记录 `video_result=NO_SPACE`。旧 AVI、报警 MKV 和手动 MKV 合计保留最近
20 段。

## LVGL 手动音视频录像

视频页底部提供“开始录像”按钮。点击后，后台录像服务独立采集摄像头和麦克风，
页面显示已录时长；再次点击“关闭录像”后进入“正在保存”，FFmpeg 正常收尾后
生成正式 MKV。离开视频页不会停止录像，单次手动原因最长为 600 秒。

手动文件保存在：

```text
/root/edge-av-monitor/events/manual-日期_时间-编号.mkv
```

手动录像期间发生温度报警时，不会启动第二个 FFmpeg。程序继续写同一个
`manual-*` 文件，同时保存报警 PPM；报警日志通过 `video_result=LINKED`
关联该手动文件。用户在报警保护期内关闭手动录像时，文件仍会继续到报警上升沿
后的 10 秒保护期结束。

每个录像会话完成后，`events.log` 会追加类似结果：

```text
RECORDING reason=MANUAL video=manual-....mkv video_result=OK audio=1 audio_result=OK duration=12
```

录像开始前仍执行 100 MB 最低可用空间检查。编码期间使用 `.mkv.part`，只有
FFmpeg 退出码为 0 才原子改名；音频编码失败时重新开始无音频 MKV，并记录
`FALLBACK_NO_AUDIO`。

正常手动录像验收：

```sh
ls -lt /root/edge-av-monitor/events | head
tail -n 3 /root/edge-av-monitor/events/events.log
```

把 `manual-*` MKV 下载到电脑并用 VLC 播放到结尾，确认画面连续且现场声音清楚。
录像期间 LVGL 与 Web 预览应继续刷新，STM32 不应进入重连。

Web 下载完成后用 VLC 播放到结尾，并用 `sha256sum` 对比下载文件与开发板原文件。
录像期间打开录像记录页不应出现 `ffprobe` 进程，LVGL 视频页验收最低为 20 FPS。
