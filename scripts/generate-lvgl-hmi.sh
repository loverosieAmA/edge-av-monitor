#!/bin/sh
set -eu

if [ "$#" -ne 1 ]; then
    echo "usage: $0 OUTPUT_DIR" >&2
    exit 2
fi

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repo_root=$(CDPATH= cd -- "${script_dir}/.." && pwd)

exec "${repo_root}/integrations/lvgl_hmi_lab/apply.sh" \
    "${repo_root}/vendor/lvgl-baseline" \
    "$1"
