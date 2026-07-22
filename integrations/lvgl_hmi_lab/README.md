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
  -DCMAKE_TOOLCHAIN_FILE=toolchain-imx6ull.cmake
cmake --build build-improved --target lvgl_hmi_lab --parallel
```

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
