"""Build the Linux AppImage SDK from the pinned RetComM release."""
import filecmp
from pathlib import Path
import shutil
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / 'psxrecomp/tools'))
from release_stage import get_pinned_archive
from toolchain_pack import unpack_zip_to

dest, build = map(Path, sys.argv[1:])
cache = root / '.cache/appimage-tools'
cache.mkdir(parents=True, exist_ok=True)
archive = cache / 'cmake-clang-v1-linux-x64.zip'
get_pinned_archive(
    'https://github.com/RetroPortingToolKit/RetroPorting-Toolchains/releases/'
    'download/v1.0.14/' + archive.name,
    '597c8d343a3cf02ba6f6b2ae7cf6fe2fef125dde8feff62a144e8dd3da3d484e',
    str(archive))
if dest.exists():
    raise SystemExit('Expected an empty staging location')
sdk = unpack_zip_to(archive, dest)

# pip includes Windows launcher binaries. Setup only uses the standard library.
for path in (sdk / 'python/lib/python3.12/site-packages').glob('pip*'):
    shutil.rmtree(path)
for path in (sdk / 'python/bin').glob('pip*'):
    path.unlink()

# The pinned Python distribution leaves its build machine's /tools/deps/lib
# in Tcl/Tk. Resolve sibling libraries relative to the extracted installation.
for path in (sdk / 'python/lib').glob('libtcl*.so'):
    subprocess.run(['patchelf', '--set-rpath', '$ORIGIN', path], check=True)

# The upstream ZIP stores a full Clang copy under every driver name.
for folder in (sdk / 'bin', sdk / 'python/bin', sdk / 'lib'):
    originals = {}
    for path in sorted(folder.iterdir()):
        if not path.is_file():
            continue
        stat = path.stat()
        original = originals.setdefault((stat.st_size, stat.st_mode), path)
        if path != original and filecmp.cmp(path, original, shallow=False):
            path.unlink()
            path.hardlink_to(original)

# Link against the same curl ABI linuxdeploy bundles for the setup host.
entries = {}
for line in (build / 'CMakeCache.txt').read_text().splitlines():
    key, sep, value = line.partition('=')
    if sep:
        entries[key.partition(':')[0]] = value
include = Path(entries['CURL_INCLUDE_DIR']) / 'curl'
lib = Path(entries['CURL_LIBRARY_RELEASE'])
if '.so' not in lib.name:
    raise SystemExit('AppImage setup requires shared libcurl')
usr = sdk / 'sysroot/usr'
shutil.copytree(include, usr / 'include/curl')
shutil.copyfile(lib, usr / 'lib/x86_64-linux-gnu/libcurl.so')
for path in ('bin/clang', 'bin/clang++', 'bin/cmake', 'bin/ninja', 'python/bin/python3',
             'sysroot/usr/include/GL/gl.h', 'sysroot/usr/lib/x86_64-linux-gnu/libGL.so'):
    if not (sdk / path).is_file():
        raise SystemExit(f'Missing AppImage toolchain file: {path}')
