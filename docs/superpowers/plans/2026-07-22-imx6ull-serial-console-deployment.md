# i.MX6ULL Serial Console Deployment Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Cross-build the existing Linux serial console for i.MX6ULL and provide a reproducible physical telemetry and buzzer-control acceptance path.

**Architecture:** Keep the production console on the existing POSIX serial service and split host-only PTY tools from that target in CMake. Add a repository-owned Yocto SDK toolchain file with an explicit SDK root and fail-fast path validation, then package the committed source for Ubuntu cross compilation.

**Tech Stack:** C11, CMake 3.20+, CTest, POSIX `termios`/`poll`, pthreads, Yocto ARM GCC, i.MX6ULL ARMv7-A hard-float Linux.

## Global Constraints

- Work only on `feature/phase-1-foundation-protocol`; do not begin Phase 1 Task 4.
- Motion remains architecture reference only; copy or link no Motion source.
- Do not change the LVGL baseline or implement ACK timeout/retry in this module.
- Preserve host defaults: tests, simulator, console, and the seven existing tests remain enabled unless explicitly disabled.
- Target builds use `EDGE_BUILD_TESTS=OFF`, `EDGE_BUILD_TOOLS=OFF`, and `EDGE_BUILD_LINUX_SERIAL=ON`.
- The default Yocto SDK root is exactly `/home/china/Desktop/Y`, but callers may override `IMX6ULL_SDK_ROOT`.
- ARM flags remain `-march=armv7-a -mthumb -mfpu=neon -mfloat-abi=hard`.
- Chinese comments explain dependency ownership, platform constraints, resource lifetime, and failure paths rather than translating statements line by line.
- Leave the user-created `stm32/edge_av_stm32/.metadata/` directory untracked and untouched.

---

## File Map

| File | Responsibility |
|---|---|
| `CMakeLists.txt` | Separate host PTY tools from the production Linux serial console and register CMake behavior tests. |
| `tests/cmake/reject_libutil.cmake` | Fail a nested configure if a tools-disabled build still searches for host-only `libutil`. |
| `tests/cmake/test_no_tools_configure.cmake` | Configure the tools-disabled build and assert the dependency boundary. |
| `tests/cmake/test_imx6ull_toolchain_validation.cmake` | Assert that an invalid SDK root fails with a useful toolchain error. |
| `cmake/toolchain-imx6ull.cmake` | Describe the verified Yocto compiler, sysroot, ARM flags, and search policy. |
| `docs/imx6ull-serial-console.md` | Give exact Ubuntu build, target copy, runtime, and physical acceptance commands. |

---

### Task 1: Isolate Host PTY Tools From The Production Console

**Files:**
- Create: `tests/cmake/reject_libutil.cmake`
- Create: `tests/cmake/test_no_tools_configure.cmake`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: existing CMake options `EDGE_BUILD_TESTS` and `EDGE_BUILD_LINUX_SERIAL`.
- Produces: cache option `EDGE_BUILD_TOOLS`, default `ON`.
- Preserves: target `edge_serial_console` whenever `UNIX` and `EDGE_BUILD_LINUX_SERIAL` are true.
- Gates: target `edge_stm32_simulator` and CTest `serial_console_e2e` on `EDGE_BUILD_TOOLS`.

- [ ] **Step 1: Add the failing `libutil` ownership test hook**

Create `tests/cmake/reject_libutil.cmake`:

```cmake
function(find_library variable)
    if(variable STREQUAL "UTIL_LIBRARY")
        message(FATAL_ERROR
            "tools-disabled build unexpectedly searched for libutil")
    endif()

    # 只拦截本项目的 UTIL_LIBRARY；其他 CMake 模块仍需使用原生命令查找系统库。
    _find_library(${ARGV})
endfunction()
```

Create `tests/cmake/test_no_tools_configure.cmake`:

```cmake
if(NOT DEFINED EDGE_SOURCE_DIR OR NOT DEFINED EDGE_BINARY_DIR)
    message(FATAL_ERROR "EDGE_SOURCE_DIR and EDGE_BINARY_DIR are required")
endif()

# 该目录固定在当前测试构建树内，清理不会触碰源码或用户的其他构建目录。
file(REMOVE_RECURSE "${EDGE_BINARY_DIR}")

set(configure_command
    "${CMAKE_COMMAND}"
    -S "${EDGE_SOURCE_DIR}"
    -B "${EDGE_BINARY_DIR}"
    -DEDGE_BUILD_TESTS=OFF
    -DEDGE_BUILD_TOOLS=OFF
    -DEDGE_BUILD_LINUX_SERIAL=ON
    -DUNIX=TRUE
    "-DCMAKE_PROJECT_INCLUDE_BEFORE=${EDGE_SOURCE_DIR}/tests/cmake/reject_libutil.cmake"
)

if(DEFINED EDGE_GENERATOR AND NOT EDGE_GENERATOR STREQUAL "")
    list(APPEND configure_command -G "${EDGE_GENERATOR}")
endif()

execute_process(
    COMMAND ${configure_command}
    RESULT_VARIABLE configure_result
    OUTPUT_VARIABLE configure_stdout
    ERROR_VARIABLE configure_stderr
)

if(NOT configure_result EQUAL 0)
    message(FATAL_ERROR
        "tools-disabled configure failed:\n${configure_stdout}\n${configure_stderr}")
endif()
```

Inside `if(EDGE_BUILD_TESTS)`, register the test before the platform-specific serial tests:

```cmake
add_test(NAME cmake_no_tools_configure
    COMMAND ${CMAKE_COMMAND}
        "-DEDGE_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
        "-DEDGE_BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/no-tools-configure"
        "-DEDGE_GENERATOR=${CMAKE_GENERATOR}"
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_no_tools_configure.cmake
)
```

- [ ] **Step 2: Run the focused test and verify RED**

Run:

```sh
cmake -S . -B build-host -DEDGE_BUILD_TESTS=ON -DEDGE_BUILD_LINUX_SERIAL=ON
cmake --build build-host --parallel
ctest --test-dir build-host -R cmake_no_tools_configure --output-on-failure
```

Expected: `cmake_no_tools_configure` fails and contains
`tools-disabled build unexpectedly searched for libutil`, proving the current
unconditional lookup violates the target-build boundary.

- [ ] **Step 3: Add the minimal build option and narrow `libutil` ownership**

Add beside the existing options in `CMakeLists.txt`:

```cmake
option(EDGE_BUILD_TOOLS "Build host-side development tools" ON)
```

Replace the unconditional UNIX `libutil` lookup with:

```cmake
if(UNIX AND (EDGE_BUILD_TOOLS OR EDGE_BUILD_TESTS))
    # openpty() 只服务模拟器和 PTY 测试，真实串口控制台不应继承这个主机依赖。
    find_library(UTIL_LIBRARY util REQUIRED)
endif()
```

Keep `edge_serial_console` under `if(UNIX)`, and wrap only the simulator:

```cmake
if(EDGE_BUILD_TOOLS)
    add_executable(edge_stm32_simulator
        tools/stm32_simulator.c
    )
    target_link_libraries(edge_stm32_simulator PRIVATE
        edge_protocol
        ${UTIL_LIBRARY}
    )
    edge_enable_warnings(edge_stm32_simulator)
endif()
```

Keep `test_posix_serial` enabled because `EDGE_BUILD_TESTS=ON` guarantees
`UTIL_LIBRARY`, and gate only the simulator-based end-to-end test:

```cmake
if(EDGE_BUILD_TOOLS)
    add_test(NAME serial_console_e2e
        COMMAND sh
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux/test_serial_console.sh
            $<TARGET_FILE:edge_stm32_simulator>
            $<TARGET_FILE:edge_serial_console>
    )
    set_tests_properties(serial_console_e2e PROPERTIES TIMEOUT 10)
endif()
```

- [ ] **Step 4: Verify GREEN and host regressions**

Run:

```sh
cmake -S . -B build-host -DEDGE_BUILD_TESTS=ON -DEDGE_BUILD_TOOLS=ON -DEDGE_BUILD_LINUX_SERIAL=ON
cmake --build build-host --parallel
ctest --test-dir build-host --output-on-failure
```

Expected: the new CMake test and all existing tests pass. Windows reports 7
tests at this point; Linux reports 8 because it also runs the PTY end-to-end
test. The default Linux build still creates both `edge_serial_console` and
`edge_stm32_simulator`.

- [ ] **Step 5: Commit Task 1**

```sh
git add CMakeLists.txt tests/cmake/reject_libutil.cmake \
    tests/cmake/test_no_tools_configure.cmake
git commit -m "build: isolate host PTY tools"
```

---

### Task 2: Add The Validated i.MX6ULL Toolchain And Deployment Guide

**Files:**
- Create: `tests/cmake/test_imx6ull_toolchain_validation.cmake`
- Create: `cmake/toolchain-imx6ull.cmake`
- Create: `docs/imx6ull-serial-console.md`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: cache path `IMX6ULL_SDK_ROOT`.
- Produces: CMake toolchain settings `CMAKE_C_COMPILER`, `CMAKE_CXX_COMPILER`, `CMAKE_SYSROOT`, ARM compile/link flags, and root-path search modes.
- Produces: target executable `build-imx6ull/edge_serial_console`.

- [ ] **Step 1: Add the failing toolchain diagnostic test**

Create `tests/cmake/test_imx6ull_toolchain_validation.cmake`:

```cmake
if(NOT DEFINED EDGE_SOURCE_DIR OR NOT DEFINED EDGE_BINARY_DIR)
    message(FATAL_ERROR "EDGE_SOURCE_DIR and EDGE_BINARY_DIR are required")
endif()

file(REMOVE_RECURSE "${EDGE_BINARY_DIR}")
set(missing_sdk "${EDGE_BINARY_DIR}/missing-sdk")

execute_process(
    COMMAND "${CMAKE_COMMAND}"
        -S "${EDGE_SOURCE_DIR}"
        -B "${EDGE_BINARY_DIR}"
        "-DCMAKE_TOOLCHAIN_FILE=${EDGE_SOURCE_DIR}/cmake/toolchain-imx6ull.cmake"
        "-DIMX6ULL_SDK_ROOT=${missing_sdk}"
        -DEDGE_BUILD_TESTS=OFF
        -DEDGE_BUILD_TOOLS=OFF
        -DEDGE_BUILD_LINUX_SERIAL=ON
    RESULT_VARIABLE configure_result
    OUTPUT_VARIABLE configure_stdout
    ERROR_VARIABLE configure_stderr
)

set(configure_output "${configure_stdout}\n${configure_stderr}")
if(configure_result EQUAL 0)
    message(FATAL_ERROR "invalid SDK root unexpectedly configured successfully")
endif()
if(NOT configure_output MATCHES "i.MX6ULL C compiler not found")
    message(FATAL_ERROR
        "configure did not report the missing compiler:\n${configure_output}")
endif()
```

Register it beside `cmake_no_tools_configure`:

```cmake
add_test(NAME cmake_imx6ull_toolchain_validation
    COMMAND ${CMAKE_COMMAND}
        "-DEDGE_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
        "-DEDGE_BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/invalid-imx6ull-sdk"
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_imx6ull_toolchain_validation.cmake
)
```

- [ ] **Step 2: Run the focused test and verify RED**

Run:

```sh
cmake -S . -B build-host -DEDGE_BUILD_TESTS=ON
cmake --build build-host --parallel
ctest --test-dir build-host -R cmake_imx6ull_toolchain_validation --output-on-failure
```

Expected: failure because `cmake/toolchain-imx6ull.cmake` does not exist, and
the output does not yet contain `i.MX6ULL C compiler not found`.

- [ ] **Step 3: Implement the repository-owned toolchain file**

Create `cmake/toolchain-imx6ull.cmake`:

```cmake
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)

set(IMX6ULL_SDK_ROOT "/home/china/Desktop/Y" CACHE PATH
    "Root of the installed i.MX6ULL Yocto SDK")

set(_IMX6ULL_HOST_SYSROOT
    "${IMX6ULL_SDK_ROOT}/sysroots/x86_64-pokysdk-linux")
set(_IMX6ULL_TARGET_SYSROOT
    "${IMX6ULL_SDK_ROOT}/sysroots/cortexa7hf-neon-poky-linux-gnueabi")
set(_IMX6ULL_TOOLCHAIN_DIR
    "${_IMX6ULL_HOST_SYSROOT}/usr/bin/arm-poky-linux-gnueabi")
set(_IMX6ULL_COMPILER_PREFIX
    "${_IMX6ULL_TOOLCHAIN_DIR}/arm-poky-linux-gnueabi")

if(NOT EXISTS "${_IMX6ULL_COMPILER_PREFIX}-gcc")
    message(FATAL_ERROR
        "i.MX6ULL C compiler not found: ${_IMX6ULL_COMPILER_PREFIX}-gcc")
endif()
if(NOT IS_DIRECTORY "${_IMX6ULL_TARGET_SYSROOT}")
    message(FATAL_ERROR
        "i.MX6ULL target sysroot not found: ${_IMX6ULL_TARGET_SYSROOT}")
endif()

set(CMAKE_C_COMPILER "${_IMX6ULL_COMPILER_PREFIX}-gcc")
set(CMAKE_CXX_COMPILER "${_IMX6ULL_COMPILER_PREFIX}-g++")
set(CMAKE_SYSROOT "${_IMX6ULL_TARGET_SYSROOT}")

# 这些参数必须与目标根文件系统的 hard-float ABI 一致，否则程序会在装载前失败。
set(_IMX6ULL_ARCH_FLAGS
    "-march=armv7-a -mthumb -mfpu=neon -mfloat-abi=hard")
set(CMAKE_C_FLAGS_INIT "${_IMX6ULL_ARCH_FLAGS}")
set(CMAKE_CXX_FLAGS_INIT "${_IMX6ULL_ARCH_FLAGS}")
set(CMAKE_EXE_LINKER_FLAGS_INIT "${_IMX6ULL_ARCH_FLAGS}")

set(CMAKE_FIND_ROOT_PATH "${_IMX6ULL_TARGET_SYSROOT}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
```

- [ ] **Step 4: Verify the diagnostic test turns GREEN**

Run:

```sh
cmake -S . -B build-host -DEDGE_BUILD_TESTS=ON
cmake --build build-host --parallel
ctest --test-dir build-host -R cmake_imx6ull_toolchain_validation --output-on-failure
```

Expected: the test passes because the missing SDK is rejected with the exact
compiler path instead of falling through to a native compiler.

- [ ] **Step 5: Add the Chinese deployment guide**

Create `docs/imx6ull-serial-console.md` with these sections and commands:

````markdown
# i.MX6ULL 串口控制台部署

## Ubuntu 交叉编译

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
````

- [ ] **Step 6: Run the complete host verification**

Run:

```sh
cmake -S . -B build-host -DEDGE_BUILD_TESTS=ON -DEDGE_BUILD_TOOLS=ON -DEDGE_BUILD_LINUX_SERIAL=ON
cmake --build build-host --parallel
ctest --test-dir build-host --output-on-failure
git diff --check
```

Expected: Windows reports 8 passing tests and Linux reports 9. The difference
is the Linux-only PTY end-to-end test. `git diff --check` prints no output.

- [ ] **Step 7: Commit Task 2**

```sh
git add CMakeLists.txt cmake/toolchain-imx6ull.cmake \
    tests/cmake/test_imx6ull_toolchain_validation.cmake \
    docs/imx6ull-serial-console.md
git commit -m "build: add i.MX6ULL console cross build"
```

---

### Task 3: Package And Perform The Physical Acceptance Check

**Files:**
- Produce outside Git: `E:/edge-av-monitor-workspace/tmp/edge-av-monitor-imx6ull.zip`

**Interfaces:**
- Consumes: committed `feature/phase-1-foundation-protocol` source.
- Produces: clean source archive for the Ubuntu build host and, after cross compilation, `/root/edge_serial_console` on i.MX6ULL.

- [ ] **Step 1: Create a clean source archive**

Run on Windows:

```powershell
git archive --format=zip `
  --output=E:/edge-av-monitor-workspace/tmp/edge-av-monitor-imx6ull.zip `
  HEAD
Get-FileHash E:/edge-av-monitor-workspace/tmp/edge-av-monitor-imx6ull.zip `
  -Algorithm SHA256
```

Expected: the ZIP contains only committed files, so CubeIDE `.metadata`, host
build directories, and binaries cannot leak into the Ubuntu source tree.

- [ ] **Step 2: Cross-build on Ubuntu and verify ELF architecture**

Extract the archive, enter its root, and run the commands from
`docs/imx6ull-serial-console.md`.

Expected: CMake builds `edge_serial_console`; `file` reports ARM EABI5 with
interpreter `/lib/ld-linux-armhf.so.3` or an equivalent hard-float ARM loader.

- [ ] **Step 3: Copy and run on i.MX6ULL**

Use the documented copy command or the user's existing transfer method, then
run:

```sh
ls -l /dev/ttyUSB*
chmod +x /root/edge_serial_console
/root/edge_serial_console /dev/ttyUSB0
```

Expected: `STM32 ONLINE` followed by a `TELEMETRY` line every 500 ms.

- [ ] **Step 4: Verify reverse control**

Enter:

```text
mode manual
buzzer on
buzzer off
```

Expected: telemetry reports manual mode and both buzzer states, and the physical
buzzer follows the commands. Stop here and report the observed output; do not
begin ACK retry or LVGL integration automatically.
