#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
rt=../psxrecomp/runtime
${CC:-cc} -std=c11 -Wall -Wextra -I"$rt/include" -c test_ac_movies.c $(pkg-config --cflags sdl3) -o "$work/test.o"
${CXX:-c++} -std=c++17 -DAC_MEDIA_DECODER_TEST -I"$rt/include" -I../psxrecomp/recompiler/include \
    test_media_mods.cpp ../launcher/media_mod_loader.cpp "$rt/third_party/json11/json11.cpp" \
    "$work/test.o" $(pkg-config --libs sdl3) -o "$work/test"
for ext in mp4 webm; do
    mkdir -p "$work/$ext/fmv"
    printf '{"format":1,"movies":{"armored-core-1.0":{"157932":"157932.%s"}}}\n' "$ext" > "$work/$ext/fmv.json"
    for fps in 20 30 60; do
        for output in 60 30; do
            echo "Testing $ext $fps -> $output FPS"
            group=1
            if [[ $fps == 60 && $output == 30 ]]; then group=2; fi
            ffmpeg -y -loglevel error -f lavfi \
                -i "nullsrc=size=128x72:rate=$fps,geq=lum='32+mod(floor(N/$group),2)*180':cb=128:cr=128" \
                -t 1 "$work/$ext/fmv/157932.$ext"
            AC1_TEST_MOVIE_MOD="$work/$ext" "$work/test" "$fps" "$output"
        done
    done
done
