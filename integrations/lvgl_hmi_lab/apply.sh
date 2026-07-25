#!/bin/sh
set -eu

if [ "$#" -ne 2 ]; then
    echo "usage: $0 BASELINE_DIR OUTPUT_DIR" >&2
    exit 2
fi

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repo_root=$(CDPATH= cd -- "${script_dir}/../.." && pwd)
baseline=$(CDPATH= cd -- "$1" && pwd)

output_parent=$(dirname -- "$2")
mkdir -p "$output_parent"
output_parent=$(CDPATH= cd -- "$output_parent" && pwd)
output="${output_parent}/$(basename -- "$2")"

if [ -e "$output" ]; then
    echo "output already exists, refusing to overwrite: $output" >&2
    exit 1
fi

for required in CMakeLists.txt main.c lv_conf.h toolchain-imx6ull.cmake; do
    if [ ! -f "${baseline}/${required}" ]; then
        echo "baseline file missing: ${baseline}/${required}" >&2
        exit 1
    fi
done
for required_dir in src lvgl tools; do
    if [ ! -d "${baseline}/${required_dir}" ]; then
        echo "baseline directory missing: ${baseline}/${required_dir}" >&2
        exit 1
    fi
done

# 只复制可复现源码，避免把旧的本机构建缓存和交叉编译产物带入改进版。
mkdir -p "$output"
cp "${baseline}/main.c" \
   "${baseline}/lv_conf.h" \
   "${baseline}/toolchain-imx6ull.cmake" \
   "$output/"
if [ -f "${baseline}/README.md" ]; then
    cp "${baseline}/README.md" "$output/"
fi
cp -a "${baseline}/src" "$output/src"
cp -a "${baseline}/lvgl" "$output/lvgl"
cp -a "${baseline}/tools" "$output/tools"

cp "${script_dir}/main.c" "$output/main.c"
cp "${script_dir}/CMakeLists.txt" "$output/CMakeLists.txt"
for source in \
    app.c \
    alarm_event_service.c \
    alarm_event_service.h \
    event_log.c \
    event_log.h \
    model.c \
    model.h \
    page_control.c \
    page_home.c \
    page_log.c \
    page_log.h \
    page_video.c \
    page_video.h \
    serial_comm.c \
    serial_comm.h \
    recording_encoder.c \
    recording_encoder.h \
    recording_service.c \
    recording_service.h \
    recording_catalog.c \
    recording_catalog.h \
    v4l2_camera.c \
    v4l2_camera.h \
    web_recording_api.c \
    web_recording_api.h \
    web_monitor_page.c \
    web_monitor_page.h \
    web_monitor_service.c \
    web_monitor_service.h \
    time_sync_service.c \
    time_sync_service.h
do
    cp "${script_dir}/src/${source}" "${output}/src/${source}"
done

mkdir -p "${output}/src/edge"
for source in \
    shared/protocol/av_crc16.c \
    shared/protocol/av_crc16.h \
    shared/protocol/av_protocol.c \
    shared/protocol/av_protocol.h \
    shared/protocol/av_messages.c \
    shared/protocol/av_messages.h \
    linux/core/av_state_store.c \
    linux/core/av_state_store.h \
    linux/services/av_serial_service.c \
    linux/services/av_serial_service.h \
    linux/platform/av_posix_serial.c \
    linux/platform/av_posix_serial.h
do
    cp "${repo_root}/${source}" "${output}/src/edge/"
done

echo "improved LVGL project created: $output"
