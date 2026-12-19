"""Prepare platform-independent Vulkan headers and embedded SPIR-V."""
from pathlib import Path
import os
import shutil
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
vk = Path(sys.argv[1])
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
