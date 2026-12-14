#!/usr/bin/env bash
# Remove reproducible compiler work trees and incomplete release staging.
# Keep the installed games, save data, PGO inputs, checkpoints and finished releases.
set -euo pipefail
cd "$(dirname "$0")/.."
case "${1:-}" in
    ""|--dry-run) ;;
    *) echo "usage: $0 [--dry-run]" >&2; exit 2 ;;
esac
for dir in build/linux build/windows build/windows-setup build/windows-emitters build/appimage-setup build-recompiler dist/stage; do
    [[ -d "$dir" ]] || continue
    [[ "$(realpath "$dir")" == "$PWD/$dir" ]] || { echo "Skipping redirected $dir"; continue; }
    if [[ "$dir" != dist/stage && ! -f "$dir/CMakeCache.txt" ]]; then
        echo "Skipping unrecognized $dir"
        continue
    fi
    if [[ -n "$(find "$dir" \( -name saves -o -name '*.pst' -o -name '*.mcd' -o -name settings.toml -o -name state.toml -o -name '*.cue' -o -name '*.chd' -o -name '*.iso' \) -print -quit)" ]]; then
        echo "Skipping $dir with local game data"
        continue
    fi
    if [[ "${1:-}" == --dry-run ]]; then echo "would remove $dir"
    else rm -rf -- "$dir"; echo "removed $dir"; fi
done
