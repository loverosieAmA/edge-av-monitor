# 排障指南

## 录像后 LVGL 只有约 1 FPS

### 现象与证据

无构建类型的产物只有 ARM 架构参数，没有优化参数；录像时 LVGL 进程约 90% CPU，页面约 1 FPS。Release 实测空闲 LVGL 约 19% CPU，录像时 LVGL 约 27%、FFmpeg 约 62%，页面约 25 FPS。

### 处理

```sh
grep '^CMAKE_BUILD_TYPE:' build-release/CMakeCache.txt
grep '^C_FLAGS' build-release/CMakeFiles/lvgl_hmi_lab.dir/flags.make
```

重新使用 `-DCMAKE_BUILD_TYPE=Release` 配置全新构建目录，确认包含 `-O3 -DNDEBUG`。不要只查看 CPU 调速器；验收板已处于 `performance`，根因是 Debug/无优化代码和录像并发负载。

## 摄像头无法打开或节点变化

```sh
ls -l /dev/video*
v4l2-ctl -d /dev/video2 --list-formats-ext
```

验收格式为 `640x360 YUYV`。节点变化时先确定实际设备，再修改启动配置；不要根据旧日志猜测 `/dev/video2`。`cannot get freq at ep` 来自 USB 音频端点时，还要检查后续捕获是否实际失败，不能只凭一条内核警告判断录像失败。

## 没有声音或进入无音频降级

```sh
ffmpeg -hide_banner -devices 2>/dev/null | grep alsa
arecord -l
arecord -D plughw:CARD=Camera,DEV=0 -f S16_LE -r 16000 -c 1 /tmp/mic-test.wav
```

确认 FFmpeg 包含 ALSA 输入，并以稳定设备名而不是易变的 `hw:1,0` 访问麦克风。日志中的 `FALLBACK_NO_AUDIO` 表示视频降级成功，不等于完整带音频验收通过。

## CH340 与摄像头同时掉线

```sh
lsusb
ls -l /dev/ttyUSB0 /dev/video2
dmesg | tail -n 80
```

两类设备同时消失通常先检查 USB Hub 供电、线缆和额外 USB Wi-Fi 网卡。验收中拔掉共享 Hub 上的 Wi-Fi 后更稳定。只有单独串口异常时再检查 CH340 和 `/dev/ttyUSB0`，只有摄像头异常时再检查 V4L2 节点。

## MPU6050 `WHO_AM_I failed`

MPU6050 未接线时，初始化失败和周期重连属于预期现象。它不影响 STM32 遥测、摄像头、录像或 Web；除非本次部署明确接入 MPU6050，否则不要把它当作这些模块的根因。

## FileZilla 看不到事件文件

应用从 `/home/root` 启动，但固定事件目录是：

```text
/root/edge-av-monitor/events
```

在 SFTP/FileZilla 中直接输入该绝对路径并刷新。`/home/root/edge-av-monitor` 与 `/root/edge-av-monitor` 不是同一目录。

## 时间不正确

```sh
date
date -u
readlink -f /etc/localtime
hwclock
```

把 `/etc/localtime` 指向 `Asia/Shanghai`，联网时观察后台 NTP 日志，成功后确认 RTC 已通过 `hwclock -w` 写回。应用启动不等待网络；断网启动应先使用 RTC，之后按 15、60、300、1800、3600 秒退避重试。录像活动时暂缓校时是设计行为。

## 残留 `.mkv.part`

```sh
ls -l /root/edge-av-monitor/events/*.part 2>/dev/null
ps | grep ffmpeg
tail -n 20 /root/edge-av-monitor/events/events.log
```

正在录像时 `.part` 正常；成功后应原子改名为 `.mkv`。进程已结束仍残留时，保留现场并检查异常断电、文件系统错误和运行的二进制版本。当前正常错误路径会清理临时文件，不应手工把 `.part` 改名成正式录像。

## Web 列表为空或下载失败

- 确认访问的是 `http://BOARD_IP:8080/` 且进程仍在运行。
- 检查 `/root/edge-av-monitor/events` 权限、MKV 文件名和 `events.log`。
- 活动录像不可下载，正常收尾后最多等待一个 5 秒刷新周期。
- 非标准文件名、`.part`、符号链接和不存在文件会被拒绝。
- 下载队列满时返回 503；一个下载正在发送时最多允许两个等待任务。
- 服务不调用 `ffprobe`，缺失旧录像时长可显示“未知”。

## 快速采样 CPU

```sh
top -b -d 1 -n 3 | grep -E 'CPU|Cpu|lvgl|ffmpeg'
cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor 2>/dev/null
cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq 2>/dev/null
```

采样时要说明场景是空闲、预览还是正在录像，并同时记录构建类型；脱离场景的单个 CPU 数字不能用于性能结论。
