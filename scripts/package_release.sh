#!/usr/bin/env bash
# Packages the launcher and three setup hosts from a verified CMake build into
# <name>.zip (Windows) or <name>.tar.gz (Linux) under dist/.
#
# Usage: scripts/package_release.sh <runtime-dir> <artifact-tag> [--stage-only]
#   runtime-dir   Ninja build directory containing setup hosts
#   artifact-tag  linux-x64 | windows-x64
#
# Windows DLLs are taken from the runtime dir plus any dirs listed in
# PSXRECOMP_RUNTIME_BIN_DIR (":"-separated) and the MinGW runtime.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
RUNTIME_DIR="${1:?usage: $0 <runtime-dir> <artifact-tag>}"
TAG="${2:?usage: $0 <runtime-dir> <artifact-tag>}"
STAGE_ONLY="${3:-}"
[[ -z "${STAGE_ONLY}" || "${STAGE_ONLY}" == --stage-only ]] || {
  echo "error: unknown option ${STAGE_ONLY}" >&2; exit 2;
}
cd "${ROOT}"

VERSION="${RELEASE_VERSION:-$(tr -d '[:space:]' <VERSION)}"
NAME="armored-core-recomp-${VERSION}-${TAG}"
DIST="${AC1RECOMP_DIST_DIR:-$ROOT/dist}"
STAGE="${DIST}/stage/${NAME}"
EXT=""
[[ "${TAG}" == windows* ]] && EXT=".exe"

case "$TAG" in
    windows-x64) python3 scripts/setup_release.py build "$RUNTIME_DIR" --windows ;;
    linux-x64) python3 scripts/setup_release.py build "$RUNTIME_DIR" ;;
    *) echo "Unknown setup platform" >&2; exit 2 ;;
esac
[[ "$VERSION" =~ ^[0-9a-zA-Z._+-]+$ ]] || exit 2
EXES=(ArmoredCoreLauncher AC1 ArmoredCoreProjectPhantasma ArmoredCoreMasterOfArena)
PACKAGE="$STAGE"
rm -rf -- "$PACKAGE"
# AppImage staging already has its own internal project directory.
if [[ -z "$STAGE_ONLY" ]]; then STAGE="$PACKAGE/runtime"; fi
mkdir -p "$STAGE"
for exe in "${EXES[@]}"; do
    cp -p "$RUNTIME_DIR/$exe$EXT" "$STAGE/"
    if [[ "$exe" != ArmoredCoreLauncher ]]; then cp "$RUNTIME_DIR/$exe.execution.json" "$STAGE/"; fi
done
cp "$RUNTIME_DIR/psx_game_version.txt" "$STAGE/"
mkdir -p "$STAGE"/{assets,features,bios}
cp psxrecomp/bios/{openbios.bin,OpenBIOS.LICENSE} "$STAGE/bios/"
cp -a "$RUNTIME_DIR/features/bundled" "$STAGE/features/"
cp -a "$RUNTIME_DIR/assets/fonts" "$STAGE/assets/"
mkdir -p "$STAGE/assets/img"
cp "$RUNTIME_DIR"/assets/img/{pad_analog,pad_digital,memcard,verdict_ok,verdict_bad,verdict_warn,verdict_none}.tga "$STAGE/assets/img/"
cp assets/ac1.png "$STAGE/assets/"
cp -a assets/ui "$STAGE/assets/"
for game in armored-core project-phantasma master-of-arena; do
    mkdir -p "$STAGE/games/$game"
    cp "games/$game/game.toml" "$STAGE/games/$game/"
done
if [[ -n "${EXT}" ]]; then
  cp -p scripts/Launcher-Wine.sh "$STAGE/"
  IFS=':' read -r -a dll_dirs <<<"${PSXRECOMP_RUNTIME_BIN_DIR:-}"
  dll_dirs+=("${RUNTIME_DIR}" /usr/x86_64-w64-mingw32/bin)
  for d in "${dll_dirs[@]}"; do
    [[ -d "${d}" ]] || continue
    for dll in SDL3.dll libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll; do
      [[ -f "${d}/${dll}" && ! -f "${STAGE}/${dll}" ]] && cp "${d}/${dll}" "${STAGE}/"
    done
  done
fi

mkdir -p "${STAGE}/licenses"
cp psxrecomp/LICENSE "${STAGE}/licenses/psxrecomp-LICENSE.txt"
cp psxrecomp/THIRD_PARTY_ATTRIBUTION.md "${STAGE}/licenses/THIRD_PARTY_ATTRIBUTION.md"
cp recomp-ui/LICENSE "${STAGE}/licenses/recomp-ui-LICENSE.txt"

LAUNCH="ArmoredCoreLauncher${EXT}"
cat >"${STAGE}/README.txt" <<EOF
Armored Core Recomp ${VERSION} (${TAG})

1. Extract the entire archive into a writable folder. Open ${LAUNCH}.
   Select a game and your own US disc image. Keep BIN files beside their
   CUE. Master of Arena needs both discs in order.
2. Choose SET UP (gear). The title window opens for first-run setup.
   AC1 is the setup window for Armored Core. Follow the setup prompts,
   verify the disc, then choose Generate & rebuild. Let the build finish
   even if the window closes.
3. Reopen the same launcher and choose PLAY (triangle). The launcher
   starts the local game in runtime/build-release/. Keep the disc available.

Original movies on Vulkan and OpenGL
In Video > Filters & CRT, enable Image Filtering and set Smoothing to Smooth. Choose Nearest,
Bilinear, Sharp bilinear or Bicubic under FMV filtering. During play use
Esc > Movies > FMV filtering to change the filter for this session.
Smoothing set to Sharp forces nearest-neighbor scaling.

OpenBIOS is included. Game code is generated locally. Keep runtime/ beside
all four programs. Back up saves/, mods/, replacements/ and your imported
runtime/undub/ patches before updating. Extract updates separately.
Use runtime/features/ for built-in settings and mods/installed/ for local
add-ons. Open Game > Local Mods to browse GameBanana or install one mod
ZIP offline. RecompLauncher users can install its GameBanana plugin.
Movie and texture packs use Local Mods. Run setup once if upgrading from
an older runtime. Movies need FFmpeg. Music stays in Audio. Video keeps
the dump controls. See runtime/docs/replacements.md for folder names.
See runtime/README.md for more details.

For Link VS, set up the same US game and disc on both PCs. Choose Armored
Core 1.0 or 1.1, Project Phantasma, or Master of Arena Disc 1 or 2.
Choose VS Mode (Link), then VS Start. OpenGL and Vulkan both work.
On a trusted network, choose Host > Serve on one PC. On the other, choose
Client, enter the host's IPv4 address on the keypad and select Connect.
Use the same TCP port (default 9418). The match starts when connected.
Choose Cancel at the role prompt or while waiting to return to the VS menu.

For two players on one PC, use the launcher method with 127.0.0.1 and
keep both launchers open. For internet play the optional Look up WAN IP
button asks api.ipify.org for your public IPv4 address. LAN play works offline.
Link VS uses the main memory cards. Close single-player first. A second
local session using the same folder saves to a copy in its card-copies folder.

EOF

if [[ -n "$EXT" ]]; then
  cat >> "$STAGE/README.txt" <<'UNITY'
Windows Unity player
Use a writable folder. Unity presents the local game through UnityPlayer.dll.
Vulkan is preferred. Direct3D 11 is available for presentation as a fallback.
Unity also presents Link VS. Set AC1_NATIVE=1 for the native window.
Keep runtime/toolchain/ and runtime/unity-player/ with this installation.
UNITY
  printf '\nOptional Wine setup on Linux: run bash runtime/Launcher-Wine.sh.\n' >> "$STAGE/README.txt"
fi

if [[ "$TAG" == linux-x64 ]]; then
  cat >> "$STAGE/README.txt" <<'UNITY'
Linux Unity player
Play uses the locally built game with UnityPlayer.so. Use a Vulkan-capable GPU
and a working graphics driver. Unity owns the visible window.
Link VS uses Unity too. Set AC1_NATIVE=1 to use the native window.
Keep runtime/toolchain/ in place. The compiler, Python, CMake, Ninja and
headers are included. No Unity Editor or system build tools are required.
UNITY
fi
if [[ "${STAGE_ONLY}" == --stage-only ]]; then
  echo "Staged ${STAGE}"
  exit 0
fi

python3 scripts/setup_release.py sdk "$STAGE"
cp games/armored-core/game.toml "$STAGE/game.toml"
emit=build-recompiler
sdk=()
if [[ -n "$EXT" ]]; then
    emit=build/windows-emitters
    sdk+=(--host-exe "$STAGE/AC1.exe")
    for d in "${dll_dirs[@]}"; do [[ ! -d "$d" ]] || sdk+=(--runtime-bin "$d"); done
fi
bash psxrecomp/tools/stage_setup_sdk.sh --stage "$STAGE" --framework "$PWD/psxrecomp" \
    --recompiler-build "$PWD/$emit" --allow-no-toolchain "${sdk[@]}"
python3 -B scripts/stage_recomplauncher.py "$STAGE" "$emit"
# Keep the compiler outside setup-files.json. Both launchers use this
# installation in place, without copying it into each player's data.
if [[ -n "$EXT" ]]; then
  mkdir -p .cache/windows-tools
  pack=.cache/windows-tools/cmake-clang-v1-windows-x64.zip
  python3 -B psxrecomp/tools/release_stage.py fetch-pinned \
    --url "https://github.com/RetroPortingToolKit/RetroPorting-Toolchains/releases/download/v1.0.14/${pack##*/}" \
    --sha256 28da9742385e7ff875b3d9311e8ed89dbdc84f27b6ecba2bc0d0acc11f6d2b4d \
    --destination "$pack"
  python3 -m zipfile -e "$pack" "$STAGE/toolchain"
  python3 -B scripts/compact_release.py windows "$STAGE/toolchain"
else
  python3 -B scripts/stage_appimage_tools.py "$STAGE/toolchain" "$RUNTIME_DIR"
fi
layout=()
if [[ -n "$EXT" ]]; then layout+=(--windows); fi
python3 -B scripts/setup_release.py layout "$PACKAGE" "${layout[@]}"
if [[ -n "${EXT}" ]]; then
  ARCHIVE="${NAME}.zip"
  rm -f "$DIST/$ARCHIVE.tmp.zip"
  (cd "$DIST/stage" && zip -qr "../$ARCHIVE.tmp.zip" "$NAME")
  python3 scripts/setup_release.py archive "$DIST/$ARCHIVE.tmp.zip"
  mv -f "$DIST/$ARCHIVE.tmp.zip" "$DIST/$ARCHIVE"
else
  ARCHIVE="${NAME}.tar.gz"
  (cd "$DIST/stage" && tar -czf "../$ARCHIVE.tmp" "$NAME")
  python3 scripts/setup_release.py archive "$DIST/$ARCHIVE.tmp"
  mv -f "$DIST/$ARCHIVE.tmp" "$DIST/$ARCHIVE"
fi
rm -rf -- "$PACKAGE"
rmdir "$DIST/stage" 2>/dev/null || true
(cd "$DIST" && sha256sum "$ARCHIVE" >"$ARCHIVE.sha256")
echo "Wrote $DIST/$ARCHIVE"
