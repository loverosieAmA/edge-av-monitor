# 构建与部署

## 主机要求

- Ubuntu 或等价 POSIX Linux 环境。
- CMake 3.20+、C11 编译器、POSIX Threads、Shell。
- i.MX6ULL ARM hard-float SDK/sysroot；验收使用 `arm-poky-linux-gnueabi-gcc`。
- 开发板运行时需要 framebuffer、evdev、V4L2、FFmpeg、ALSA、`ntpdate` 和 `hwclock`。

Windows 可以查看源码和文档，但不能替代 `openat/O_NOFOLLOW`、PTY 和 ARM sysroot 的 Linux 验证。

## 直接主机检查

在仓库根目录执行：

```sh
sh scripts/check-host.sh
```

脚本配置独立构建目录、编译根 CMake 目标，然后直接运行 7 个测试程序、串口控制台端到端脚本和 3 个 LVGL 集成测试。它不调用 CTest。成功时最后输出：

```text
all direct host checks passed
```

可使用 `EDGE_CHECK_BUILD_DIR` 指定另一个全新构建目录，使用 `CC` 指定独立测试的 C 编译器。

## 生成完整 LVGL 工程

生成目录必须不存在：

```sh
./scripts/generate-lvgl-hmi.sh /tmp/edge-av-monitor-lvgl-v1.0.0
```

脚本从 `vendor/lvgl-baseline` 复制已验收的 LVGL 9.5.0、字库和原 HMI 资源，再应用 `integrations/lvgl_hmi_lab` 中的协议、录像、Web 和校时实现。它拒绝覆盖已存在目录，防止旧 CMake 缓存混入 Release 构建。

验收基线的 `toolchain-imx6ull.cmake` 记录了原构建主机的 SDK 根目录。若 SDK 安装位置不同，只修改生成工程中的 `SDK_ROOT`，不要改写仓库内的已验收基线；也可以提供一份等价的本机工具链文件。

## ARM Release 交叉编译

```sh
cmake -S /tmp/edge-av-monitor-lvgl-v1.0.0 \
  -B /tmp/edge-av-monitor-lvgl-v1.0.0/build-release \
  -DCMAKE_TOOLCHAIN_FILE=toolchain-imx6ull.cmake \
  -DCMAKE_BUILD_TYPE=Release

cmake --build /tmp/edge-av-monitor-lvgl-v1.0.0/build-release \
  --target lvgl_hmi_lab --parallel
```

即使覆盖层在单配置生成器中默认选择 Release，正式构建仍显式传入 `-DCMAKE_BUILD_TYPE=Release`。

检查目标类型：

```sh
file /tmp/edge-av-monitor-lvgl-v1.0.0/build-release/lvgl_hmi_lab
```

关键输出应包含：

```text
ELF 32-bit LSB executable, ARM, EABI5
```

检查编译参数：

```sh
grep '^C_FLAGS' \
  /tmp/edge-av-monitor-lvgl-v1.0.0/build-release/CMakeFiles/lvgl_hmi_lab.dir/flags.make
```

必须同时包含：

```text
-O3 -DNDEBUG
-march=armv7-a -mthumb -mfpu=neon -mfloat-abi=hard
```

缺少 `-O3 -DNDEBUG` 的产物不是正式验收构建。

## 开发板前置检查

```sh
ls -l /dev/fb0 /dev/input/event1 /dev/ttyUSB0 /dev/video2
ffmpeg -hide_banner -devices 2>/dev/null | grep alsa
arecord -l
```

摄像头麦克风验收设备名为 `plughw:CARD=Camera,DEV=0`。设备节点可能随 USB 枚举变化，部署前应重新确认，不要假设历史编号永远不变。

## 部署与启动

从 Ubuntu 复制产物，示例：

```sh
scp /tmp/edge-av-monitor-lvgl-v1.0.0/build-release/lvgl_hmi_lab \
  root@BOARD_IP:/home/root/lvgl_hmi_lab
```

在开发板执行：

```sh
cd /home/root
chmod +x ./lvgl_hmi_lab
./lvgl_hmi_lab /dev/input/event1
```

启动日志应依次出现 framebuffer、evdev、STM32 串口、录像、校时、报警事件和 Web 服务初始化。MPU6050 未接线时的 `WHO_AM_I failed` 不属于发布阻塞项。

录像和事件保存于：

```text
/root/edge-av-monitor/events
```

登录目录 `/home/root` 与事件目录 `/root` 不是同一路径。

## Web 访问

先用 `ifconfig` 获取开发板当前地址，再从同一可信局域网访问：

```text
http://BOARD_IP:8080/
```

端口 8080 没有认证和 TLS，不得映射到公网。录像下载后可用 `sha256sum` 与开发板原文件比较完整性，再用 VLC 检查原始 MKV。

## 时间配置

系统时区建议持久设置为：

```sh
ln -sf /usr/share/zoneinfo/Asia/Shanghai /etc/localtime
date
```

应用会立即使用 RTC 恢复的系统时间，并在后台、录像空闲时运行 `ntpdate`；成功后执行 `hwclock -w`。可通过 `EDGE_NTP_SERVERS` 指定最多 4 个可信主机名或地址。
