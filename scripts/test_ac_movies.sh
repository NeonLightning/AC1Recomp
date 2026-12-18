#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
${CC:-cc} -std=c11 -Wall -Wextra test_ac_movies.c $(pkg-config --cflags --libs sdl3) -o "$work/test"
for ext in mp4 webm; do
    mkdir "$work/$ext"
    for fps in 20 30 60; do
        ffmpeg -y -loglevel error -f lavfi \
            -i "nullsrc=size=128x72:rate=$fps,geq=lum='32+mod(N,2)*180':cb=128:cr=128" \
            -t 1 "$work/$ext/157932.$ext"
        AC1_VIDEO_DIR="$work/$ext" "$work/test" "$fps"
    done
done
