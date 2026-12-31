#!/usr/bin/env bash
# On the test machine only, create an isolated display, then hide its tools
# from the game. Run with a disposable, already prepared managed profile.
set -euo pipefail
entry=$(realpath -e "${1:?Expected AppRun or ArmoredCoreLauncher}")
profile=$(realpath -e "${2:?Expected disposable managed profile}")
title=${3:-armored-core}
slot=${4:-1}
backend=${5:-vulkan}
case "$title" in
    armored-core) exe=AC1 ;;
    project-phantasma) exe=ArmoredCoreProjectPhantasma ;;
    master-of-arena) exe=ArmoredCoreMasterOfArena ;;
    *) exit 2 ;;
esac
case "$backend" in vulkan|opengl|software) ;; *) exit 2 ;; esac
test -x "$profile/$exe"
test -s "$profile/games/prepared.json"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
if test -e "$profile/settings.toml"; then
    cp -p "$profile/settings.toml" "$out/original"
    trap 'cp -p "$out/original" "$profile/settings.toml"; rm -rf "$out"' EXIT
else
    trap 'rm -f "$profile/settings.toml"; rm -rf "$out"' EXIT
fi
cat > "$profile/settings.toml" <<VIDEO
[video]
renderer = "$backend"
internal_resolution = 960
window_width = 960
aspect_ratio = "16:9"
fullscreen = 0
VIDEO
unset APPIMAGE WAYLAND_DISPLAY AC1_NATIVE
export entry profile title slot exe backend out
export HOME="$out" XDG_CONFIG_HOME="$out/config" XDG_DATA_HOME="$out/data"
export RECOMPLAUNCHER=1 RECOMPLAUNCHER_DATA="$profile" XDG_CACHE_HOME="${TEST_SDK_CACHE:-$out/cache}"
export SDL_AUDIO_DRIVER=dummy PSX_DYNRES=0 PSX_INTERNAL_RESOLUTION=4x
cd "$out"
timeout 65 xvfb-run -a -s '-screen 0 1440x960x24 -nolisten tcp' bash -se <<'TEST'
set -euo pipefail
export APPDIR=$(dirname "$entry") ARGV0="$entry" OWD="$PWD"
# A virtual monitor has no native GLX provider. Use Zink for OpenGL here only.
if [[ $backend == opengl && -r /usr/share/vulkan/icd.d/nvidia_icd.json ]]; then
    export GALLIUM_DRIVER=zink MESA_LOADER_DRIVER_OVERRIDE=zink LIBGL_KOPPER_DRI2=1
    export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
fi
hide=()
for tool in Xvfb xvfb-run xauth; do
    hide+=(--ro-bind /dev/null "$(realpath "$(command -v "$tool")")")
done
touch "$out/before"
bwrap --die-with-parent --unshare-pid --bind / / --dev-bind /dev /dev --proc /proc "${hide[@]}" \
    bash -ec 'for f in Xvfb xvfb-run xauth; do test ! -x "$(command -v "$f")" || exit 2; done
    exec "$entry" --title="$title" --disc="$slot"' >"$out/output" 2>&1 &
runner=$!
trap 'kill "$runner" 2>/dev/null || true; wait "$runner" 2>/dev/null || true' EXIT
window=$(timeout 30 xdotool search --sync --onlyvisible --name '^AC1Unity$' | head -1) || { tail "$out/output"; exit 1; }
xdotool windowfocus "$window" mousemove --window "$window" 380 235 click 1
sleep 6
game="$profile/logs/unity-game.log"
player="$profile/logs/unity-player.log"
test "$game" -nt "$out/before" && test "$player" -nt "$out/before" || exit 1
grep -F 'AC1 first frame' "$player"
if [[ $backend == software ]]; then
    grep -F 'renderer backend requested: software' "$game"
    ! grep -Eq 'GL GPU pipeline ready|vulkan: device =' "$game" || exit 1
else
    grep -F "renderer = $backend" "$game"
fi
if [[ -n ${PSX_LOAD_SLOT:-} ]]; then
    grep -F "savestate: LOADED slot $PSX_LOAD_SLOT -> resuming pc=" "$game"
    if [[ $backend == vulkan ]]; then
        for attempt in {1..20}; do
            grep -qF "AC1 transfer:" "$game" && break
            sleep 0.5
        done
        grep -F "AC1 transfer:" "$game"
    fi
else
    grep -F "end=game_entry" "$game"
fi
grep -F 'disc region' "$game"
xdotool key --delay 200 Escape
sleep 2
if [[ -n ${TEST_SHOTS:-} ]]; then
    magick import -window "$window" -resize 540x "$TEST_SHOTS/$title-$slot-$backend.jpg"
fi
xdotool key --delay 150 Escape
kill -0 "$runner"
TEST
