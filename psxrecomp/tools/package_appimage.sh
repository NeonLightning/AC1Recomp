#!/usr/bin/env bash
# Wrap a validated package_game_release.sh --stage-only Linux payload.
# No build, emitter or AOT invocation runs here. AppRun/desktop/PNG icon are
# caller-provided, fully rendered title metadata. AppRun must use usr/bin/<exe>
# and usr/share/<payload-name>, preserving user settings/cards in writable data.
# Usage: package_appimage.sh --payload DIR --exe-name NAME --payload-name NAME
#   --app-run FILE --desktop-file FILE.desktop --icon FILE.png --output FILE.AppImage
#   [--framework DIR] [--tool-cache DIR] [--jobs N] [--prune-unreferenced-libs]
#   [--stage-extra SCRIPT] [--update-info STRING]
# --prune-unreferenced-libs drops usr/lib entries the executable does not load
# (keeps a host file picker's LD_LIBRARY_PATH clean). Every run fails if the
# deployed executable has an unresolved library.
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
FRAMEWORK="$(cd "${SCRIPT_DIR}/.." && pwd)"
PAYLOAD=""; EXE_NAME=""; PAYLOAD_NAME=""; APP_RUN=""; DESKTOP=""; ICON=""; OUTPUT=""
TOOLS="${XDG_CACHE_HOME:-${HOME:?}/.cache}/recomp-appimage-tools"
JOBS=2
PRUNE_LIBS=0
STAGE_EXTRA=""
UPDATE_ARGS=()
while [[ $# -gt 0 ]]; do
  case "$1" in
    --stage-extra) STAGE_EXTRA="${2:?}"; shift 2;;
    --update-info) UPDATE_ARGS=(-u "${2:?}"); shift 2;;
    --payload) PAYLOAD="${2:?}"; shift 2;;
    --exe-name) EXE_NAME="${2:?}"; shift 2;;
    --payload-name) PAYLOAD_NAME="${2:?}"; shift 2;;
    --app-run) APP_RUN="${2:?}"; shift 2;;
    --desktop-file) DESKTOP="${2:?}"; shift 2;;
    --icon) ICON="${2:?}"; shift 2;;
    --output) OUTPUT="${2:?}"; shift 2;;
    --framework) FRAMEWORK="${2:?}"; shift 2;;
    --tool-cache) TOOLS="${2:?}"; shift 2;;
    --jobs) JOBS="${2:?}"; shift 2;;
    --prune-unreferenced-libs) PRUNE_LIBS=1; shift;;
    -h|--help) sed -n '2,11p' "$0"; exit 0;;
    *) echo "unknown argument: $1" >&2; exit 2;;
  esac
done
[[ "$(uname -s)" == Linux && "$(uname -m)" == x86_64 ]] || {
  echo "AppImage packaging requires native Linux x86_64" >&2; exit 1;
}
for name in EXE_NAME PAYLOAD_NAME; do
  [[ "${!name}" =~ ^[A-Za-z0-9_][A-Za-z0-9_.-]*$ ]] || {
    echo "invalid ${name}" >&2; exit 2;
  }
done
[[ "$JOBS" =~ ^[1-9][0-9]*$ ]] || { echo "invalid jobs" >&2; exit 2; }
[[ -d "$PAYLOAD" && -n "$OUTPUT" && ! -e "$OUTPUT" && ! -L "$OUTPUT" ]] || {
  echo "payload must exist and output must be a fresh path" >&2; exit 1;
}
PAYLOAD="$(cd "$PAYLOAD" && pwd)"
FRAMEWORK="$(cd "$FRAMEWORK" && pwd)"
for file in "$APP_RUN" "$DESKTOP" "$ICON" "$PAYLOAD/$EXE_NAME" "$PAYLOAD/$EXE_NAME.execution.json"; do
  [[ -f "$file" ]] || { echo "missing ${file}" >&2; exit 1; }
done
[[ -d "$PAYLOAD/assets" && -f "$PAYLOAD/game.toml" ]] || {
  echo "payload is missing staged runtime assets/config" >&2; exit 1;
}
DESKTOP_ID="$(basename "$DESKTOP" .desktop)"
[[ "$DESKTOP" == *.desktop && "$DESKTOP_ID" =~ ^[A-Za-z0-9_][A-Za-z0-9_.-]*$ ]] || {
  echo "invalid desktop metadata filename" >&2; exit 1;
}
PY="${PSX_RELEASE_STAGE_PYTHON:-python3}"
"$PY" - "$PAYLOAD/$EXE_NAME" "$ICON" <<'PY'
import sys
from pathlib import Path
with Path(sys.argv[1]).open('rb') as stream:
    elf_magic = stream.read(4)
with Path(sys.argv[2]).open('rb') as stream:
    png_magic = stream.read(8)
if elf_magic != b'\x7fELF':
    raise SystemExit('Linux payload executable must be ELF')
if png_magic != b'\x89PNG\r\n\x1a\n':
    raise SystemExit('AppImage icon must be PNG')
PY
# Linux Mono loads managed assemblies. Only accept the indexed player files.
python3 - "$PAYLOAD" "$PWD/unity/player.json" <<'PYMONO'
import hashlib, json, sys
from pathlib import Path
root, manifest = map(Path, sys.argv[1:])
allowed = json.loads(manifest.read_text()) if manifest.is_file() else {}
player = root / 'project/runtime/unity-player'
for path in root.rglob('*'):
    if path.suffix.lower() not in ('.dll', '.exe'):
        continue
    if path.parent == player / 'AC1Unity_Data/Managed' and path.suffix == '.dll' and not path.is_symlink():
        if allowed.get(path.relative_to(player).as_posix()) == hashlib.sha256(path.read_bytes()).hexdigest():
            continue
    raise SystemExit(f'Unexpected Windows binary or unverified assembly: {path}')
PYMONO
sh -n "$APP_RUN"
# Keep staging private without packaging mktemp's 0700 root directory.
WORK="$(mktemp -d "${TMPDIR:-/tmp}/psx-appimage.XXXXXXXX")"
trap 'rm -rf -- "$WORK"' EXIT
APPDIR="$WORK/AppDir"
mkdir -m 0755 "$APPDIR"
case "$(stat -f -c %T "$APPDIR")" in
  9p|drvfs|ntfs*) echo "AppDir must be on the native Linux filesystem: $APPDIR" >&2; exit 1;;
esac
echo "AppDir: $APPDIR"
DATA="$APPDIR/usr/share/$PAYLOAD_NAME"
mkdir -p "$APPDIR/usr/bin" "$DATA" "$(dirname "$OUTPUT")" "$TOOLS"
cp -a "$PAYLOAD/." "$DATA/"
rm -f "$DATA/$EXE_NAME" "$DATA/$EXE_NAME.execution.json"
install -m 0755 "$PAYLOAD/$EXE_NAME" "$APPDIR/usr/bin/$EXE_NAME"
install -m 0755 "$APP_RUN" "$APPDIR/AppRun"
if [[ -f "$PAYLOAD/recomplauncher.json" ]]; then
  install -m 0644 "$PAYLOAD/recomplauncher.json" "$APPDIR/recomplauncher.json"
fi
install -m 0644 "$DESKTOP" "$APPDIR/$DESKTOP_ID.desktop"
install -m 0644 "$ICON" "$APPDIR/$DESKTOP_ID.png"
ln -s "$DESKTOP_ID.png" "$APPDIR/.DirIcon"
# SDL resolves UI resources from the real ELF, rather than writable argv[0].
ln -s "../share/$PAYLOAD_NAME/assets" "$APPDIR/usr/bin/assets"
HELPER="$FRAMEWORK/tools/release_stage.py"
# Official GitHub asset digests checked 2026-10-07 UTC; versioned releases
# avoid drifting continuous URLs. Asset IDs313839329/324406736 respectively.
# These releases are not marked immutable; SHA verification remains mandatory.
LINUXDEPLOY_SHA=c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d
APPIMAGETOOL_SHA=ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0
LINUXDEPLOY="$TOOLS/linuxdeploy-x86_64.AppImage"
APPIMAGETOOL="$TOOLS/appimagetool-x86_64.AppImage"
"$PY" "$HELPER" fetch-pinned --url https://github.com/linuxdeploy/linuxdeploy/releases/download/1-alpha-20251107-1/linuxdeploy-x86_64.AppImage \
  --sha256 "$LINUXDEPLOY_SHA" --destination "$LINUXDEPLOY"
"$PY" "$HELPER" fetch-pinned --url https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage \
  --sha256 "$APPIMAGETOOL_SHA" --destination "$APPIMAGETOOL"
# appimagetool otherwise fetches the moving type2-runtime continuous build
# on every invocation. Like the other build tools, verify it on each use.
# Official 20251108 release asset 326011592, SHA-256 checked 2026-12-31.
RUNTIME="$TOOLS/type2-runtime-20251108-x86_64"
"$PY" "$HELPER" fetch-pinned --url https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64 \
  --sha256 2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d --destination "$RUNTIME"
RUNTIME=$(realpath "$RUNTIME")
chmod 0755 "$LINUXDEPLOY" "$APPIMAGETOOL"
export NO_STRIP=1
"$LINUXDEPLOY" --appimage-extract-and-run --appdir "$APPDIR" \
  --executable "$APPDIR/usr/bin/$EXE_NAME" --desktop-file "$APPDIR/$DESKTOP_ID.desktop" \
  --icon-file "$APPDIR/$DESKTOP_ID.png"
if [[ "$PRUNE_LIBS" == 1 ]]; then
  KEEP="$(mktemp "${TMPDIR:-/tmp}/psx-appimage-keep.XXXXXXXX")"
  env -u LD_LIBRARY_PATH ldd "$APPDIR/usr/bin/$EXE_NAME" |
    awk '{ for (i = 1; i <= NF; i++) if ($i ~ /^\//) print $i }' |
    while read -r lib; do readlink -f "$lib"; done | sort -u > "$KEEP"
  for lib in "$APPDIR"/usr/lib/*; do
    [[ -e "$lib" ]] || continue
    grep -qxF "$(readlink -f "$lib")" "$KEEP" || { echo "pruned unreferenced $(basename "$lib")"; rm -f -- "$lib"; }
  done
  rm -f -- "$KEEP"
fi
if env -u LD_LIBRARY_PATH ldd "$APPDIR/usr/bin/$EXE_NAME" | grep 'not found'; then
  echo "unresolved libraries in the deployed executable" >&2; exit 1
fi
# Deployment may rewrite RPATH. The original sidecar supplies the contract,
# while the helper verifies its embedded identity and hashes the FINAL ELF;
# a prior payload binary_sha256 is never accepted as the final-byte receipt.
"$PY" "$HELPER" stage-execution --binary "$APPDIR/usr/bin/$EXE_NAME" \
  --manifest "$PAYLOAD/$EXE_NAME.execution.json" \
  --output "$APPDIR/usr/bin/$EXE_NAME.execution.json"
if [[ -n $STAGE_EXTRA ]]; then bash "$STAGE_EXTRA" "$APPDIR"; fi
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-0}"
[[ "$SOURCE_DATE_EPOCH" =~ ^[0-9]+$ ]] || { echo "invalid SOURCE_DATE_EPOCH" >&2; exit 2; }
export SOURCE_DATE_EPOCH
find "$APPDIR" -exec touch -h -d "@$SOURCE_DATE_EPOCH" {} +
# appimagetool writes the .zsync file in its working directory.
APPIMAGETOOL=$(realpath "$APPIMAGETOOL")
(
  cd "$(dirname "$OUTPUT")"
  ARCH=x86_64 "$APPIMAGETOOL" --appimage-extract-and-run --runtime-file "$RUNTIME" \
    "${UPDATE_ARGS[@]}" --mksquashfs-opt -processors --mksquashfs-opt "$JOBS" "$APPDIR" "$(basename "$OUTPUT")"
)
chmod 0755 "$OUTPUT"
sha256sum "$OUTPUT" > "$OUTPUT.sha256"
echo "AppImage: $OUTPUT"
