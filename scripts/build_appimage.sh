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
cmake --build build-recompiler --target psxrecomp-game psxrecomp-bios -j"${JOBS}"

AC1RECOMP_DIST_DIR="$ROOT/dist" scripts/package_release.sh "${BUILD_DIR}" linux-x64 --stage-only
PAYLOAD="${ROOT}/dist/stage/${NAME}"
PAYLOAD_BASE="${ROOT}/dist/stage/armored-core-recomp-${VERSION}-linux-x64"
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

for file in bios/openbios.bin bios/OpenBIOS.LICENSE; do
  [[ -s "${PAYLOAD}/${file}" ]] || {
    echo "error: required bundled BIOS file ${file} is missing from ${PAYLOAD}" >&2
    exit 1
  }
done
cp games/armored-core/game.toml "${PAYLOAD}/game.toml"

TEMP="$(mktemp -d "${TMPDIR:-/tmp}/ac1-appimage.XXXXXXXX")"
trap 'rm -rf "${TEMP}"' EXIT
# Include SDK changes even when the setup hosts did not relink. Hash
# relative paths so the same payload works across checkout locations.
BUILD_ID="$(cd "$PROJECT_PAYLOAD" && find . -type f -print0 |
  LC_ALL=C sort -z | xargs -0 sha256sum | sha256sum | cut -c1-16)"
cat >"${TEMP}/AppRun" <<EOF
#!/bin/sh
set -eu
APPDIR=\$(CDPATH= cd -- "\$(dirname -- "\$0")" && pwd)
PAYLOAD="\$APPDIR/usr/share/${NAME}"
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

rm -rf "${PAYLOAD}"
echo "Built ${OUTPUT}"
echo "AppImage state: ${XDG_CONFIG_HOME:-${HOME}/.config}/ACRecomp"
