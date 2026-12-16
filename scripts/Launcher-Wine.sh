#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")"
if [[ -f setup-files.json && -f ../ArmoredCoreLauncher.exe ]]; then
    cd ..
elif [[ ! -f ArmoredCoreLauncher.exe ]]; then
    cd ..
    cd "${AC1RECOMP_WINDOWS_DIR:-build/windows}"
fi
default_prefix="${XDG_DATA_HOME:-$HOME/.local/share}/AC1Recomp-mptest/wine"
export WINEPREFIX="${WINEPREFIX:-$default_prefix}"
mkdir -p "$WINEPREFIX"
# Wine's X11 EGL path can expose no usable SDL pixel formats on NVIDIA.
# Initialize only our dedicated prefix, leaving custom prefixes alone.
if [[ "$WINEPREFIX" == "$default_prefix" && -n "${DISPLAY:-}" &&
      ! -f "$WINEPREFIX/.ac1-glx-initialized" ]]; then
    wine reg add 'HKCU\Software\Wine\X11 Driver' /v UseEGL /d N /f >/dev/null
    touch "$WINEPREFIX/.ac1-glx-initialized"
fi
exec wine ArmoredCoreLauncher.exe "$@"
