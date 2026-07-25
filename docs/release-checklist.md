# v1.0.0 发布检查清单

## 源码与隐私

- [ ] `git status --short` 只显示预期内容，发布提交后工作树干净。
- [ ] `progress.md`、`deliverables/`、STM32 `.metadata`、SDK、sysroot 和构建目录均未跟踪。
- [ ] Git 中没有 MKV、`.mkv.part`、PPM、运行日志、ARM 二进制或私人简历。
- [ ] 公开 Markdown 中没有电话号码、私人邮箱、Windows 用户路径、头像或面试私有笔记。

```sh
git diff --check
git ls-files | grep -E '(progress[.]md|[.]metadata/|[.]mkv$|[.]mkv[.]part$|[.]ppm$|[.]log$)' && exit 1 || true
git grep -n -E '(1[3-9][0-9]{9}|[0-9]{8,}@qq[.]com|C:\\Users\\)' -- ':!vendor/**' && exit 1 || true
```

## 许可证

- [ ] 根目录 `LICENSE` 为项目自有代码的 MIT License。
- [ ] `vendor/lvgl-baseline/lvgl/LICENCE.txt` 和 LVGL 版权说明存在。
- [ ] `vendor/lvgl-baseline/src/fonts/OFL.txt` 与字体来源说明存在。
- [ ] CMSIS、STM32 HAL 及其他第三方许可证仍在原目录。

## 自动验证

- [ ] Ubuntu 直接测试通过，最后输出 `all direct host checks passed`。
- [ ] CI 工作流只具有 `contents: read` 权限且不调用 CTest。
- [ ] LVGL 生成脚本能创建全新工程，并拒绝覆盖相同输出目录。
- [ ] ARM Release 构建完成，`file` 显示 ARM 32-bit EABI5。
- [ ] `flags.make` 包含 `-O3 -DNDEBUG -march=armv7-a -mthumb -mfpu=neon -mfloat-abi=hard`。

```sh
sh scripts/check-host.sh
./scripts/generate-lvgl-hmi.sh /tmp/edge-av-monitor-lvgl-v1.0.0
```

## 文档与素材

- [x] Web 录像管理截图可解码且最长边不超过 1600 像素。
- [ ] 补充当前 Release 二进制的最终 LVGL 视频页实板照片；不得使用显示 Debug 约 90% CPU 的旧图。
- [ ] 所有相对 Markdown 链接存在且没有占位符或未解决标记。
- [ ] README 的性能、格式、时长和保留数字都能回溯到实物验收记录。
- [ ] 文档没有声称浏览器播放、认证、远程录像控制、RTSP、转码或数据库索引。

## 开发板回归

- [ ] LVGL 显示、触摸、STM32 遥测和控制正常。
- [ ] `/dev/video2` 的 `640x360 YUYV` 预览正常。
- [ ] 手动、报警、手动+报警录像均正常收尾并带音频。
- [ ] Web 筛选、分页、活动状态、原始 MKV 下载和 SHA256 对比通过。
- [ ] 600 秒自动停止、20 文件保留、PPM 和无正常残留 `.part` 通过。
- [ ] 断网/联网与 RTC/NTP 回归通过，录像计时未受墙上时间改变影响。

## 发布操作

- [ ] 使用最终提交的 `git archive` 创建源码 ZIP，并记录 SHA256。
- [ ] 检查 ZIP 包含公开文档、脚本、基线和许可证，不含私有/生成文件。
- [ ] 人工创建或确认 GitHub 远程仓库。
- [ ] 人工批准后推送分支并合并。
- [ ] 人工批准后创建 `v1.0.0` Release 并上传源码包与 SHA256。
