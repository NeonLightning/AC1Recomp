#!/usr/bin/env bash
# Package Linux releases on the oldest supported ABI, even on rolling distros.
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-both}
# Staged previews often use a temporary output folder. Mark the image at
# build time so renaming it later never changes the storage policy.
preview=${AC1RECOMP_PREVIEW:-auto}
if [[ $mode == preview ]]; then
    mode=appimage
    preview=1
    : "${AC1RECOMP_DIST_DIR:=$PWD/dist/preview}"
fi
version=${RELEASE_VERSION:-$(cat VERSION)}
[[ "$version" =~ ^[0-9A-Za-z._+-]+$ ]] || exit 2
dist=${AC1RECOMP_DIST_DIR:-"$PWD/dist"}
image="AC1Recomp-$version-x86_64.AppImage"
tarball="armored-core-recomp-$version-linux-x64.tar.gz"
output=${3:-"$dist/$image"}
if [[ $preview == auto ]]; then
    preview=0
    if [[ $(basename -- "$(dirname -- "$output")") == preview ]]; then preview=1; fi
fi
if [[ $preview != 0 && $preview != 1 ]]; then
    echo 'AC1RECOMP_PREVIEW must be 0, 1 or auto' >&2
    exit 2
fi
case "$mode" in
    appimage) targets=("$output" "$output.zsync") ;;
    both) targets=("$output" "$output.zsync" "$dist/$tarball") ;;
    tar) targets=("$dist/$tarball") ;;
    *) echo "Usage: $0 [both|appimage|preview|tar] [work-directory] [output.AppImage]" >&2; exit 2 ;;
esac
for file in "${targets[@]}" "${targets[@]/%/.sha256}"; do
    if [[ -e $file || -L $file ]]; then echo "Choose a fresh output path for $file" >&2; exit 1; fi
done
# Export only SDK sources. The builder sees neither the checkout nor player data.
cache=${XDG_CACHE_HOME:-$HOME/.cache}
parent=${2:-$cache}
mkdir -p "$parent"
work=$(mktemp -d "$(realpath "$parent")/ac1-jammy.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
src="$work/src"
python3 scripts/setup_release.py export "$src"
python3 -B unity/stage.py builder "$src"
mkdir -p "$work/home/.cache" "$src/.cache"
for dir in appimage-tools overlay-toolchain; do
    if [[ -d .cache/$dir ]]; then cp -a ".cache/$dir" "$src/.cache/"; fi
done
if [[ -d "$cache/recomp-appimage-tools" ]]; then
    cp -a "$cache/recomp-appimage-tools" "$work/home/.cache/"
fi
# CMake verifies both vendored archives against deps.manifest.
for dep in SDL3 psx_libwebp; do
    file=$(awk -v key="$dep" '$1==key{print $2}' psxrecomp/third_party/deps.manifest)
    [[ -n $file ]] || exit 1
    for path in ".cache/appimage-tools/$file" "$cache"/ac1recomp/fetchcontent/*/sdl3-subbuild/sdl3-populate-prefix/src/"$file"; do
        if [[ -f $path ]]; then cp "$path" "$src/psxrecomp/third_party/"; break; fi
    done
done
python3 scripts/stage_vulkan.py "$src/psxrecomp/third_party/ac-vulkan"
# setup_release.py uses git ls-files to select SDK inputs.
git -C "$src" init -q
git -C "$src" add -f -- . ':!.cache' ':!psxrecomp/third_party/SDL3*.gz'
docker build -t ac1-jammy scripts/jammy
docker build -t ac1-jammy-runtime -f scripts/jammy/Runtime.Dockerfile scripts/jammy
docker run --rm -u "$(id -u):$(id -g)" -e HOME=/home/build \
    -e AC1_JAMMY_BUILD=1 -e AC1RECOMP_PREVIEW="$preview" -e AC1_VULKAN_BUNDLE=/work/psxrecomp/third_party/ac-vulkan \
    -e AC1_RELEASE_DATE="${AC1_RELEASE_DATE:-$(date -u +%F)}" -e RELEASE_VERSION="$version" -e BUILD_JOBS="${BUILD_JOBS:-2}" \
    -e CMAKE_BUILD_PARALLEL_LEVEL="${BUILD_JOBS:-2}" \
    -v "$src:/work" -v "$work/home:/home/build" -w /work ac1-jammy bash -ec '
    if [[ $1 == tar ]]; then
        scripts/build_setup.sh linux-x64
    else
        scripts/build_appimage.sh
        if [[ $1 == both ]]; then scripts/package_release.sh build/appimage-setup linux-x64; fi
    fi' bash "$mode"
for file in "$src"/dist/*.sha256; do
    (cd "$src/dist"; sha256sum -c "${file##*/}")
done
publish_package() {
    mkdir -p "$(dirname "$2")"
    cp "$src/dist/$1" "$2"
    (cd "$(dirname "$2")"; sha256sum "$(basename "$2")" >"$(basename "$2").sha256")
}
if [[ $mode != tar ]]; then
    scripts/test_appimage_jammy.sh "$src/dist/$image"
fi
if [[ $mode != appimage ]]; then
    scripts/test_appimage_jammy.sh "$src/dist/$tarball"
fi
if [[ $mode != tar ]]; then
    publish_package "$image" "$output"
    # The index always points at the canonical GitHub filename, even when
    # a local copy of the AppImage is given a custom output name.
    publish_package "$image.zsync" "$output.zsync"
fi
if [[ $mode != appimage ]]; then
    publish_package "$tarball" "$dist/$tarball"
fi
