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
