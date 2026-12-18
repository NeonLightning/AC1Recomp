"""Stage only the pinned interpreter, CHD reader and SDK index for managed setup."""
import hashlib
import json
from pathlib import Path
import shutil
import sys

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / 'psxrecomp/tools'))
import release_stage as stage

dest, emit = map(Path, sys.argv[1:3])
windows = (dest / 'ArmoredCoreLauncher.exe').is_file()
cache = root / '.cache/overlay-toolchain'
# Build from the same pinned downloads as the standalone toolchain. Never
# copy a private player's installation or its generated overlay modules.
tc = Path(stage.stage_toolchain(
    str(dest), str(emit), str(root / 'psxrecomp/tools'),
    str(root / 'psxrecomp/runtime/include'), str(cache),
    platform_tag='win' if windows else 'linux',
    mingw_bin=str(dest / 'psxrecomp/recompiler/build') if windows else None))
py = tc / 'python'
if windows:
    with next(py.glob("python*._pth")).open("a", encoding="utf-8") as f:
        f.write("\n../../psxrecomp/tools\n")
for folder in py.rglob('__pycache__'):
    shutil.rmtree(folder)
lib = 'libchdr.dll' if windows else 'libchdr.so'
shutil.copy2(emit / lib, dest / 'psxrecomp/recompiler/build' / lib)
shutil.copy2(root / 'recomplauncher.json', dest)
# All platforms need the decoder source at configure time. Stage it before
# hashing the SDK so managed setup copies it into the writable project too.
deps = root / 'psxrecomp/third_party/deps.manifest'
_, name, digest, url = next(line.split() for line in deps.read_text().splitlines()
                            if line.startswith('psx_libwebp '))
archive = root / '.cache/appimage-tools' / name
archive.parent.mkdir(parents=True, exist_ok=True)
stage.get_pinned_archive(url, digest, str(archive))
shutil.copy2(archive, dest / 'psxrecomp/third_party' / name)
# Never recursively copy an install (it can contain recompdata itself).
index = {}
for path in sorted(dest.rglob('*')):
    rel = path.relative_to(dest)
    if rel.parts[0] not in {'psxrecomp', 'recomp-ui', 'launcher', 'assets', 'games',
                             'mods', 'bios', 'CMakeLists.txt', 'VERSION', 'framework_pins.txt',
                             'tools', 'overlay_toolchain'}:
        continue
    if path.is_file():
        index[rel.as_posix()] = hashlib.sha256(path.read_bytes()).hexdigest()
(dest / 'setup-files.json').write_text(json.dumps(index, indent=2), encoding='utf-8')
