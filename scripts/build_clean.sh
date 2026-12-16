#!/usr/bin/env bash
# Remove reproducible compiler work trees and incomplete release staging.
# The default mode preserves local data. --all keeps only the Git checkout.
set -euo pipefail
cd "$(dirname "$0")/.."
dry_run=0
all=0
for arg in "$@"; do
    case "$arg" in
        --all) all=1 ;;
        --dry-run) dry_run=1 ;;
        -h|--help)
            echo "usage: $0 [--all] [--dry-run]"
            echo "WARNING: --all deletes ALL untracked and ignored files, including saves, discs and local work."
            exit 0 ;;
        *) echo "usage: $0 [--all] [--dry-run]" >&2; exit 2 ;;
    esac
done
if (( all )); then
    # Never clean a parent checkout when running from an exported source tree.
    if [[ ! -e .git || "$(git rev-parse --show-toplevel)" != "$(pwd -P)" ]]; then
        echo "Full cleanup requires the AC1Recomp Git checkout root." >&2
        exit 1
    fi
    if (( dry_run )); then
        exec git clean -ndx -- .
    fi
    exec git clean -fdx -- .
fi
for dir in build/windows-setup build/windows-emitters build/appimage-setup build-recompiler dist/stage; do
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
    if (( dry_run )); then echo "would remove $dir"
    else rm -rf -- "$dir"; echo "removed $dir"; fi
done
