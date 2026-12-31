#!/bin/sh
# Builds the launcher and all three games for Linux and Windows (MinGW cross-compile).
# Usage: ./scripts/build.sh [linux|windows|all]   (default: all)
# Build and run in build/linux and build/windows.
set -eu

ROOT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
TARGETS="psx-armored-core psx-project-phantasma psx-master-of-arena psx-launcher"
CPU_COUNT=$(nproc)
JOBS=${BUILD_JOBS:-$((CPU_COUNT > 2 ? CPU_COUNT - 2 : 1))}
RUNTIME_IPO=${PSX_RUNTIME_IPO:-ON}
if [ "$CPU_COUNT" -gt 1 ] && command -v taskset >/dev/null 2>&1; then
    BUILD_CPUSET=${BUILD_CPUSET:-"0-$((CPU_COUNT > 2 ? CPU_COUNT - 3 : 0))"}
else
    BUILD_CPUSET=${BUILD_CPUSET:-}
fi

build_with_limits() {
    if [ -n "$BUILD_CPUSET" ]; then
        taskset -c "$BUILD_CPUSET" "$@"
    else
        "$@"
    fi
}

# One target at a time: their shared asset staging races when linked in parallel.
build_targets() {
    for t in $TARGETS; do
        build_with_limits cmake --build "$1" --target "$t" -j"$JOBS"
    done
}

ensure_emitters() {
    cmake -S "$ROOT_DIR/psxrecomp/recompiler" -B "$ROOT_DIR/build-recompiler" \
        -G Ninja -DCMAKE_BUILD_TYPE=Release
    build_with_limits cmake --build "$ROOT_DIR/build-recompiler" \
        --target psxrecomp-game psxrecomp-bios -j"$JOBS"
}

build_linux() {
    work="${AC1RECOMP_BUILD_DIR:-$ROOT_DIR/build/linux}"
    cmake -S "$ROOT_DIR" -B "$work" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DPSXRECOMP_REQUIRE_GAME_C="${AC1RECOMP_REQUIRE_GAME_C:-OFF}" \
        -DPSX_NATIVE_STATIC_CALLS=ON -DPSX_NATIVE_TAIL_CHAINS=ON \
        -DPSX_RUNTIME_IPO="$RUNTIME_IPO"
    build_targets "$work"
    BUILD_JOBS="$JOBS" python3 "$ROOT_DIR/scripts/stage_overlay_toolchain.py" "$work"
}

build_windows() {
    set --
    toolchain=${TOOLCHAIN_FILE:-}
    if [ -z "$toolchain" ] && [ "$(uname -s)" = Linux ]; then
        toolchain="$ROOT_DIR/psxrecomp/cmake/toolchain-mingw-w64.cmake"
    fi
    if [ -n "$toolchain" ]; then set -- "-DCMAKE_TOOLCHAIN_FILE=$toolchain"; fi
    work="${AC1RECOMP_WINDOWS_DIR:-$ROOT_DIR/build/windows}"
    cmake -S "$ROOT_DIR" -B "$work" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DPSXRECOMP_REQUIRE_GAME_C="${AC1RECOMP_REQUIRE_GAME_C:-OFF}" \
        -DPSX_NATIVE_STATIC_CALLS=ON -DPSX_NATIVE_TAIL_CHAINS=ON \
        -DPSX_RUNTIME_IPO="$RUNTIME_IPO" -DPSX_SDL3_FETCH=ON \
        "$@"
    build_targets "$work"
    dll_dir=/usr/x86_64-w64-mingw32/bin
    if [ -z "$toolchain" ]; then dll_dir=$(dirname "$(command -v gcc)"); fi
    for dll in libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll; do
        [ -f "$dll_dir/$dll" ] && cp "$dll_dir/$dll" "$work/"
    done
    emit="$ROOT_DIR/build/windows-emitters"
    cmake -S "$ROOT_DIR/psxrecomp/recompiler" -B "$emit" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DPSXRECOMP_STATIC_CLI=ON "$@"
    build_with_limits cmake --build "$emit" --target psxrecomp-game psxrecomp-bios -j"$JOBS"
    python3 -B "$ROOT_DIR/psxrecomp/tools/release_stage.py" stage-toolchain --platform win \
        --stage "$work" --recomp-dir "$emit" --recomp-tools "$ROOT_DIR/psxrecomp/tools" \
        --recomp-include "$ROOT_DIR/psxrecomp/runtime/include" --dl-cache "$ROOT_DIR/.cache/overlay-toolchain"
    cmp "$work/psxrecomp_codegen_include/overlay_codegen_hash.h" "$work/overlay_toolchain/include/overlay_codegen_hash.h"
}

case "${1:-all}" in
    linux|windows|all) ensure_emitters ;;
    *) echo "usage: $0 [linux|windows|all]" >&2; exit 2 ;;
esac

case "${1:-all}" in
    linux) build_linux ;;
    windows) build_windows ;;
    all) build_linux; build_windows ;;
esac
