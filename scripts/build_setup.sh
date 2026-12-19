#!/usr/bin/env bash
# Produce setup hosts even in a worktree with locally generated game code.
set -euo pipefail
cd "$(dirname "$0")/.."
tag=${1:?platform required}
jobs=${BUILD_JOBS:-$(nproc)}
compiler=()
case "$tag" in
    windows-x64)
        work="${2:-build/windows-setup}"
        emit=build/windows-emitters
        if [[ -n "${TOOLCHAIN_FILE:-}" || "$(uname -s)" == Linux ]]; then
            compiler+=("-DCMAKE_TOOLCHAIN_FILE=${TOOLCHAIN_FILE:-$PWD/psxrecomp/cmake/toolchain-mingw-w64.cmake}")
        fi ;;
    linux-x64)
        if [[ ${AC1_JAMMY_BUILD:-0} != 1 ]]; then
            exec scripts/build_linux_packages.sh tar "${2:-}"
        fi
        work="${2:-build/appimage-setup}"; emit=build-recompiler ;;
    *) exit 2 ;;
esac
args=(-S . -B "$work" -G Ninja -DCMAKE_BUILD_TYPE=Release -DPSXRECOMP_FORCE_SETUP_HOST=ON
    -DPSXRECOMP_REQUIRE_GAME_C=OFF -DPSX_SETUP_WIZARD=ON -DPSX_ENABLE_VULKAN=ON)
[[ "$tag" == windows-x64 ]] && args+=(-DPSX_SDL3_FETCH=ON)
if [[ -n "${PSX_SDL3_SOURCE_DIR:-}" ]]; then args+=(-DPSX_SDL3_FETCH=ON "-DFETCHCONTENT_SOURCE_DIR_SDL3=$PSX_SDL3_SOURCE_DIR"); fi
cmake "${args[@]}" "${compiler[@]}"
for target in psx-armored-core psx-project-phantasma psx-master-of-arena psx-launcher; do
    cmake --build "$work" --target "$target" -j"$jobs"
done
cmake -S psxrecomp/recompiler -B "$emit" -G Ninja -DCMAKE_BUILD_TYPE=Release -DPSXRECOMP_STATIC_CLI=ON "${compiler[@]}"
cmake --build "$emit" --target psxrecomp-game psxrecomp-bios chdr -j"$jobs"
scripts/package_release.sh "$work" "$tag"
