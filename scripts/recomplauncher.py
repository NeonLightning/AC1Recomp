"""RecompLauncher-only adapter. The regular launcher never invokes this without a data root."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tomllib

INSTALL = Path(__file__).resolve().parents[1]
TITLES = {
    'armored-core': ('AC1', ('ac1',)),
    'project-phantasma': ('ArmoredCoreProjectPhantasma', ('acpp',)),
    'master-of-arena': ('ArmoredCoreMasterOfArena', ('moa1', 'moa2')),
}
EXT = '.exe' if os.name == 'nt' else ''


def progress(value, message):
    print(f'progress {value:g} {message}', flush=True)


def digest(path):
    with path.open('rb') as file:
        return hashlib.file_digest(file, 'sha256').hexdigest()


def stage(data, index):
    for rel, expected in index.items():
        src, dest = INSTALL / rel, data / rel
        if not dest.resolve().is_relative_to(data) or not src.resolve().is_relative_to(INSTALL):
            raise ValueError(f'Invalid SDK path {rel}')
        if dest.is_file() and digest(dest) == expected:
            continue
        if digest(src) != expected:
            raise ValueError(f'Corrupt SDK file {rel}. Reinstall the release.')
        dest.parent.mkdir(parents=True, exist_ok=True)
        tmp = dest.with_name(dest.name + '.installing')
        if tmp.is_symlink():
            raise ValueError(f'Invalid staging file {tmp.name}')
        shutil.copy2(src, tmp)
        tmp.replace(dest)


def run(tool, *args):
    cmd = [sys.executable, '-B', str(tool), *map(str, args)]
    with Path('logs/setup.log').open('a', encoding='utf-8') as log:
        with subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              encoding='utf-8', errors='replace') as child:
            for line in child.stdout:
                print(line, end='')
                log.write(line)
            if child.wait():
                raise RuntimeError(f'{tool.name} failed (exit {child.returncode}). See logs/setup.log.')


def acquire_lock(path):
    # An OS lock is released even when the launcher kills a cancelled build.
    handle = path.open('a+b')
    if os.name == 'nt':
        import msvcrt
        handle.seek(0)
        msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
    else:
        import fcntl
        fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
    return handle


def prepare(data, title, sources, version):
    from psxrecomp_cli import DiscVerifyError, ProgressReporter, verify_disc_path, ensure_chd_reader
    from psx_chd import LIB_ENV
    base, keys = TITLES[title]
    config = data / 'games' / title / 'game.toml'
    meta = tomllib.loads(config.read_text(encoding='utf-8'))
    game = meta['game']
    prep = meta['prepare_disc']
    cues = [data / path for path in (game.get('discs') or [game['disc']])]
    marker = config.with_name('prepared.json')
    binary = data / (base + EXT)
    cli = data / 'psxrecomp/psxrecomp_cli.py'
    report = ProgressReporter()
    progress(.08, 'Checking ' + game['name'])
    # Disc files survive updates. A cancelled build has no success marker.
    current = (marker.is_file() and marker.read_text() == version
               and binary.is_file() and (data / (base + '.execution.json')).is_file()
               and all(c.is_file() and c.with_suffix('.bin').is_file() for c in cues))
    if not sources and not current:
        sources = cues
    for i, path in enumerate(sources):
        if not path.is_file() or path.suffix.lower() not in ('.chd', '.cue', '.bin'):
            raise ValueError(f'Select a US CHD, CUE or BIN for {title} disc {i+1}')
        lib = None
        if path.suffix.lower() == '.chd':
            lib = ensure_chd_reader(data, report, build=False)
            if lib is None:
                raise ValueError('Missing packaged CHD reader')
            os.environ[LIB_ENV] = str(lib)
        try:
            identity = verify_disc_path(path, prep, skip_hash=False, progress=report, chd_lib=lib)
        except DiscVerifyError as error:
            raise ValueError(f'Expected the US release of {title}, disc {i+1}. {error}') from error
        if identity['sha1'] != prep['known_sha1'][i]:
            raise ValueError(f'Wrong disc for {title}, expected disc {i+1}')
    if current:
        progress(1, 'Already built')
        return
    marker.unlink(missing_ok=True)
    if len(sources) != len(keys):
        raise ValueError(f'Choose all discs for {title}')
    common = ['--config', config, '--project-root', data]
    if len(cues) == 2:
        progress(.18, 'Preparing Master of Arena disc 2')
        run(cli.parent / 'tools/prepare_disc.py', *common, '--cue-name', cues[1].name,
            '--bin-name', cues[1].with_suffix('.bin').name, '--boot-exe', 'SLUS_010.81', sources[1])
    progress(.26, 'Generating ' + game['name'])
    run(cli, 'generate', *common, '--disc', sources[0], '--force-prepare')
    progress(.42, 'Building ' + game['name'])
    build = data / 'cache/build'
    run(cli, 'rebuild', *common, '--build-dir', build, '--target', 'psx-' + title,
        '--exe-basename', base, '--no-pgo', '--cmake-extra=-DPSX_SDL3_FETCH=ON',
        '--cmake-extra=-DPSX_NATIVE_STATIC_CALLS=ON',
        '--cmake-extra=-DPSX_NATIVE_TAIL_CHAINS=ON')
    progress(.96, 'Installing local build')
    for src in [build / binary.name, build / (base + '.execution.json'), *build.glob('*.dll')]:
        shutil.copy2(src, data / src.name)
    shutil.copytree(build / 'mods/bundled', data / 'mods/bundled', dirs_exist_ok=True)
    if not all(c.is_file() for c in cues):
        raise ValueError('Missing prepared disc')
    tmp = marker.with_suffix('.tmp')
    tmp.write_text(version)
    tmp.replace(marker)
    progress(1, 'Ready to play')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--prepare', action='store_true')
    parser.add_argument('--title', choices=TITLES)
    for _, keys in TITLES.values():
        for key in keys:
            parser.add_argument('--' + key, type=Path)
    args = parser.parse_args()
    data = Path(os.environ['RECOMPLAUNCHER_DATA']).resolve()
    if INSTALL.is_relative_to(data):
        raise ValueError('Use a dedicated RecompLauncher data folder')
    for folder in ('cache', 'saves', 'logs', 'mods/packages', 'mods/texture-packs'):
        (data / folder).mkdir(parents=True, exist_ok=True)
    os.environ.update(RETCOMM_TOOLCHAIN_CACHE=str(data / 'toolchain'),
                      XDG_CACHE_HOME=str(data / 'cache'), PYTHONDONTWRITEBYTECODE='1',
                      PYTHONUTF8='1', PYTHONNOUSERSITE='1')
    os.environ.setdefault('CMAKE_BUILD_PARALLEL_LEVEL', str(min(os.cpu_count() or 2, 6)))
    index = INSTALL / 'setup-files.json'
    version = digest(index)
    if args.prepare:
        selected = {name: [getattr(args, key) for key in keys] for name, (_, keys) in TITLES.items()}
        selected = {k: [p.resolve() for p in v if p] for k, v in selected.items() if any(v)}
        if not selected:
            selected = {k: [] for k in TITLES if (data / 'games' / k / 'disc').is_dir()}
        if not selected:
            parser.error('Choose a game disc first')
        try:
            lock = acquire_lock(data / 'cache/setup.lock')
        except OSError as error:
            raise RuntimeError(f'Cannot lock the build folder. Is setup already running? {error}') from error
        with lock:
            progress(.02, 'Checking SDK')
            stage(data, json.loads(index.read_text(encoding='utf-8')))
            os.chdir(data)
            sys.path.insert(0, str(data / 'psxrecomp'))
            for title, sources in selected.items():
                if sources and len(sources) != len(TITLES[title][1]):
                    parser.error('Master of Arena requires both discs')
                prepare(data, title, sources, version)
        return 0
    if not args.title:
        parser.error('Pick a title in RecompLauncher')
    config = data / 'games' / args.title / 'game.toml'
    exe = data / (TITLES[args.title][0] + EXT)
    marker = config.with_name('prepared.json')
    if not exe.is_file() or not marker.is_file() or marker.read_text() != version:
        raise ValueError('Run Easy Setup for this game first')
    game = tomllib.loads(config.read_text(encoding='utf-8'))['game']
    roster = game.get('discs') or [game['disc']]
    slot = 1
    if len(roster) > 1 and (data / 'settings.toml').is_file():
        settings = tomllib.loads((data / 'settings.toml').read_text(encoding='utf-8'))
        slot = settings.get('disc', {}).get('selected', 1)
    cue = data / roster[1 if slot == 2 and len(roster) > 1 else 0]
    if not cue.is_file() or not cue.with_suffix('.bin').is_file():
        raise ValueError('Prepared disc missing. Run Easy Setup again.')
    return subprocess.call([exe, '--no-launcher', '--game', config, '--disc', cue,
                            '--memcard-dir', data / 'saves'], cwd=data)


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as error:
        print(f'AC1Recomp: {error}', file=sys.stderr)
        sys.exit(1)
