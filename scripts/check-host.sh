#!/bin/sh
set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repo_root=$(CDPATH= cd -- "${script_dir}/.." && pwd)
build_dir=${EDGE_CHECK_BUILD_DIR:-"${repo_root}/.cache/host-check"}
cc_bin=${CC:-cc}

cmake -S "$repo_root" -B "$build_dir" \
    -DEDGE_BUILD_TESTS=ON \
    -DEDGE_BUILD_LINUX_SERIAL=ON \
    -DEDGE_BUILD_TOOLS=ON
cmake --build "$build_dir" --parallel

for test_binary in \
    test_crc16 \
    test_protocol \
    test_messages \
    test_stm32_commands \
    test_linux_serial \
    test_console_commands \
    test_posix_serial
do
    "$build_dir/$test_binary"
done

sh "$repo_root/tests/linux/test_serial_console.sh" \
    "$build_dir/edge_stm32_simulator" \
    "$build_dir/edge_serial_console"

"$cc_bin" -std=c11 -Wall -Wextra -Werror -pthread \
    -I"$repo_root/integrations/lvgl_hmi_lab/src" \
    "$repo_root/integrations/lvgl_hmi_lab/tests/test_recording_catalog.c" \
    "$repo_root/integrations/lvgl_hmi_lab/src/recording_catalog.c" \
    -o "$build_dir/test_recording_catalog_direct"
"$build_dir/test_recording_catalog_direct"

"$cc_bin" -std=c11 -Wall -Wextra -Werror \
    -I"$repo_root/integrations/lvgl_hmi_lab/src" \
    "$repo_root/integrations/lvgl_hmi_lab/tests/test_web_recording_api.c" \
    "$repo_root/integrations/lvgl_hmi_lab/src/web_recording_api.c" \
    -o "$build_dir/test_web_recording_api_direct"
"$build_dir/test_web_recording_api_direct"

"$cc_bin" -std=c11 -Wall -Wextra -Werror -pthread \
    -I"$repo_root/integrations/lvgl_hmi_lab/src" \
    "$repo_root/integrations/lvgl_hmi_lab/tests/test_time_sync_policy.c" \
    "$repo_root/integrations/lvgl_hmi_lab/src/time_sync_service.c" \
    -o "$build_dir/test_time_sync_policy_direct"
"$build_dir/test_time_sync_policy_direct"

printf '%s\n' 'all direct host checks passed'
