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
rm -rf -- "$STAGE"
mkdir -p "$STAGE"
for exe in "${EXES[@]}"; do
    cp -p "$RUNTIME_DIR/$exe$EXT" "$STAGE/"
    if [[ "$exe" != ArmoredCoreLauncher ]]; then cp "$RUNTIME_DIR/$exe.execution.json" "$STAGE/"; fi
done
cp "$RUNTIME_DIR/psx_game_version.txt" "$STAGE/"
mkdir -p "$STAGE"/{assets,mods,bios}
cp psxrecomp/bios/{openbios.bin,OpenBIOS.LICENSE} "$STAGE/bios/"
cp -a "$RUNTIME_DIR/mods/bundled" "$STAGE/mods/"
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

Extract the entire archive into a writable folder. Run ${LAUNCH}, select
a title and your own disc image, then choose Generate & rebuild.
This package contains first-run setup hosts. The game code is generated
locally. Setup may download a compiler or use a compatible local toolchain.
OpenBIOS and its license are included. Game discs and retail BIOS dumps are not.

EOF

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
rm -rf -- "$STAGE"
rmdir "$DIST/stage" 2>/dev/null || true
(cd "$DIST" && sha256sum "$ARCHIVE" >"$ARCHIVE.sha256")
echo "Wrote $DIST/$ARCHIVE"
