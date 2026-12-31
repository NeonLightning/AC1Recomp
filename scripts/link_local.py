#!/usr/bin/env python3
"""Run two private Linux AC1 builds with an inherited local serial cable."""
import argparse
from contextlib import contextmanager
import json
import re
import tempfile
import tomllib
import os
from pathlib import Path
import shutil
import signal
import socket
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]


def link_runtime(build):
    # In a distribution AC1 is a setup host. Its Windows handoff exits
    # immediately, so the bridge must own the rebuilt game process directly.
    if not (build / 'setup-files.json').is_file():
        return build
    if os.environ.get('AC1_BUILD_DIR'):
        return Path(os.environ['AC1_BUILD_DIR']).resolve()
    return next((build / name for name in ('build-release', 'build', 'build-ci')
                 if (build / name).is_dir()), build / 'build-release')


def main_cards(build):
    """Use the settings written by the hub before it starts the bridge."""
    runtime = link_runtime(build)
    config = build / 'games/armored-core/settings.toml'
    if not config.is_file():
        config = build / 'settings.toml'
    cards = {}
    if config.is_file():
        with config.open('rb') as stream:
            cards = tomllib.load(stream).get('memcard', {})
    base = build.parent if build.name == 'runtime' else build
    default = base / 'saves' if (build / 'setup-files.json').is_file() else ROOT / 'saves'
    saves = (runtime / (cards.get('dir') or default)).resolve()
    paths = []
    for slot in (1, 2):
        custom = cards.get(f'card{slot}')
        paths.append((runtime / custom).resolve() if custom else saves / f'card{slot}.mcd')
    return saves, paths, [cards.get(f'enable{i}', True) for i in (1, 2)]


@contextmanager
def card_session(build):
    # Use byte-range locks on both platforms so Wine and native Linux
    # agree on ownership. Closing the helper releases the lock on exit.
    saves, paths, enabled = main_cards(build)
    saves.mkdir(parents=True, exist_ok=True)
    with (saves / '.link-cards.lock').open('a+b') as lock:
        lock.seek(0)
        try:
            if os.name == 'nt':
                import ctypes
                import msvcrt
                try:
                    msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
                except OSError as exc:
                    # Wine can return errno 0 for ERROR_LOCK_VIOLATION.
                    if ctypes.GetLastError() != 33:
                        raise
                    raise BlockingIOError() from exc
            else:
                import fcntl
                fcntl.lockf(lock, fcntl.LOCK_EX | fcntl.LOCK_NB, 1)
        except (BlockingIOError, PermissionError):
            yield saves, paths, enabled, False
        else:
            yield saves, paths, enabled, True


def bind_cards(folder, session, second=False):
    saves, paths, enabled, owner = session
    if second or not owner:
        # Each emulator caches the entire card and replaces it on flush.
        # Never let a second instance overwrite the first one's progress.
        copies = folder / 'card-copies'
        copies.mkdir(exist_ok=True)
        saves = Path(tempfile.mkdtemp(dir=copies, prefix='session-'))
        targets = [saves / f'card{i}.mcd' for i in (1, 2)]
        for source, target, active in zip(paths, targets, enabled):
            if active and source.is_file():
                shutil.copyfile(source, target)
        paths = targets

    # Refresh only the memory card section, including on pre-existing
    # installations with an old role-specific dir or slot override.
    section = ['[memcard]', 'dir = ' + json.dumps(saves.as_posix(), ensure_ascii=False)]
    for i, (path, active) in enumerate(zip(paths, enabled), 1):
        section.append(f'enable{i} = ' + ('true' if active else 'false'))
        if path != saves / f'card{i}.mcd':
            section.append(f'card{i} = ' + json.dumps(path.as_posix(), ensure_ascii=False))
    for settings in (folder/'settings.toml', folder/'games/armored-core/settings.toml'):
        old = settings.read_text(encoding='utf-8')
        rest = re.sub(r'(?ms)^[ \t]*\[memcard\][^\n]*\n.*?(?=^[ \t]*\[|\Z)', '', old)
        settings.write_text(rest.rstrip() + '\n\n' + '\n'.join(section) + '\n', encoding='utf-8')
    return saves


def stage(build, folder, disc):
    runtime = link_runtime(build)
    exe = 'AC1.exe' if os.name == 'nt' else 'AC1'
    if not all((runtime / name).is_file() for name in (exe, 'AC1.execution.json')):
        raise RuntimeError('Run Generate & rebuild for Armored Core before using Link VS.')
    folder.mkdir(parents=True, exist_ok=True)
    for name in (exe, 'AC1.execution.json'):
        shutil.copy2(runtime / name, folder / name)
    if os.name == 'nt':
        for source in dict.fromkeys((build, runtime)):
            for dll in source.glob('*.dll'):
                shutil.copy2(dll, folder / dll.name)
    game = Path('games/armored-core')
    (folder/game).mkdir(parents=True, exist_ok=True)
    for name in ('game.toml', 'game_options.toml'):
        shutil.copy2(build/game/name, folder/game/name)
    for name in ('assets', 'bios', 'features/bundled'):
        shutil.copytree(build / name, folder / name, dirs_exist_ok=True)
    headers = runtime / 'psxrecomp_codegen_include'
    if headers.is_dir():
        shutil.copytree(headers, folder / headers.name, dirs_exist_ok=True)
    settings = folder / 'settings.toml'
    if not settings.exists():
        settings.write_text(f'''[video]
renderer = "opengl"
window_width = 640
fullscreen = 0
vsync = "on"
fast_boot = true
auto_skip_fmv = true
bios_hle = true
rewind = false

[disc]
path = "{disc.as_posix()}"
''')
    local = folder / 'games/armored-core/settings.toml'
    if not local.exists():
        shutil.copy2(settings, local)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--trace', action='store_true')
    parser.add_argument('--disc', type=Path, default=ROOT/'games/armored-core/disc/Armored Core.cue')
    args = parser.parse_args()
    if sys.platform != 'linux':
        parser.error('The experimental cable currently requires Linux')
    import fcntl
    build = Path(os.environ.get('AC1RECOMP_BUILD_DIR') or ROOT/'build/linux').resolve()
    if not args.disc.is_file() or not (build/'AC1').is_file():
        parser.error('Build the private Linux AC1 target and supply a local disc')
    lock = (build / '.link-local.lock').open('w')
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        parser.error('A local link session is already running')
    folders = [ROOT/'.cache/link'/f'player{i}' for i in (1, 2)]
    for folder in folders:
        stage(build, folder, args.disc.resolve())
    with card_session(build) as cards:
        return run_pair(folders, cards, args)


def run_pair(folders, cards, args):
    children = []
    try:
        left, right = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        with left, right:
            for index, (folder, endpoint) in enumerate(zip(folders, (left, right)), 1):
                saves = bind_cards(folder, cards, second=index == 2)
                fd = endpoint.fileno()
                env = dict(os.environ, PSX_SIO1_FD=str(fd), PSX_SIO1_PAD=str(index),
                           PSX_OVERLAY_AUTOCOMPILE_OFF='1')
                if args.trace:
                    env['PSX_SIO1_TRACE'] = '1'
                with (folder/'game.log').open('w') as log:
                    cmd = ['./AC1', '--no-launcher', '--game', folder/'games/armored-core/game.toml',
                           '--disc', args.disc.resolve(), '--memcard-dir', saves]
                    children.append(subprocess.Popen(cmd, cwd=folder, env=env,
                                                     pass_fds=(fd,), stdout=log, stderr=log))
                print(folder.name, children[-1].pid, folder/'game.log', flush=True)
        while all(child.poll() is None for child in children):
            time.sleep(.2)
        return next(child.returncode for child in children if child.returncode is not None)
    finally:
        for child in children:
            if child.poll() is None:
                child.terminate()
        for child in children:
            try:
                child.wait(timeout=4)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait()


if __name__ == '__main__':
    signal.signal(signal.SIGTERM, signal.default_int_handler)
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit(130)
