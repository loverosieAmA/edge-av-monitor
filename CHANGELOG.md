# Changelog

All notable changes to this project are documented in this file.

## Unreleased

- No unreleased changes.

## 1.0.0 - 2026-07-25

- Added the shared CRC16 binary UART protocol, typed telemetry/control messages, STM32 command processing, and Linux serial service.
- Integrated STM32 telemetry and controls into the LVGL HMI on i.MX6ULL.
- Added V4L2 preview, alarm snapshots, event logs, manual/alarm audio-video MKV recording, session merging, atomic finalization, and retention limits.
- Added the trusted-LAN Web monitor, recording catalog, filtering, pagination, active-recording state, and bounded raw MKV downloads.
- Added asynchronous NTP/RTC synchronization that avoids changing wall time during recording.
- Added direct host checks, reproducible LVGL generation, ARM Release build documentation, and real-board acceptance evidence.
