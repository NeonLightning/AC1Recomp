"""Stage offline dependencies and index the writable setup project."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import sys
from compact_release import compact_runtime
from setup_release import MISSION_INPUTS, MOD_INPUTS
import subprocess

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
# Compile platform-independent renderer shaders on the packaging machine.
# The offline SDK has no glslc. Include the Vulkan C headers and their license
# in the indexed project for both managed and standalone setup.
vk = dest / 'psxrecomp/third_party/ac-vulkan'
vk.mkdir(parents=True, exist_ok=True)
if os.environ.get("AC1_VULKAN_BUNDLE"):
    shutil.copytree(os.environ["AC1_VULKAN_BUNDLE"], vk, dirs_exist_ok=True)
else:
    subprocess.run([sys.executable, root / "scripts/stage_vulkan.py", vk], check=True)

if windows:
    subprocess.run([sys.executable, '-B', root/'unity/stage.py', 'windows-sdk', dest],check=True)
else:
    _, name, digest, url = next(line.split() for line in deps.read_text().splitlines()
                                if line.startswith('SDL3 '))
    archive = root / 'psxrecomp/third_party' / name
    if not archive.is_file() or hashlib.sha256(archive.read_bytes()).hexdigest() != digest:
        raise ValueError("Missing or changed SDL3 source archive")
    shutil.copy2(archive, dest / 'psxrecomp/third_party' / name)
    subprocess.run([sys.executable, '-B', root/'unity/stage.py', 'sdk', dest],check=True)

compact_runtime(dest, windows)

# The writable project must fail locally if incomplete, even if a user has
# network access. Keep development builds free to populate their own cache.
project = dest / 'CMakeLists.txt'
cmake = project.read_text()
marker = 'cmake_minimum_required(VERSION 3.20)\n'
if not cmake.startswith(marker) or 'set(AC1_OFFLINE_SDK ON)' in cmake:
    raise ValueError('Unexpected setup project for offline staging')
project.write_text(marker +
                   'set(AC1_OFFLINE_SDK ON)\n'
                   'set(PSX_DEPS_OFFLINE ON CACHE BOOL "Use packaged archives only" FORCE)\n'
                   + cmake[len(marker):])

# A Windows setup host can also rebuild through the embedded Python CLI.
# Its repair path must use the offline SDK without changing a global PATH.
resolver = dest / 'psxrecomp/tools/toolchain_pack.py'
policy = resolver.read_text()
if policy.count('BUNDLED_TOOLCHAIN_ONLY = False') != 1:
    raise ValueError('Unexpected toolchain policy in setup project')
resolver.write_text(policy.replace('BUNDLED_TOOLCHAIN_ONLY = False', 'BUNDLED_TOOLCHAIN_ONLY = True'))

# Never recursively copy an install (it can contain recompdata itself).
index = {}
for path in sorted(dest.rglob('*')):
    rel = path.relative_to(dest)
    if rel.as_posix() not in MISSION_INPUTS and rel.parts[0] not in {
                             'psxrecomp', 'recomp-ui', 'launcher', 'assets', 'games',
                             'features', 'bios', 'CMakeLists.txt', 'VERSION', 'framework_pins.txt',
                             'tools', 'overlay_toolchain', 'unity-player'}:
        continue
    if path.is_file():
        index[rel.as_posix()] = hashlib.sha256(path.read_bytes()).hexdigest()
for name in MISSION_INPUTS:
    if name not in index:
        raise ValueError('Missing indexed mission input ' + name)
for name in MOD_INPUTS:
    if name not in index:
        raise ValueError('Missing indexed mod loader input ' + name)
for name in ('psxrecomp/runtime/src/gpu.c', 'psxrecomp/runtime/src/opening/gpu.c'):
    if b'ac_model_face(' not in (dest / name).read_bytes():
        raise ValueError('Missing player model hook in ' + name)
(dest / 'setup-files.json').write_text(json.dumps(index, indent=2), encoding='utf-8')
