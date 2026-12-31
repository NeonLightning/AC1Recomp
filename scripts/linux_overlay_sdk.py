"""Build the local C overlay SDK from the same verified archive as setup."""
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

from compact_release import strip_binary

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'psxrecomp/tools'))
from release_stage import get_pinned_archive


def linux_archive():
    cache = ROOT / '.cache/appimage-tools'
    cache.mkdir(parents=True, exist_ok=True)
    archive = cache / 'cmake-clang-v1-linux-x64.zip'
    get_pinned_archive(
        'https://github.com/RetroPortingToolKit/RetroPorting-Toolchains/releases/'
        'download/v1.0.14/' + archive.name,
        '597c8d343a3cf02ba6f6b2ae7cf6fe2fef125dde8feff62a144e8dd3da3d484e',
        str(archive))
    return archive


def stage_sdk(toolkit):
    toolkit.mkdir(parents=True, exist_ok=True)
    dest = toolkit / 'clang-sdk'
    with tempfile.TemporaryDirectory(dir=toolkit) as scratch:
        tmp = Path(scratch)
        sdk = tmp / 'sdk'
        with zipfile.ZipFile(linux_archive()) as z:
            for info in z.infolist():
                name = info.filename
                if info.is_dir() or not name.startswith(('lib/', 'sysroot/')):
                    continue
                if '/c++/' in name or '/share/' in name or name.endswith('/libflang_rt.runtime.a'):
                    continue
                z.extract(info, sdk)
            for name in ('bin/clang', 'bin/ld.lld'):
                path = Path(z.extract(name, sdk))
                path.chmod(0o755)
                strip_binary(path, False)
            config = z.read('bin/clang.cfg').splitlines(keepends=True)
            (sdk / 'bin/clang.cfg').write_bytes(b''.join(line for line in config if b'/c++/' not in line))
        # Prove the staged driver can find its own headers and linker before replacing anything.
        subprocess.run([sdk / 'bin/clang', '-O2', '-shared', '-fPIC', '-x', 'c', '-',
                        '-o', tmp / 'probe.so'], input=b'#include <stdint.h>\nuint32_t probe(void){return 42;}\n',
                       check=True, env={'PATH': str(sdk / 'bin'), 'HOME': str(tmp)})
        old = tmp / 'previous'
        if dest.exists():
            dest.rename(old)
        try:
            sdk.rename(dest)
        except OSError:
            if old.exists():
                old.rename(dest)
            raise
    pointer = toolkit / 'compiler.txt'
    pointer.write_text('clang-sdk/bin/clang\n', encoding='utf-8')


if __name__ == '__main__':
    stage_sdk(Path(sys.argv[1]).resolve())
