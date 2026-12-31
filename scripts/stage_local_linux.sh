#!/usr/bin/env bash
# Install a prepared private Linux profile without touching release archives.
set -euo pipefail
cd "$(dirname "$0")/.."
kit=$(realpath "${1:?Pass the extracted Linux kit directory}")
profile=$(realpath "${2:?Pass a prepared three-game data directory}")
out=$PWD/build/linux
[[ "$profile" != "$out" && -x "$kit/ArmoredCoreLauncher" ]]
runtime="$out/runtime"
data="$profile/runtime"
games=(AC1 ArmoredCoreProjectPhantasma ArmoredCoreMasterOfArena)
for exe in "${games[@]}"; do
    test -x "$data/$exe" || { echo "Missing $exe" >&2; exit 1; }
    test -f "$data/$exe.execution.json"
    test -x "$kit/$exe"
done
test -f "$kit/runtime/setup-files.json"
test -f "$data/unity-player/libAC1Frontend.so"
# The extracted hosts stay at the root. Their generated players run from
# runtime/build-release, with settings and shared saves outside that build.
mkdir -p "$runtime"/{build-release,cache,logs,undub} "$out"/{saves,mods/installed,replacements}
rsync -a "$kit/runtime/" "$runtime/"
rsync -a --exclude='settings.toml' --exclude='keybinds.ini' --exclude='input.ini' \
    --exclude='overlay_captures*' --exclude='*.pst' --exclude='*.mcd' \
    "$data/games/" "$runtime/games/"
for exe in "${games[@]}"; do
    install -m 755 "$kit/$exe" "$out/$exe"
    install -m 755 "$data/$exe" "$runtime/build-release/$exe"
    cp -p "$data/$exe.execution.json" "$runtime/build-release/"
done
for path in mods/installed replacements runtime/undub; do
    [[ ! -d "$profile/$path" ]] || rsync -a --ignore-existing "$profile/$path/" "$out/$path/"
done
install -m 755 "$kit/ArmoredCoreLauncher" "$out/ArmoredCoreLauncher"
cp -p "$kit/recomplauncher.json" "$out/"
python3 -B scripts/linux_overlay_sdk.py "$runtime/overlay_toolchain"
