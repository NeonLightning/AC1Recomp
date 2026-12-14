#!/bin/sh
# Builds the launcher and all three games for Linux and Windows (MinGW cross-compile).
# Usage: ./build.sh [linux|windows|all]   (default: all)
# Outputs: build-linux/ (Linux) and build-windows/ (Windows), runnable files only.
# CMake/Ninja state stays in build/linux and build/windows.
set -eu

ROOT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
TARGETS="psx-armored-core psx-project-phantasma psx-master-of-arena psx-launcher"
JOBS=${BUILD_JOBS:-$(nproc)}

# One target at a time: their shared asset staging races when linked in parallel.
build_targets() {
    for t in $TARGETS; do
        cmake --build "$1" --target "$t" -j"$JOBS"
    done
}

# Only runnable files go to the output dir.
stage() (
    src=$1 dest=$2
    set --
    mkdir -p "$dest"
    # A verified local PGO build can use a different compiler from CMake.
    # Preserve it only while its binary and source inputs still match.
    if [ "$(realpath "$dest")" = "$ROOT_DIR/build-linux" ] &&
       [ -f "$ROOT_DIR/.cache/speedup/current/inputs.sha256" ] &&
       (cd "$ROOT_DIR" && sha256sum --quiet -c .cache/speedup/current/inputs.sha256); then
        echo "Keeping verified optimized AC1"
        set -- --exclude=/AC1 --exclude=/AC1.execution.json
    fi
    rsync -a --prune-empty-dirs "$@" \
        --exclude='/assets/psxrecomp.*' --exclude='/assets/img/brand_*.tga' --exclude='/assets/img/flags.png' \
        --exclude='/psx_execution/' --exclude='launcher-window.ini' --exclude='input.ini' --exclude='keybinds.ini' \
        --exclude='/settings.toml' --exclude='/launcher.ini' --exclude='/mods/state.toml' \
        --exclude='/saves/' --exclude='/cache/' --exclude='/games/*/settings.toml' \
        --exclude='CMakeFiles/' --exclude='CMakeCache.txt' --exclude='build.ninja' \
        --exclude='cmake_install.cmake' --exclude='.ninja_*' --exclude='*_vkgen/' \
        --exclude='*.a' --exclude='*.c' --exclude='*.rc' --exclude='*_generated_sources.txt' \
        --exclude='psx_mod_catalog_*.txt' --exclude='psxrecomp_*.txt' \
        --exclude='Testing/' --exclude='CTestTestfile.cmake' --exclude='_deps/' \
        "$src"/ "$dest"/
    rm -f "$dest/assets/psxrecomp.png" "$dest/assets/img/brand_mark.tga" \
        "$dest/assets/img/brand_psx.tga" "$dest/assets/img/flags.png"
)

ensure_emitters() {
    cmake -S "$ROOT_DIR/psxrecomp/recompiler" -B "$ROOT_DIR/build-recompiler" \
        -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build "$ROOT_DIR/build-recompiler" \
        --target psxrecomp-game psxrecomp-bios -j"$JOBS"
}

build_linux() {
    work="${AC1RECOMP_WORK_DIR:-$ROOT_DIR/build/linux}"
    out="${AC1RECOMP_BUILD_DIR:-$ROOT_DIR/build-linux}"
    cmake -S "$ROOT_DIR" -B "$work" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DPSXRECOMP_REQUIRE_GAME_C="${AC1RECOMP_REQUIRE_GAME_C:-OFF}" \
        -DPSX_NATIVE_STATIC_CALLS=ON -DPSX_NATIVE_TAIL_CHAINS=ON \
        -DPSX_RUNTIME_IPO=ON
    build_targets "$work"
    stage "$work" "$out"
    python3 "$ROOT_DIR/scripts/stage_overlay_toolchain.py" "$out"
}

build_windows() {
    set --
    toolchain=${TOOLCHAIN_FILE:-}
    if [ -z "$toolchain" ] && [ "$(uname -s)" = Linux ]; then
        toolchain="$ROOT_DIR/psxrecomp/cmake/toolchain-mingw-w64.cmake"
    fi
    if [ -n "$toolchain" ]; then set -- "-DCMAKE_TOOLCHAIN_FILE=$toolchain"; fi
    work="${AC1RECOMP_WINDOWS_WORK_DIR:-$ROOT_DIR/build/windows}"
    out="${AC1RECOMP_WINDOWS_DIR:-$ROOT_DIR/build-windows}"
    cmake -S "$ROOT_DIR" -B "$work" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DPSXRECOMP_REQUIRE_GAME_C="${AC1RECOMP_REQUIRE_GAME_C:-OFF}" \
        -DPSX_NATIVE_STATIC_CALLS=ON -DPSX_NATIVE_TAIL_CHAINS=ON \
        -DPSX_RUNTIME_IPO=ON -DPSX_SDL3_FETCH=ON \
        "$@"
    build_targets "$work"
    stage "$work" "$out"
    dll_dir=/usr/x86_64-w64-mingw32/bin
    if [ -z "$toolchain" ]; then dll_dir=$(dirname "$(command -v gcc)"); fi
    for dll in libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll; do
        [ -f "$dll_dir/$dll" ] && cp "$dll_dir/$dll" "$out/"
    done
    emit="$ROOT_DIR/build/windows-emitters"
    cmake -S "$ROOT_DIR/psxrecomp/recompiler" -B "$emit" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DPSXRECOMP_STATIC_CLI=ON "$@"
    cmake --build "$emit" --target psxrecomp-game psxrecomp-bios -j"$JOBS"
    python3 -B "$ROOT_DIR/psxrecomp/tools/release_stage.py" stage-toolchain --platform win \
        --stage "$out" --recomp-dir "$emit" --recomp-tools "$ROOT_DIR/psxrecomp/tools" \
        --recomp-include "$ROOT_DIR/psxrecomp/runtime/include" --dl-cache "$ROOT_DIR/.cache/overlay-toolchain"
    cmp "$work/psxrecomp_codegen_include/overlay_codegen_hash.h" "$out/overlay_toolchain/include/overlay_codegen_hash.h"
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
