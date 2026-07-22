# i.MX6ULL Serial Console Deployment Design

## Goal

Build the existing `edge_serial_console` for the i.MX6ULL Yocto runtime and
prove the first real Linux-to-STM32 control loop over the CH340 USB serial
adapter. The target result is:

- Linux prints the STM32 telemetry sent every 500 ms.
- `mode manual` changes the STM32 to manual mode.
- `buzzer on` and `buzzer off` control the physical buzzer.

This module does not integrate LVGL, add command retry, or begin Phase 1 Task 4.

## Decision

The repository will contain its own configurable i.MX6ULL CMake toolchain file.
It will preserve the compiler, sysroot, CPU, FPU, and hard-float settings from
the verified original project while accepting `IMX6ULL_SDK_ROOT` as a cache
setting. Its default remains `/home/china/Desktop/Y`, matching the user's
current Ubuntu SDK layout.

This is preferred to reusing the original project's toolchain file because the
new implementation must be independently reproducible. Calling the cross
compiler directly was rejected because it would duplicate CMake's source and
link dependency knowledge.

## Build Boundaries

Add `EDGE_BUILD_TOOLS`, enabled by default for host development. With this
option disabled, CMake still builds `edge_serial_console`, but does not build
the pseudo-STM32 simulator.

`libutil` owns the host-only `openpty()` dependency. The real POSIX serial
transport and console do not use it. CMake must therefore search for and link
`libutil` only when building the simulator or PTY-based host tests. This keeps
the target build free of an irrelevant host testing dependency.

The production target build uses:

```sh
cmake -S . -B build-imx6ull \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-imx6ull.cmake \
  -DIMX6ULL_SDK_ROOT=/home/china/Desktop/Y \
  -DEDGE_BUILD_TESTS=OFF \
  -DEDGE_BUILD_TOOLS=OFF \
  -DEDGE_BUILD_LINUX_SERIAL=ON
cmake --build build-imx6ull --target edge_serial_console --parallel
```

The toolchain file will fail during configuration with a concrete path in the
error message when the compiler or sysroot is missing. This prevents an
accidental native x86 build from being mistaken for a target binary.

## TDD And Verification

The red test configures the Linux build with tools disabled and makes the
`libutil` lookup unavailable. The current build must fail because it searches
for `libutil` unconditionally. The minimal implementation adds the tools option
and narrows ownership of the dependency; the same configuration must then
succeed and build `edge_serial_console` without building the simulator.

Host regression tests must remain green. The Ubuntu cross build is then checked
with `file`; the executable must report 32-bit ARM, EABI5, hard-float compatible
Linux rather than x86-64.

## Deployment And Runtime

Copy only `build-imx6ull/edge_serial_console` to `/root/edge_serial_console` on
the i.MX6ULL board. The existing LVGL baseline program must not use the serial
port at the same time because a TTY has one active owner for this test.

On the board, identify the CH340 device under `/dev/ttyUSB*`, then run:

```sh
chmod +x /root/edge_serial_console
/root/edge_serial_console /dev/ttyUSB0
```

The existing serial service owns the file descriptor in its worker thread. A
disconnect closes the descriptor and enters the existing reconnect path; the
console and state store are destroyed only after that thread has stopped.

The physical acceptance sequence is:

```text
mode manual
buzzer on
buzzer off
```

Success requires corresponding ACK/telemetry state changes and observable
buzzer output. ACK timeout and retry remain a later isolated module.
