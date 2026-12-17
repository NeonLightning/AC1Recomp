#!/usr/bin/env bash
# Build a self-contained first-run setup AppImage. Its writable source tree,
# generated game C, build products, cache, settings, cards and selected disc
# paths all live under XDG_CONFIG_HOME/ACRecomp (default ~/.config/ACRecomp).
# Usage: scripts/build_appimage.sh [setup-build-dir] [output.AppImage]
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="${1:-build/appimage-setup}"
VERSION="$(tr -d '[:space:]' <"${ROOT}/VERSION")"
if [[ -n "${RELEASE_VERSION:-}" ]]; then VERSION="${RELEASE_VERSION}"; fi
NAME="armored-core-recomp-${VERSION}-linux-x64-setup"
OUTPUT="${2:-${ROOT}/dist/${NAME}.AppImage}"
JOBS="${BUILD_JOBS:-$(nproc)}"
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

PROJECT_PAYLOAD="${PAYLOAD}/project"
mkdir -p "${PROJECT_PAYLOAD}"
python3 scripts/setup_release.py sdk "$PROJECT_PAYLOAD"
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
# tarball SDK, including its OpenBIOS copy and built-in mod catalog.
cp -a "$PAYLOAD/bios" "$PROJECT_PAYLOAD/"
mkdir -p "$PROJECT_PAYLOAD/mods"
cp -a "$PAYLOAD/mods/bundled" "$PROJECT_PAYLOAD/mods/"
# Include the decoder source before indexing the SDK. CMake otherwise
# downloads it during first-run setup even with the bundled compiler.
read -r webp_name webp_sha webp_url < <(
  awk '$1 == "psx_libwebp" {print $2, $3, $4}' psxrecomp/third_party/deps.manifest
)
mkdir -p .cache/appimage-tools
python3 -B psxrecomp/tools/release_stage.py fetch-pinned \
  --url "$webp_url" --sha256 "$webp_sha" --destination ".cache/appimage-tools/$webp_name"
cp ".cache/appimage-tools/$webp_name" "$PROJECT_PAYLOAD/psxrecomp/third_party/"
python3 -B scripts/stage_recomplauncher.py "$PROJECT_PAYLOAD" build-recompiler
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
BUILD_ID="$(cd "$PROJECT_PAYLOAD" && find . -type f -print0 |
  LC_ALL=C sort -z | xargs -0 sha256sum | sha256sum | cut -c1-16)"
cat >"${TEMP}/AppRun" <<EOF
#!/bin/sh
set -eu
APPDIR=\$(CDPATH= cd -- "\$(dirname -- "\$0")" && pwd)
PAYLOAD="\$APPDIR/usr/share/${NAME}"
# CMake caches absolute paths. AppImage mount points change on every run,
# and the setup process can outlive the launcher that owns the mount.
TOOLS="\${XDG_CACHE_HOME:-\${HOME:?HOME must be set}/.cache}/ACRecomp"
SDK="\$TOOLS/toolchain-${TOOL_ID}"
if [ ! -d "\$SDK" ]; then
    mkdir -p "\$TOOLS"
    TEMP_SDK=\$(mktemp -d "\$TOOLS/.toolchain.XXXXXXXX")
    trap 'rm -rf "\$TEMP_SDK"' EXIT
    cp -a "\$PAYLOAD/toolchain/." "\$TEMP_SDK/"
    mv -T "\$TEMP_SDK" "\$SDK" || [ -d "\$SDK" ]
    rm -rf "\$TEMP_SDK"
    trap - EXIT
fi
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
    exec "\$PAYLOAD/project/ArmoredCoreLauncher" "\$@"
fi
CONFIG_HOME="\${XDG_CONFIG_HOME:-\${HOME:?HOME must be set}/.config}"
CONFIG_ROOT="\$CONFIG_HOME/ACRecomp"
PROJECT="\$CONFIG_ROOT/project-${VERSION}-${BUILD_ID}"
SOURCE="\$PROJECT/source"
mkdir -p "\$CONFIG_ROOT"

if [ ! -f "\$SOURCE/CMakeLists.txt" ]; then
    STAGING=\$(mktemp -d "\$CONFIG_ROOT/.project.XXXXXXXX")
    mkdir -p "\$STAGING/source"
    cp -a "\$PAYLOAD/project/." "\$STAGING/source/"
    if ! mv -T "\$STAGING" "\$PROJECT" 2>/dev/null; then
        rm -rf "\$STAGING"
    fi
fi

# Keep all generated game code, settings, cards, captures and build output in
# this writable XDG project. Old AppImage sidecar data is intentionally ignored.
mkdir -p "\$SOURCE/games/armored-core/disc" \
         "\$SOURCE/games/project-phantasma/disc" \
         "\$SOURCE/games/master-of-arena/disc" \
         "\$SOURCE/saves" "\$SOURCE/cache"
export AC1_PROJECT_ROOT="\$SOURCE"
export ACPP_PROJECT_ROOT="\$SOURCE"
export ACMOA_PROJECT_ROOT="\$SOURCE"
export LD_LIBRARY_PATH="\$APPDIR/usr/lib\${LD_LIBRARY_PATH:+:\$LD_LIBRARY_PATH}"
unset APPIMAGE
cd "\$SOURCE"
exec "\$SOURCE/ArmoredCoreLauncher" "\$@"
EOF
chmod 0755 "${TEMP}/AppRun"
cat >"${TEMP}/armored-core-recomp.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=Armored Core Recomp
Exec=AppRun
Icon=armored-core-recomp
Categories=Game;
Terminal=false
EOF

mkdir -p "$(dirname "${OUTPUT}")"
"${ROOT}/psxrecomp/tools/package_appimage.sh" \
  --framework "${ROOT}/psxrecomp" \
  --payload "${PAYLOAD}" \
  --exe-name AC1 \
  --payload-name "${NAME}" \
  --app-run "${TEMP}/AppRun" \
  --desktop-file "${TEMP}/armored-core-recomp.desktop" \
  --icon "${ROOT}/assets/ac1.png" \
  --output "${OUTPUT}" \
  --jobs "${JOBS}"

# Keep the checksum usable after downloading the image and its sidecar.
(cd "$(dirname "$OUTPUT")" && sha256sum "$(basename "$OUTPUT")" > "$(basename "$OUTPUT").sha256")
rm -rf "${PAYLOAD}"
echo "Built ${OUTPUT}"
echo "AppImage state: ${XDG_CONFIG_HOME:-${HOME}/.config}/ACRecomp"
