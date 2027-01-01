#!/usr/bin/env bash
# Stock renderer checks on synthetic packets, without a disc or desktop.
set -eu
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export PYTHONDONTWRITEBYTECODE=1
rt=psxrecomp/runtime
"${CC:-cc}" -O2 -ffunction-sections -fdata-sections -I"$rt/include" -I"$rt/src" \
    "$rt/tests/test_native_wide_projection.c" "$rt/src/psx_video_timing.c" "$rt/src/gpu_timeline.c" \
    -Wl,--gc-sections -lm -o "$work/projection"
"$work/projection"
python3 scripts/test_vk_copy.py
python3 scripts/test_unity_pgxp.py
