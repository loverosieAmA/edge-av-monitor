# i.MX6ULL 串口控制台部署

## Ubuntu 交叉编译

在源码根目录执行：

```sh
cmake -S . -B build-imx6ull \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-imx6ull.cmake \
  -DIMX6ULL_SDK_ROOT=/home/china/Desktop/Y \
  -DEDGE_BUILD_TESTS=OFF \
  -DEDGE_BUILD_TOOLS=OFF \
  -DEDGE_BUILD_LINUX_SERIAL=ON
cmake --build build-imx6ull --target edge_serial_console --parallel
file build-imx6ull/edge_serial_console
```

`file` 必须显示 `ELF 32-bit LSB executable, ARM, EABI5`。如果显示
`x86-64`，不要复制到开发板，因为它使用了错误的编译器。

## 复制到开发板

可以继续使用原项目采用的文件复制方式。使用网络复制时执行：

```sh
printf 'Board IP: '
read -r BOARD_IP
scp build-imx6ull/edge_serial_console \
  "root@${BOARD_IP}:/root/edge_serial_console"
```

## 确认 CH340 设备

阿尔法板的 USB_TTL Type-C 仍然只用于电脑登录控制台。STM32 所连接的
外置 CH340 应显示为 `/dev/ttyUSB0` 或同类节点：

```sh
ls -l /dev/ttyUSB*
```

旧的 `lvgl_hmi_lab` 和新控制台不能同时占用该串口。停止旧程序后执行：

```sh
chmod +x /root/edge_serial_console
/root/edge_serial_console /dev/ttyUSB0
```

## 真机闭环验收

看到连续 `TELEMETRY` 后依次输入：

```text
mode manual
buzzer on
buzzer off
```

预期 `mode` 变为 `manual`，`buzzer` 在 `1` 和 `0` 之间变化，实体蜂鸣器
同步响起和关闭。串口拔出时服务会关闭旧文件描述符并周期重连；退出程序时
先停止串口线程，再释放适配器和状态仓库。
