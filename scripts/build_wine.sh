#!/usr/bin/env bash
# Private, playable developer build for the multiplayer test checkout.
set -eu
cd "$(dirname "$0")/.."
if [[ ! -f games/armored-core/generated/SCUS_941.82_dispatch.c ]]; then
    echo "Generate the US Armored Core sources from your disc first." >&2
    exit 1
fi
cmake -G Ninja -S . -B build/windows \
    -DCMAKE_TOOLCHAIN_FILE="$PWD/psxrecomp/cmake/toolchain-mingw-w64.cmake" \
    -DCMAKE_BUILD_TYPE=Release \
    -DPSX_NATIVE_STATIC_CALLS=ON \
    -DPSX_NATIVE_TAIL_CHAINS=ON \
    -DPSXRECOMP_REQUIRE_GAME_C=OFF \
    -DPSX_ENABLE_VULKAN=ON \
    -DPSX_SDL3_FETCH=ON \
    -DPSX_STATIC_RUNTIME=ON \
    -DPSX_RUNTIME_IPO=OFF
ninja -C build/windows -j"${JOBS:-6}" psx-armored-core psx-launcher
for dll in libstdc++-6.dll libgcc_s_seh-1.dll libwinpthread-1.dll; do
    cp "/usr/x86_64-w64-mingw32/bin/$dll" build/windows/
done
# The Windows launcher runs the link helper inside Wine.
if [[ ! -f build/windows/overlay_toolchain/python/python.exe ]]; then
    python3 -B - <<'PY'
from pathlib import Path
import sys
sys.path.insert(0, "psxrecomp/tools")
import release_stage as stage

pins = stage.TOOLCHAIN_PINS["win"]
cache = Path(".cache/overlay-toolchain")
cache.mkdir(parents=True, exist_ok=True)
url = pins["python_url"]
archive = stage.get_pinned_archive(url, pins["python_sha256"], str(cache / Path(url).name))
stage._extract_zip(archive, "build/windows/overlay_toolchain/python")
PY
fi
