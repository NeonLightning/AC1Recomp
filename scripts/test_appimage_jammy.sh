#!/usr/bin/env bash
# Exercise the packaged entry point on Jammy, with no host libraries or network.
set -euo pipefail
image=$(realpath -e "${1:?Expected a setup AppImage or tar.gz}")
format=appimage
[[ $image != *.tar.gz ]] || format=tar
if [[ $format == appimage && -f $image.zsync ]]; then
    # A stale index can look valid until the update is applied.
    header=$(head -n 8 "$image.zsync")
    grep -Fxq "Length: $(stat -c %s "$image")" <<<"$header"
    grep -Fxq "SHA-1: $(sha1sum "$image" | cut -c1-40)" <<<"$header"
    name=$(sed -n 's/^Filename: //p' <<<"$header")
    [[ $name == AC1Recomp-*-x86_64.AppImage ]]
    grep -Fxq "URL: $name" <<<"$header"
fi
docker run -e FORMAT="$format" -i --rm --network none --user "$(id -u):$(id -g)" \
    -v "$image:/image:ro" -e HOME=/tmp/home -e SDL_VIDEODRIVER=x11 \
    -e LIBGL_ALWAYS_SOFTWARE=1 -w /tmp ac1-jammy-runtime bash -se <<'CHECK'
set -euo pipefail
mkdir "$HOME"
test "$(getconf GNU_LIBC_VERSION)" = "glibc 2.35"
if [[ $FORMAT == tar ]]; then
    mkdir package
    tar xzf /image -C package --strip-components=1
    cd package
    sdk=runtime/toolchain
    for tool in "$sdk"/bin/{clang,clang++,ld.lld,llvm-ar,cmake,ninja} "$sdk/python/bin/python3"; do
        LD_LIBRARY_PATH="$PWD/$sdk/lib" "$tool" --version >/dev/null
    done
    entry=./ArmoredCoreLauncher
    programs=("$entry" ./AC1 ./ArmoredCoreProjectPhantasma ./ArmoredCoreMasterOfArena)
    for folder in runtime/features/bundled mods saves replacements; do test -d "$folder"; done
    test ! -e runtime/mods
    test -z "$(find mods -type f -print -quit)"
else
    update=$(/image --appimage-updateinformation)
    test "$update" = 'gh-releases-zsync|NeonLightning|AC1Recomp|latest|AC1Recomp-*-x86_64.AppImage.zsync'
    offset=$(/image --appimage-offset)
    unsquashfs -lln -offset "$offset" /image AppRun | awk '
        $NF=="squashfs-root" && $1=="drwxr-xr-x" {root=1}
        $NF=="squashfs-root/AppRun" && $1=="-rwxr-xr-x" {app=1}
        END {exit !(root && app)}'
    /image --appimage-extract >/dev/null
    mv squashfs-root "relocated application"
    cd "relocated application"
    id=io.github.neonlightning.ac1recomp
    test -f "$id.desktop"
    test -f "usr/share/applications/$id.desktop"
    grep -Fq ">$id.desktop<" "usr/share/metainfo/$id.appdata.xml"
    usr/libexec/appimageupdatetool --appimage-extract-and-run --version
    sdk=(usr/share/*/toolchain)
    test -d "$sdk/bin"
    test ! -e usr/lib/libstdc++.so.6
    test ! -e usr/lib/libc.so.6
    export LD_LIBRARY_PATH="$PWD/usr/lib:$PWD/$sdk/lib"
    for tool in "$sdk"/bin/{clang,clang++,ld.lld,llvm-ar,cmake,ninja} "$sdk/python/bin/python3"; do
        "$tool" --version >/dev/null
    done
    entry=./AppRun
    programs=(usr/share/*/project/{ArmoredCoreLauncher,AC1,ArmoredCoreProjectPhantasma,ArmoredCoreMasterOfArena})
fi
# One setup program per game plus one launcher, including nested directories.
for name in AC1 ArmoredCoreLauncher ArmoredCoreProjectPhantasma ArmoredCoreMasterOfArena; do
    test "$(find . -type f -name "$name" | wc -l)" = 1
done
test -z "$(find . -name AC1Unity.x86_64 -print -quit)"
# Check native tools and libraries too. The cross-link sysroot is never on
# the loader path. Compare version requirements with the actual target ABI.
find . -path '*/toolchain/sysroot' -prune -o -type f \( -perm /111 -o -name '*.so*' \) -print0 |
    while IFS= read -r -d '' path; do
        if [[ $(head -c4 "$path" | od -An -tx1) == ' 7f 45 4c 46' ]]; then
            printf '%s\0' "$path"
        fi
    done | xargs -0 readelf -WdV > /tmp/elf-report
grep -q 'Version needs section' /tmp/elf-report
awk '/^File: / {file=$0}
     /\((RPATH|RUNPATH)\)/ && /[\[:]\// {print file, $0; bad=1}
     END {exit bad}' /tmp/elf-report
symbols() { grep -oE 'Name: (GLIBC|GLIBCXX|CXXABI)_[a-zA-Z0-9_.]+' "$1" | LC_ALL=C sort -u; }
readelf -WV /lib/x86_64-linux-gnu/{libc.so.6,libm.so.6,libstdc++.so.6} > /tmp/host-abi
LC_ALL=C comm -23 <(symbols /tmp/elf-report) <(symbols /tmp/host-abi) > /tmp/missing
if [[ -s /tmp/missing ]]; then cat /tmp/missing; exit 1; fi
export entry
for binary in "${programs[@]}"; do
    ldd "$binary" > /tmp/deps 2>&1 || { cat /tmp/deps; exit 1; }
    if grep -F 'not found' /tmp/deps; then exit 1; fi
done
unset LD_LIBRARY_PATH
xvfb-run -a -s '-screen 0 1280x900x24' bash -ec '
    "$entry" > /tmp/launcher.log 2>&1 &
    pid=$!
    trap "kill $pid 2>/dev/null || true" EXIT
    for i in {1..55}; do
        if xdotool search --onlyvisible --name "Armored Core.*Launcher|AC1Recomp" getwindowname %@; then
            sleep 1
            kill -0 "$pid" && echo "Offline Ubuntu 22.04 launcher passed" && exit 0
        fi
        kill -0 "$pid" || break
        sleep 0.2
    done
    cat /tmp/launcher.log
    exit 1'
CHECK
