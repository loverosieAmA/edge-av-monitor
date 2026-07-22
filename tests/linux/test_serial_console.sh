#!/bin/sh
set -eu

simulator=$1
console=$2
work_dir=$(mktemp -d)
simulator_pid=

cleanup()
{
    if [ -n "$simulator_pid" ]; then
        kill "$simulator_pid" 2>/dev/null || true
        wait "$simulator_pid" 2>/dev/null || true
    fi
    rm -rf "$work_dir"
}
trap cleanup EXIT INT TERM

"$simulator" >"$work_dir/simulator.log" 2>&1 &
simulator_pid=$!

attempt=0
pty=
while [ "$attempt" -lt 40 ]; do
    pty=$(sed -n 's/^PTY=//p' "$work_dir/simulator.log" | head -n 1)
    if [ -n "$pty" ]; then
        break
    fi
    sleep 0.05
    attempt=$((attempt + 1))
done

test -n "$pty"

(
    sleep 1
    printf 'mode manual\n'
    sleep 0.2
    printf 'buzzer on\n'
    sleep 0.5
    printf 'quit\n'
) | "$console" "$pty" >"$work_dir/console.log" 2>&1

grep -q '^TELEMETRY ' "$work_dir/console.log"
grep -q '^QUEUED mode manual' "$work_dir/console.log"
grep -q '^QUEUED buzzer on' "$work_dir/console.log"
grep -q 'SIM COMMAND type=0x10 .*status=0' "$work_dir/simulator.log"
grep -q 'SIM COMMAND type=0x11 .*status=0' "$work_dir/simulator.log"
