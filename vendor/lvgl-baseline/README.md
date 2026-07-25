# Tested LVGL HMI Baseline

This directory contains the unchanged base HMI resources and the exact LVGL
9.5.0 source snapshot used for the i.MX6ULL acceptance build. Project-specific
protocol, recording, Web, and time-sync code remains under `integrations/`,
`shared/`, and `linux/` and is applied by `scripts/generate-lvgl-hmi.sh`.

Do not replace the LVGL snapshot without repeating the ARM Release build and
real-board display, touch, camera, and recording checks. Third-party license
files inside `lvgl/` remain authoritative for LVGL code.

The generated Chinese fonts under `src/fonts/` are derived from Noto Sans CJK
SC. Their source and SIL Open Font License notice are kept beside the generated
font files.
