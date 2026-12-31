#!/usr/bin/env bash
# Build a self-contained first-run setup AppImage. Its writable source tree,
# generated game C, build products, cache, settings, cards and selected disc
# paths all live under XDG_CONFIG_HOME/ACRecomp (default ~/.config/ACRecomp).
# Usage: scripts/build_appimage.sh [setup-build-dir] [output.AppImage]
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
if [[ ${AC1_JAMMY_BUILD:-0} != 1 ]]; then
  exec "$ROOT/scripts/build_linux_packages.sh" appimage "$@"
fi
BUILD_DIR="${1:-build/appimage-setup}"
VERSION="$(tr -d '[:space:]' <"${ROOT}/VERSION")"
if [[ -n "${RELEASE_VERSION:-}" ]]; then VERSION="${RELEASE_VERSION}"; fi
NAME="armored-core-recomp-${VERSION}-linux-x64-setup"
OUTPUT="${2:-${ROOT}/dist/AC1Recomp-${VERSION}-x86_64.AppImage}"
JOBS="${BUILD_JOBS:-$(nproc)}"
case "${AC1RECOMP_PREVIEW:-0}" in
  0|1) ;;
  *) echo 'AC1RECOMP_PREVIEW must be 0 or 1 inside the builder' >&2; exit 2 ;;
esac
cd "${ROOT}"
if [[ -e "$OUTPUT" || -L "$OUTPUT" || -e "$OUTPUT.sha256" || -L "$OUTPUT.sha256" ]]; then
  echo "Choose a fresh output path for $OUTPUT and its checksum" >&2
  exit 1
fi
cmake -S . -B "${BUILD_DIR}" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DPSX_ENABLE_VULKAN=ON \
  -DPSXRECOMP_REQUIRE_GAME_C=OFF -DPSXRECOMP_FORCE_SETUP_HOST=ON \
  -DPSX_SETUP_WIZARD=ON
for target in psx-armored-core psx-project-phantasma psx-master-of-arena psx-launcher; do
  cmake --build "${BUILD_DIR}" --target "${target}" -j"${JOBS}"
done

cmake -S psxrecomp/recompiler -B build-recompiler -G Ninja \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-recompiler --target psxrecomp-game psxrecomp-bios chdr -j"${JOBS}"

TEMP="$(mktemp -d "${TMPDIR:-/tmp}/ac1-appimage.XXXXXXXX")"
trap 'rm -rf "$TEMP"' EXIT
AC1RECOMP_DIST_DIR="$TEMP" scripts/package_release.sh "${BUILD_DIR}" linux-x64 --stage-only
PAYLOAD="${TEMP}/stage/${NAME}"
PAYLOAD_BASE="${TEMP}/stage/armored-core-recomp-${VERSION}-linux-x64"
if [[ "${PAYLOAD}" != "${PAYLOAD_BASE}" && -d "${PAYLOAD_BASE}" ]]; then
  rm -rf "${PAYLOAD}"
  mv "${PAYLOAD_BASE}" "${PAYLOAD}"
fi

PROJECT_PAYLOAD="${PAYLOAD}/project/runtime"
mkdir -p "${PROJECT_PAYLOAD}"
python3 scripts/setup_release.py sdk "$PROJECT_PAYLOAD"
if [[ ${AC1RECOMP_PREVIEW:-0} == 1 ]]; then
    cmp scripts/appimage/preview_project.py "$PROJECT_PAYLOAD/scripts/appimage/preview_project.py"
fi
# AppRun launches the writable project. Only AC1 is also required at the
# payload root for linuxdeploy and its final execution receipt.
cp -a "${PAYLOAD}/AC1" "${PAYLOAD}/AC1.execution.json" "${PROJECT_PAYLOAD}/"
for exe in ArmoredCoreLauncher ArmoredCoreProjectPhantasma ArmoredCoreMasterOfArena; do
  mv "${PAYLOAD}/${exe}" "${PROJECT_PAYLOAD}/"
  if [[ "$exe" != ArmoredCoreLauncher ]]; then
    mv "${PAYLOAD}/${exe}.execution.json" "${PROJECT_PAYLOAD}/"
  fi
done
# The writable launcher and game windows resolve staged assets beside their executables.
cp -a "${PAYLOAD}/assets/." "${PROJECT_PAYLOAD}/assets/"
# stage_setup_sdk validates BIOS policy from the setup host's root config.
cp games/armored-core/game.toml "${PROJECT_PAYLOAD}/game.toml"

psxrecomp/tools/stage_setup_sdk.sh \
  --stage "${PROJECT_PAYLOAD}" \
  --framework "${ROOT}/psxrecomp" \
  --recompiler-build "${ROOT}/build-recompiler" \
  --allow-no-toolchain

# The managed entry point runs the packaged project directly. Match the
# tarball SDK, including its OpenBIOS copy and built-in features.
cp -a "$PAYLOAD/bios" "$PROJECT_PAYLOAD/"
mkdir -p "$PROJECT_PAYLOAD/features"
cp -a "$PAYLOAD/features/bundled" "$PROJECT_PAYLOAD/features/"
python3 -B scripts/stage_recomplauncher.py "$PROJECT_PAYLOAD" build-recompiler
python3 -B scripts/setup_release.py layout "$PAYLOAD/project"
cp recomplauncher.json "$PAYLOAD/"
for file in bios/openbios.bin bios/OpenBIOS.LICENSE; do
  [[ -s "${PAYLOAD}/${file}" ]] || {
    echo "error: required bundled BIOS file ${file} is missing from ${PAYLOAD}" >&2
    exit 1
  }
done
cp games/armored-core/game.toml "${PAYLOAD}/game.toml"

# Keep build tools outside the game SDK index and user saves.
python3 -B scripts/stage_appimage_tools.py "$PAYLOAD/toolchain" "$BUILD_DIR"
TOOL_ID="$(cd "$PAYLOAD/toolchain" && find . -type f -print0 |
  LC_ALL=C sort -z | xargs -0 sha256sum | sha256sum | cut -c1-16)"

# Include SDK changes even when the setup hosts did not relink. Hash
# relative paths so the same payload works across checkout locations.
BUILD_ID="$(cd "$PAYLOAD/project" && find . -type f -print0 |
  LC_ALL=C sort -z | xargs -0 sha256sum | sha256sum | cut -c1-16)"
cat >"${TEMP}/AppRun" <<EOF
#!/bin/sh
set -eu
APPDIR=\$(CDPATH= cd -- "\$(dirname -- "\$0")" && pwd)
PAYLOAD="\$APPDIR/usr/share/${NAME}"
# CMake caches absolute paths. AppImage mount points change on every run,
# and the setup process can outlive the launcher that owns the mount.
# RecompLauncher owns all persistent game data under RECOMPLAUNCHER_DATA.
if [ -n "\${RECOMPLAUNCHER_DATA:-}" ]; then
    TOOLS="\$RECOMPLAUNCHER_DATA/runtime/cache/ACRecomp"
else
    TOOLS="\${XDG_CACHE_HOME:-\${HOME:?HOME must be set}/.cache}/ACRecomp"
fi
# Compiled overlays and their capture history survive versioned project dirs.
# The existing game/codegen/config/flavor keys still prevent stale shard reuse.
export PSX_OVERLAY_CACHE_DIR="\$TOOLS/overlays/cache"
export PSX_OVERLAY_CAPTURE_ROOT="\$TOOLS/overlays/captures"
mkdir -p "\$PSX_OVERLAY_CACHE_DIR" "\$PSX_OVERLAY_CAPTURE_ROOT"
SDK="\$TOOLS/toolchain-${TOOL_ID}"
# A partial cache can survive a full disk or interrupted cleanup. Refill
# it from this image before running any setup helper. Saves and overlays
# live outside this versioned tool directory.
tools_ready() {
    for tool in bin/clang bin/clang++ bin/ld.lld bin/cmake bin/ninja bin/llvm-ar bin/llvm-ranlib python/bin/python3; do
        [ -f "\$1/\$tool" ] && [ -x "\$1/\$tool" ] && [ -s "\$1/\$tool" ] || return 1
    done
    for file in retcomm-toolchain.json deps/lib/libSDL3.a deps/lib/libz.a \\
        sysroot/usr/include/GL/gl.h sysroot/usr/include/curl/curl.h \\
        sysroot/usr/lib/x86_64-linux-gnu/libGL.so sysroot/usr/lib/x86_64-linux-gnu/libcurl.so; do
        [ -f "\$1/\$file" ] && [ -s "\$1/\$file" ] || return 1
    done
}
if ! tools_ready "\$SDK"; then
    TEMP_SDK=\$(mktemp -d "\$TOOLS/.toolchain.XXXXXXXX")
    trap 'rm -rf "\$TEMP_SDK"' EXIT
    cp -a "\$PAYLOAD/toolchain" "\$TEMP_SDK/new"
    tools_ready "\$TEMP_SDK/new" || { echo "The AppImage build tools are incomplete." >&2; exit 1; }
    if [ -d "\$SDK" ] && [ ! -L "\$SDK" ] && ! tools_ready "\$SDK"; then
        mv -T "\$SDK" "\$TEMP_SDK/partial" || tools_ready "\$SDK"
    fi
    mv -T "\$TEMP_SDK/new" "\$SDK" || tools_ready "\$SDK"
    rm -rf "\$TEMP_SDK"
    trap - EXIT
fi
export PSX_DEPS_OFFLINE=1 RETCOMM_TOOLCHAIN_SKIP_UPDATE=1
unset CFLAGS CXXFLAGS CPPFLAGS LDFLAGS CPATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH LIBRARY_PATH
unset PYTHONHOME PYTHONPATH CMAKE_GENERATOR CMAKE_GENERATOR_PLATFORM CMAKE_GENERATOR_TOOLSET
unset PSXRECOMP_TOOLCHAIN_DIR ZLIB_ROOT SDL3_DIR CMAKE_TOOLCHAIN_FILE CMAKE_PREFIX_PATH PKG_CONFIG_PATH
export RETCOMM_TOOLCHAIN_DIR="\$SDK" RETCOMM_PYTHON="\$SDK/python/bin/python3"
export PATH="\$SDK/bin:\$SDK/python/bin:\$PATH"
export CC="\$SDK/bin/clang" CXX="\$SDK/bin/clang++"
export AR="\$SDK/bin/llvm-ar" RANLIB="\$SDK/bin/llvm-ranlib"
export CMAKE="\$SDK/bin/cmake" PKG_CONFIG_LIBDIR="\$SDK/deps/lib/pkgconfig"
export LD_LIBRARY_PATH="\$SDK/lib\${LD_LIBRARY_PATH:+:\$LD_LIBRARY_PATH}"
if [ -n "\${RECOMPLAUNCHER_DATA:-}" ]; then
    export LD_LIBRARY_PATH="\$APPDIR/usr/lib\${LD_LIBRARY_PATH:+:\$LD_LIBRARY_PATH}"
    # Managed games resolve settings and overlay tools beside their own executable.
    unset APPIMAGE
    exec "\$PAYLOAD/project/ArmoredCoreLauncher" "\$@"
fi
CONFIG_HOME="\${XDG_CONFIG_HOME:-\${HOME:?HOME must be set}/.config}"
CONFIG_ROOT="\$CONFIG_HOME/ACRecomp"
# Only a preview artifact gets the reusable slot. Managed setup returned
# above, and a regular AppImage retains its existing versioned project.
if [ "${AC1RECOMP_PREVIEW:-0}" = 1 ]; then
    exec "\$RETCOMM_PYTHON" -I -B "\$PAYLOAD/project/runtime/scripts/appimage/preview_project.py" \\
        "\$CONFIG_ROOT" "\$PAYLOAD/project" "${VERSION}-${BUILD_ID}-${TOOL_ID}" "\$APPDIR/usr/lib" "\$@"
fi
PROJECT="\$CONFIG_ROOT/project-${VERSION}-${BUILD_ID}"
SOURCE="\$PROJECT/source"
RUNTIME="\$SOURCE/runtime"
mkdir -p "\$CONFIG_ROOT"

if [ ! -f "\$RUNTIME/CMakeLists.txt" ]; then
    STAGING=\$(mktemp -d "\$CONFIG_ROOT/.project.XXXXXXXX")
    mkdir -p "\$STAGING/source"
    cp -a "\$PAYLOAD/project/." "\$STAGING/source/"
    if ! mv -T "\$STAGING" "\$PROJECT" 2>/dev/null; then
        rm -rf "\$STAGING"
    fi
fi

# Import legacy compiled shards without overwriting anything already in the
# stable cache. Capture JSON has no game ID, so it stays in place rather
# than risking attribution to the wrong title; new captures use the stable root.
if [ -d "\$RUNTIME/build-release/cache" ]; then
    cp -an "\$RUNTIME/build-release/cache/." "\$PSX_OVERLAY_CACHE_DIR/"
fi
# Keep generated game code, settings, cards and build output in this writable
# XDG project. Old AppImage sidecar data is intentionally ignored.
mkdir -p "\$RUNTIME/games/armored-core/disc" \
         "\$RUNTIME/games/project-phantasma/disc" \
         "\$RUNTIME/games/master-of-arena/disc" \
         "\$SOURCE/saves" "\$SOURCE/mods/installed" "\$SOURCE/replacements" "\$RUNTIME/cache"
export AC1_PROJECT_ROOT="\$RUNTIME"
export ACPP_PROJECT_ROOT="\$RUNTIME"
export ACMOA_PROJECT_ROOT="\$RUNTIME"
export LD_LIBRARY_PATH="\$APPDIR/usr/lib\${LD_LIBRARY_PATH:+:\$LD_LIBRARY_PATH}"
unset APPIMAGE
cd "\$RUNTIME"
exec "\$SOURCE/ArmoredCoreLauncher" "\$@"
EOF
chmod 0755 "${TEMP}/AppRun"
cat >"${TEMP}/AC1Recomp.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=AC1Recomp
Exec=AppRun
Icon=AC1Recomp
Categories=Game;
Terminal=false
EOF

mkdir -p "$(dirname "${OUTPUT}")"
"${ROOT}/psxrecomp/tools/package_appimage.sh" \
  --framework "${ROOT}/psxrecomp" \
  --payload "${PAYLOAD}" \
  --stage-extra "${ROOT}/scripts/appimage/stage.sh" \
  --update-info "$(cat "${ROOT}/scripts/appimage/update-info")" \
  --exe-name AC1 \
  --payload-name "${NAME}" \
  --app-run "${TEMP}/AppRun" \
  --desktop-file "${TEMP}/AC1Recomp.desktop" \
  --icon "${ROOT}/assets/ac1.png" \
  --output "${OUTPUT}" \
  --jobs "${JOBS}"

test -s "$OUTPUT.zsync"
(cd "$(dirname "$OUTPUT")" && sha256sum "$(basename "$OUTPUT").zsync" > "$(basename "$OUTPUT").zsync.sha256")
# Keep the checksum usable after downloading the image and its sidecar.
(cd "$(dirname "$OUTPUT")" && sha256sum "$(basename "$OUTPUT")" > "$(basename "$OUTPUT").sha256")
rm -rf "${PAYLOAD}"
echo "Built ${OUTPUT}"
if [[ ${AC1RECOMP_PREVIEW:-0} == 1 ]]; then
    echo 'Standalone preview uses the reusable ACRecomp/project-preview folder.'
else
    echo "AppImage state: ${XDG_CONFIG_HOME:-${HOME}/.config}/ACRecomp"
fi
