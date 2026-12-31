#!/usr/bin/env bash
# Run synthetic Linux checks, or repeat under Wine with an offline MinGW WebP decoder.
set -euo pipefail
umask 077
ulimit -c 0
cd "$(dirname "$(realpath "$0")")/.."
if [[ "${1:-}" == --wine && $# == 3 ]]; then
    # Wine setup stays inside a disposable, offline filesystem. Do not mount
    # a user profile, display, games, saves or shader cache.
    headers=$(realpath -e "$2/webp")
    webp=$(realpath -e "$3")
    test -f "$headers/decode.h" && test -f "$webp" || exit 2
    exec bwrap --unshare-net --unshare-pid --die-with-parent \
        --ro-bind /usr /usr --ro-bind /etc /etc --tmpfs /tmp --proc /proc --dev /dev \
        --symlink usr/bin /bin --symlink usr/lib /lib --symlink usr/lib /lib64 \
        --ro-bind "$PWD/psxrecomp/runtime" /repo/psxrecomp/runtime \
        --ro-bind "$PWD/scripts" /repo/scripts \
        --ro-bind "$headers" /include/webp --ro-bind "$webp" /webp.a \
        --chdir /repo --clearenv --setenv HOME /tmp --setenv PATH /usr/bin \
        --setenv LANG C.UTF-8 --setenv WINEPREFIX /tmp/wine --setenv WINEDEBUG -all \
        --setenv WINEDLLOVERRIDES 'mscoree,mshtml=' \
        /usr/bin/bash scripts/test_texture_lookup.sh --inside-wine
fi
rt=psxrecomp/runtime
flags=(-std=c++17 -O1 -pthread -I"$rt/include" -ffunction-sections -fdata-sections)
if [[ $# == 0 ]]; then
    win=0
    cxx=${CXX:-g++}
    flags+=(-fsanitize=undefined -fno-sanitize-recover=all)
    decoder=-lwebp
elif [[ $# == 1 && $1 == --inside-wine && "$PWD" == /repo && "${WINEPREFIX:-}" == /tmp/wine && -f /webp.a ]]; then
    win=1
    cxx=x86_64-w64-mingw32-g++
    flags+=(-I/include -DNOMINMAX -static)
    decoder=/webp.a
else
    echo "Usage: $0 [--wine /path/to/include /path/to/libwebpdecoder.a]" >&2
    exit 2
fi
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
for src in "$rt/src/"{texture_image_decode,hd_texture_pack,duckstation_texture_pack}.cpp \
           "$rt/tests/"{texture_install_stb,test_duckstation_texture_pack}.cpp \
           scripts/{test_texture_lookup,test_ac_preload_hd}.cpp; do
    extra=()
    # The fixture includes the renderer implementation. Drop unused GL
    # entry points before linking the standalone Windows test.
    if ((win)) && [[ "$src" == scripts/test_ac_preload_hd.cpp ]]; then
        extra=(-flto -fwhole-program)
    fi
    "$cxx" "${flags[@]}" "${extra[@]}" -c "$src" -o "$work/${src##*/}.o"
done
cd "$work"
if ((win)); then
    mkdir runtime
    export XDG_RUNTIME_DIR="$work/runtime"
    timeout 100 wineboot -u
fi
run_check() {
    local name=$1
    shift
    local link=()
    if ((win)) && [[ "$name" == warm ]]; then link=(-flto=2); fi
    "$cxx" "${flags[@]}" "${link[@]}" -Wl,--gc-sections texture_image_decode.cpp.o hd_texture_pack.cpp.o \
        "$@" "$decoder" -o "$name.exe"
    if ((win)); then
        timeout 80 wine "$name.exe" .
    else
        TMPDIR="$work" timeout 45 "./$name.exe" "$work"
    fi
}
run_check lookup test_texture_lookup.cpp.o texture_install_stb.cpp.o
run_check duck test_duckstation_texture_pack.cpp.o duckstation_texture_pack.cpp.o
run_check warm test_ac_preload_hd.cpp.o texture_install_stb.cpp.o duckstation_texture_pack.cpp.o
if ((win)); then timeout 15 wineserver -w; fi
