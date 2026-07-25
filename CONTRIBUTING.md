# Contributing

## Development Rules

- Keep project-owned C code compatible with C11 and the existing ownership boundaries.
- Build new or modified host code with `-Wall -Wextra -Werror`.
- Run `sh scripts/check-host.sh` on Ubuntu; tests are executed directly and must not rely on CTest.
- Regenerate the HMI through `scripts/generate-lvgl-hmi.sh`; do not modify the tested baseline in place.
- Verify the ARM target in Release mode with `-O3 -DNDEBUG`, ARMv7-A, Thumb, NEON, and hard-float flags.
- Preserve all LVGL, CMSIS, STM32 HAL, font, and other third-party license files.
- Keep build trees, SDKs, sysroots, IDE metadata, recordings, screenshots from private devices, event logs, and personal career documents out of Git.

## Change Workflow

1. Explain the behavior and ownership impact in the issue or pull request.
2. Add or update a focused test before changing behavior.
3. Run the direct host checks and relevant ARM build.
4. For hardware-facing changes, record the board, device nodes, command, and observed result.
5. Update the protocol, recording, deployment, or troubleshooting document when its contract changes.

## Pull Requests

Keep commits scoped and reviewable. A pull request should state what was
verified on Ubuntu and what was verified on the i.MX6ULL board. Never report a
Debug result as Release evidence or an extension idea as an implemented feature.
