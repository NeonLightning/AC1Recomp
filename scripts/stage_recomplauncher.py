"""Stage offline dependencies and index the writable setup project."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import sys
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
sdk = Path(os.environ.get('VULKAN_SDK') or os.environ.get('MINGW_PREFIX') or '/usr')
include = sdk / 'include'
if not (include / 'vulkan/vulkan.h').is_file():
    include = sdk / 'Include'
for folder in ('vulkan', 'vk_video'):
    target = vk / folder
    target.mkdir(exist_ok=True)
    for header in (include / folder).glob('*.h'):
        shutil.copy2(header, target)
if not (vk / 'vulkan/vulkan.h').is_file() or not any((vk / 'vk_video').glob('*.h')):
    sys.exit('Set VULKAN_SDK to the Vulkan SDK before packaging')
shutil.copy2(root / 'scripts/licenses/Vulkan-Headers-MIT.txt', vk / 'LICENSE.txt')
shaders = root / 'psxrecomp/runtime/shaders'
compiler = shutil.which('glslc') or sdk / 'Bin/glslc.exe'
subprocess.run([sys.executable, root / 'psxrecomp/tools/embed_spirv.py',
                '--glslc', compiler, '--out', vk / 'vk_shaders_spv.h',
                *sorted(p for p in shaders.iterdir() if p.suffix in {'.vert', '.frag', '.comp'})],
               check=True)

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
