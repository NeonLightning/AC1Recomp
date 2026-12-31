#!/usr/bin/env bash
# Build one private US AC1 disc from a finished package with no developer tools.
# Pass a new output directory outside the checkout. It contains private game data.
set -euo pipefail
image=$(realpath -e "${1:?AppImage or tar.gz required}")
disc=$(realpath -e "${2:?AC1 CUE with matching BIN, or CHD required}")
output=${3:?new private output directory required}
jobs=${BUILD_JOBS:-2}
# With no override, exercise the package default instead of passing it back
# to the same code under test. Preserve explicit cache modes for comparisons.
mode=${AC1_MISSION_CACHE:-}
case $mode in ''|combat|quick|load|full) ;; *) echo 'Expected combat, quick, load or full cache mode' >&2;exit 2;; esac
case "$image" in
    *.AppImage) kind=appimage ;;
    *.tar.gz) kind=tar ;;
    *) echo "Expected AppImage or tar.gz" >&2; exit 2 ;;
esac
umask 077
mkdir "$output"
output=$(realpath "$output")
mounts=(-v "$disc:/disc/$(basename "$disc"):ro")
if [[ $disc == *.[cC][uU][eE] ]];then
    bin=$(sed -n 's/^[[:space:]]*FILE "\([^"]*\)" BINARY.*/\1/p' "$disc")
    [[ -n $bin && $bin != */* && $bin != *$'\n'* && -f $(dirname "$disc")/$bin ]]
    mounts+=(-v "$(dirname "$disc")/$bin:/disc/$bin:ro")
fi
container=()
if [[ -n ${AC1_SCAN_CONTAINER:-} ]]; then container=(--name "$AC1_SCAN_CONTAINER"); fi
docker run --rm "${container[@]}" -i --network none --user "$(id -u):$(id -g)" \
    -v "$image:/package:ro" "${mounts[@]}" -v "$output:/result" \
    -e HOME=/tmp/home -e RECOMPLAUNCHER=1 -e RECOMPLAUNCHER_DATA=/result \
    -e BUILD_JOBS="$jobs" -e CMAKE_BUILD_PARALLEL_LEVEL="$jobs" \
    -e CC=/nonexistent -e CXX=/nonexistent -e CFLAGS=-invalid \
    -w /tmp ac1-jammy-runtime bash -seu -- "$kind" "/disc/$(basename "$disc")" "$mode" <<'CHECK'
set -o pipefail
mkdir "$HOME"
test -z "$(ls -A /result)"
for tool in cmake ninja python python3 cc c++ gcc g++ clang clang++ pkg-config glslc; do
    if command -v "$tool"; then echo "Unexpected host tool $tool" >&2; exit 1; fi
done
test "$(getconf GNU_LIBC_VERSION)" = "glibc 2.35"
echo "Empty data directory, Ubuntu 22.04 runtime only"
if [[ $1 == tar ]];then
    mkdir 'clean game'
    tar -xzf /package -C 'clean game' --strip-components=1
    entry='/tmp/clean game/ArmoredCoreLauncher'
else
    /package --appimage-extract >/dev/null
    entry=/tmp/squashfs-root/AppRun
fi
choice=()
if [[ -n $3 ]];then choice=("--mission-cache=$3");fi
policy=${3:-combat}
printf 'Testing setup policy %s\n' "${3:-package default}"
"$entry" --prepare "${choice[@]}" "--ac1=$2"
for folder in saves mods/installed replacements runtime/features/bundled; do
    test -d "/result/$folder"
done
test -z "$(find /result/mods -type f -print -quit)"
test ! -e /result/launcher.ini
cd /result/runtime
test -x AC1
test -s AC1.execution.json
grep -q 'PSX_HAVE_VULKAN=1' cache/build/build.ninja
grep -aq 'vulkan: device =' AC1
if [[ $1 == tar ]];then
    sdk=('/tmp/clean game/runtime/toolchain')
else
    sdk=(/result/runtime/cache/ACRecomp/toolchain-*)
fi
test "${#sdk[@]}" = 1
for pair in CMAKE_C_COMPILER:bin/clang CMAKE_CXX_COMPILER:bin/clang++ CMAKE_MAKE_PROGRAM:bin/ninja CMAKE_SYSROOT:sysroot;do
    grep "^${pair%:*}:" cache/build/CMakeCache.txt | grep -F "=${sdk[0]}/${pair#*:}"
done
grep '^OPENGL_gl_LIBRARY:' cache/build/CMakeCache.txt | grep -F "=${sdk[0]}/sysroot/"
ldd AC1 >cleanroom-libraries.txt
if grep 'not found' cleanroom-libraries.txt;then exit 1;fi
if [[ $1 == appimage ]];then
    test -s scripts/ac1_overlay_plan.json
    test -s scripts/precompile_cache.py
    test -s scripts/ac1_combat.txt
    track="games/armored-core/disc/Armored Core.bin"
    track_sha1=$(sha1sum <"$track" | cut -d' ' -f1)
    # Linux builds these two opening movie modules separately from the
    # mission plan. They are never added to the in-game request table.
    opening=(000A2000_A68D6624 000B4000_2BEFA0AE)
    combat=(0004C000_41166B74 00058000_3423C52A 0005B000_44DF23E1 00067000_471CB9E1)
    if [[ $track_sha1 == 13ca2ba5279ddf6cef410bea1d2184d5afb1c284 ]];then
        stem=ac1-missions-v3
        lines=2716
        digest=c37cbdccc13eaf1b580131fc4fa60b2fefa7c0ff26c62110f0c833e02543a269
        mission_targets=269
        combat+=(00060000_64C200FD 00064000_F2A5F4A1 0006C000_767D25AA
                 0006D000_0B4D00DD 00073000_89BDB88E)
        ready="Mission schedule ready."
    elif [[ $track_sha1 == 9b4c1b5115804e16df7d254128594017857f3653 ]];then
        stem=ac1-us11-pilot-v1
        lines=60
        digest=5007ee94bce49f92101ce28d02cfa0f9e1f5111cf4d0b5db6ec5e84873129d06
        mission_targets=60
        ready="US 1.1 pilot schedule ready."
    else
        stem=
    fi
    if [[ -n $stem ]];then
        expected=0
        if [[ $policy == full || $policy == combat ]];then
            if [[ $policy == full ]];then
                total=$((mission_targets + ${#opening[@]}))
            else
                total=$((${#combat[@]} + ${#opening[@]}))
            fi
            expected=$total
            # Full on US 1.1 also links a sibling dependency for a hosted
            # pilot module. It counts as a file pair, outside the progress bar.
            if [[ $policy == full && $stem == ac1-us11-pilot-v1 ]];then
                expected=$((total+1))
            fi
            grep -Fq "AC1CACHE $total $total Disc overlay cache ready. Built $expected new modules. Verified $total modules." logs/setup.log
        else
            grep -Fq "AC1CACHE 1 1 $ready" logs/setup.log
        fi
        cache=cache/ACRecomp/overlays/cache/SCUS-94182/gcc
        inventory() {
            find "$cache" -type f \( -name '*.so' -o -name '*.ranges' \) -printf '%P %s %T@\n' | LC_ALL=C sort
        }
        inventory >/tmp/initial.inventory
        test "$(grep -c '\.so ' /tmp/initial.inventory)" = "$expected"
        # A matching count alone would miss a stale or orphaned range file.
        sed -n 's/\.so .*//p' /tmp/initial.inventory | LC_ALL=C sort >/tmp/so.keys
        sed -n 's/\.ranges .*//p' /tmp/initial.inventory | LC_ALL=C sort >/tmp/ranges.keys
        test "$(sha256sum </tmp/so.keys)" = "$(sha256sum </tmp/ranges.keys)"
        test "$(find "$cache" -type f -name 'ac1-*.plan' | wc -l)" = 1
        mode_file=$(find "$cache" -type f -name "$stem.mode")
        plan_file=$(find "$cache" -type f -name "$stem.plan")
        test -f "$mode_file" && test -f "$plan_file"
        test "$(cat "$mode_file")" = "$policy"
        folder=${plan_file%/*}
        require_pair() {
            local key=$1
            test -s "$folder/$key.so" && test ! -L "$folder/$key.so" || exit 1
            test -s "$folder/$key.ranges" && test ! -L "$folder/$key.ranges" || exit 1
        }
        if [[ $policy == full || $policy == combat ]];then
            for key in "${opening[@]}"; do require_pair "$key"; done
            for key in "${combat[@]}"; do
                grep -Fxq "0 $key" "$plan_file"
                require_pair "$key"
            done
        fi
        if [[ $policy == full ]];then
            grep -Exq '[0-9a-f]{64}' "$folder/$stem.full"
        else
            test ! -e "$folder/$stem.full"
        fi
        test "$(wc -l <"$plan_file")" = "$lines"
        test "$(sha256sum <"$plan_file" | cut -d' ' -f1)" = "$digest"
        if [[ $stem == ac1-us11-pilot-v1 ]];then
            if grep -qvE '^0 [A-F0-9]{8}_[A-F0-9]{8}$' "$plan_file";then exit 1;fi
            if [[ $policy == full ]];then
                while read -r id key;do
                    test "$id" = 0
                    require_pair "$key"
                done <"$plan_file"
                require_pair 00068000_866A2528
            fi
        fi
        sha256sum AC1 AC1.execution.json "$plan_file" scripts/ac1_combat.txt >/tmp/player.sha256
        test "$(find "$cache" -type f -name ac1-intro-v1.ready | wc -l)" = 0
        if grep -q '/seg-kuseg/.*\.so ' /tmp/initial.inventory;then exit 1;fi
        repeat_setup() {
            local expected_mode=$1 disc=$2
            shift 2
            "$entry" --prepare "$@" "--ac1=$disc" >/tmp/repeat.log 2>&1 || { tail -20 /tmp/repeat.log;return 1; }
            grep -F 'Already built' /tmp/repeat.log
            if grep -E 'Building AC1|Generating AC1|Processing region|Disc overlay cache ready' /tmp/repeat.log;then return 1;fi
            test "$(cat "$mode_file")" = "$expected_mode"
            sha256sum -c --quiet /tmp/player.sha256
            echo "Verified cache policy $expected_mode"
        }
        repeat_setup "$policy" "$2" "${choice[@]}"
        if [[ -z $3 ]];then
            repeat_setup quick "$2" --mission-cache=quick
            repeat_setup load "$2" --mission-cache=load
            repeat_setup load "$2"
            repeat_setup combat "$2" --mission-cache=combat
        fi
        inventory >/tmp/repeat.inventory
        test "$(sha256sum </tmp/initial.inventory)" = "$(sha256sum </tmp/repeat.inventory)"
        echo "Verified prebuilt overlay pairs and repeat setup reuse"
    fi
    if [[ $track_sha1 == 9b4c1b5115804e16df7d254128594017857f3653 ||
            $track_sha1 == aadf72d427ab289c0b7329201813295935496fad ]];then
        # The reprint may schedule the pilot test, never an original-disc
        # campaign. Prepatched images still use ordinary discovery.
        if [[ -z $stem ]];then
            test -z "$(find cache -name 'ac1-us11-pilot-v1.*' -print -quit)"
        fi
        if find cache -type f \( -name ac1-missions-v3.plan -o -name ac1-missions-v3.mode \
                 -o -name ac1-intro-v1.ready \) -print -quit | grep -q .;then
            echo "Found a US 1.0 cache plan on the US reprint" >&2
            exit 1
        fi
        if grep -Fq "Mission schedule ready." logs/setup.log;then exit 1;fi
        echo "Verified AC1 reprint without a US 1.0 cache schedule"
    fi
fi
echo "Offline game build passed for $1"
CHECK
