#!/usr/bin/env bash
# Issue #3. Run on the finished Linux setup package with a private US AC1 image.
# Requires squashfs-tools and bubblewrap on the test machine. No root, FUSE or network needed.
set -euo pipefail
if [[ $# != 2 ]]; then
    echo "Usage: $0 setup.AppImage-or-tar.gz path/to/ArmoredCore.chd" >&2
    exit 2
fi
image=$(realpath -e -- "$1")
disc=$(realpath -e -- "$2")
work=$(mktemp -d "${TMPDIR:-/tmp}/ac1-offline.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
cd "$work"
mkdir home data
if [[ $image == *.tar.gz ]]; then
    app="$work/extracted game"
    mkdir "$app"
    tar xzf "$image" -C "$app" --strip-components=1
    entry="$app/ArmoredCoreLauncher"
    test -x "$entry"
else
    # Extraction changes ownership and can hide an inaccessible root on a
    # system-mounted AppImage. Check the stored modes before running as owner.
    offset=$("$image" --appimage-offset)
    unsquashfs -lln -offset "$offset" "$image" AppRun | awk '
        $NF == "squashfs-root" && $1 == "drwxr-xr-x" { root = 1 }
        $NF == "squashfs-root/AppRun" && $1 == "-rwxr-xr-x" { entry = 1 }
        END { if (!root || !entry) {
            print "AppImage root and AppRun must both have mode 0755" > "/dev/stderr"
            exit 1
        } }
    '
    "$image" --appimage-extract > files
    app="$work/squashfs-root"
    entry="$app/AppRun"
    test -x "$entry"
fi

# Keep normal desktop runtime libraries, but remove host development tools.
sandbox=(bwrap --unshare-net --ro-bind / / --dev /dev --proc /proc
    --tmpfs /usr/include --tmpfs /usr/local
    --bind "$work" "$work" --ro-bind "$app" "$app"
    --clearenv --setenv TMPDIR "$work" --setenv HOME "$work/home"
    --setenv PATH /usr/bin --setenv CC /nonexistent --setenv CXX /nonexistent
    --setenv CFLAGS -invalid --setenv CMAKE_BUILD_PARALLEL_LEVEL "${BUILD_JOBS:-5}")
for tool in cmake ninja python python3 cc c++ g++ gcc clang clang++ pkg-config glslc; do
    if [[ -e /usr/bin/$tool ]]; then
        sandbox+=(--ro-bind /dev/null "$(realpath "/usr/bin/$tool")")
    fi
done

if [[ $image == *.tar.gz ]]; then
    for game in AC1 ArmoredCoreProjectPhantasma ArmoredCoreMasterOfArena; do
        "${sandbox[@]}" --chdir "$app/runtime" "$app/$game" --setup-selfcheck >>checks || test $? = 2
    done
else
    # Exercise the same self-check in release and reusable-preview images.
    # Stop before either interactive branch and use the packaged runtime.
    sed '/^CONFIG_ROOT=/,$d' "$app/AppRun" >"$app/Check"
    cat >>"$app/Check" <<'SELFCHECK'
export LD_LIBRARY_PATH="$APPDIR/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
cd "$PAYLOAD/project/runtime"
for game in AC1 ArmoredCoreProjectPhantasma ArmoredCoreMasterOfArena; do
    "$PAYLOAD/project/$game" --setup-selfcheck || test $? = 2
done
SELFCHECK
    "${sandbox[@]}" /bin/sh "$app/Check" >checks
fi
cat checks
test "$(grep -c '"toolchain_ready": true' checks)" = 3

# Run the real packaged entry point and generate, compile and link a game.
"${sandbox[@]}" --setenv RECOMPLAUNCHER 1 --setenv RECOMPLAUNCHER_DATA "$work/data" \
    "$entry" --prepare --ac1="$disc"
test -x data/runtime/AC1
test -s data/runtime/AC1.execution.json
grep -q 'PSX_HAVE_VULKAN=1' data/runtime/cache/build/build.ninja
grep -aq 'vulkan: device =' data/runtime/AC1
cache=data/runtime/cache/build/CMakeCache.txt
if [[ $image == *.tar.gz ]]; then
    sdk=( "$app/runtime/toolchain" )
    test ! -e data/runtime/toolchain
else
    sdk=( "$work/data/runtime/cache/ACRecomp"/toolchain-* )
fi
test "${#sdk[@]}" = 1
for pair in CMAKE_C_COMPILER:bin/clang CMAKE_CXX_COMPILER:bin/clang++ \
            CMAKE_MAKE_PROGRAM:bin/ninja CMAKE_SYSROOT:sysroot; do
    grep "^${pair%:*}:" "$cache" | grep -F "=${sdk[0]}/${pair#*:}"
done
grep '^OPENGL_gl_LIBRARY:' "$cache" | grep -F "=${sdk[0]}/sysroot/"
test -s "${sdk[0]}/sysroot/usr/include/GL/gl.h"
ldd data/runtime/AC1 >libs
if grep 'not found' libs; then exit 1; fi
echo "Offline setup passed for ${image##*/}"
