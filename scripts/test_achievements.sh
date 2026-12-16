#!/usr/bin/env bash
# Run after building the Linux AC1 target. Optional argument is a local CUE.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
build="$root/build/linux"
objects="$build/CMakeFiles/psx-armored-core.dir/psxrecomp/runtime/src"
deps=$(sed -n 's/^FETCHCONTENT_BASE_DIR:PATH=//p' "$build/CMakeCache.txt")/psx_libchdr-build
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
disc=()
if [[ $# -gt 0 ]]; then disc+=("$(realpath "$1")"); fi
cd "$tmp"
c++ -std=c++17 -I"$root/psxrecomp/runtime/include" "$root/scripts/test_achievements.cpp" \
    "$objects"/{iso_reader,cue_sheet}.cpp.o "$build/launcher/ra/libac1_ra.a" \
    "$deps/libchdr-static.a" "$deps"/deps/*/*.a -lcurl -pthread -o ./test
HOME="$tmp" XDG_CONFIG_HOME="$tmp" AC1_ISOLATED_TEST=1 ./test "${disc[@]}"
