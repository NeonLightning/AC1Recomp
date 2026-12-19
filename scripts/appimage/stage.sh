#!/usr/bin/env bash
# Stage the AC1-specific optional resources before AppDir compression.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
extras=$1
run=$extras/AppRun
version=${RELEASE_VERSION:-$(cat "$here/../../VERSION")}
id=io.github.neonlightning.ac1recomp
mv "$extras/usr/share/applications/AC1Recomp.desktop" "$extras/usr/share/applications/$id.desktop"
rm "$extras/AC1Recomp.desktop"
ln -s "usr/share/applications/$id.desktop" "$extras/$id.desktop"
[[ $version =~ ^[0-9A-Za-z._+-]+$ ]]
date=${AC1_RELEASE_DATE:-$(date -u +%F)}
[[ $date =~ ^[0-9]{4}-[0-9]{2}-[0-9]{2}$ ]]
cache="${XDG_CACHE_HOME:-$HOME/.cache}/recomp-appimage-tools"
tool=appimageupdatetool-x86_64.AppImage
mkdir -p "$cache" "$extras/usr/share/metainfo"
python3 "$here/../../psxrecomp/tools/release_stage.py" fetch-pinned \
    --url "https://github.com/AppImageCommunity/AppImageUpdate/releases/download/2.0.0-alpha-1-20251018/$tool" \
    --sha256 d976cdac667b03dee8cb23fb95ef74b042c406c5cbab3ff294d2b16efeaff84f \
    --destination "$cache/$tool"
install -Dm755 "$cache/$tool" "$extras/usr/libexec/appimageupdatetool"
install -Dm644 "$here/AppImageUpdate-LICENSE.txt" "$extras/usr/share/licenses/AppImageUpdate/LICENSE.txt"
sed "s/@VERSION@/$version/g;s/@DATE@/$date/g" "$here/AC1Recomp.appdata.xml.in" \
    >"$extras/usr/share/metainfo/$id.appdata.xml"
grep -q '^APPDIR=' "$run"
sed -i "/^APPDIR=/r $here/update.inc" "$run"
sh -n "$run"
