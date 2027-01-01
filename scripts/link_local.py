#!/usr/bin/env python3
"""Run two private Linux game builds with an inherited local serial cable."""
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
from typing import NamedTuple

ROOT = Path(__file__).resolve().parents[1]


AC1 = 'armored-core'
MOA = 'master-of-arena'
WINDOWS = os.name == 'nt'


class Title(NamedTuple):
    name: str
    binary: str
    build_env: str
    serial: str
    hello: bytes


TITLES = {
    AC1: Title('Armored Core', 'AC1', 'AC1_BUILD_DIR', 'SCUS-94182', b'AC1/SIO1/1\n'),
    'project-phantasma': Title('Project Phantasma', 'ArmoredCoreProjectPhantasma',
                               'ACPP_BUILD_DIR', 'SLUS-00670', b'ACP/SIO1/1\n'),
    MOA: Title('Master of Arena', 'ArmoredCoreMasterOfArena',
               'ACMOA_BUILD_DIR', 'SLUS-01030', b'ACM/SIO1/1\n'),
}


def parse_title(parser):
    parser.add_argument('--memcard-dir', type=Path)
    parser.add_argument('--game', choices=TITLES, default=AC1)
    parser.add_argument('--disc-index', type=int, choices=(1, 2), default=1)
    args = parser.parse_args()
    if args.disc_index != 1 and args.game != MOA:
        parser.error('Only Master of Arena has a second disc.')
    return args


def link_dir(base, game):
    # Preserve the original AC1 role folders, including their local preferences.
    return base if game == AC1 else base / game


def executable(game):
    return TITLES[game].binary + ('.exe' if WINDOWS else '')


def playable(runtime, game):
    binary = runtime / executable(game)
    receipt = runtime / (TITLES[game].binary + '.execution.json')
    if not binary.is_file() or not receipt.is_file() or not receipt.stat().st_size:
        return False
    # Setup hosts have the same filename AND execution sidecar. Only the
    # PSX_GAME_SETUP_HOST branch in main.cpp emits this diagnostic. The more
    # general first-run BIOS warning also exists in playable binaries.
    marker = b'Cannot open runtime folder:'
    with binary.open('rb') as stream:
        tail = b''
        while block := stream.read(1024 * 1024):
            if marker in block or marker in tail + block[:len(marker)]:
                return False
            tail = block[-len(marker):]
        return bool(tail)


def runtime_root(build):
    # A package can be addressed by its four-executable root or by runtime/.
    runtime = build / 'runtime'
    if (runtime / 'setup-files.json').is_file() or (runtime / 'games/prepared.json').is_file():
        return runtime
    return build


def link_runtime(build, game=AC1):
    # Own the generated process directly. In particular, the Windows setup
    # host can exit immediately after handing off to another process.
    if (build / 'games/prepared.json').is_file():
        return build  # The managed title receipt describes this exact install.
    packaged = (build / 'setup-files.json').is_file()
    override = os.environ.get(TITLES[game].build_env)
    if override:
        return ((build if packaged or build.name == 'runtime' else ROOT) / override).resolve()
    if not packaged:
        return build
    candidates = [build / name for name in ('build-release', 'build', 'build-ci')]
    return next((path for path in candidates if (path / executable(game)).is_file()
                 and (path / (TITLES[game].binary + '.execution.json')).is_file()), candidates[0])


def managed_ready(build, game):
    # RecompLauncher installs the generated pair in its own runtime/. A
    # partial update can leave old binaries for an unprepared title there.
    index = build / 'games/prepared.json'
    marker = build / 'games' / game / 'prepared.json'
    if not index.is_file() and not marker.is_file():
        profile = os.getenv('RECOMPLAUNCHER_DATA')
        return not profile or (Path(profile) / 'runtime').resolve() != build
    if not index.is_file() or not marker.is_file():
        return False
    versions = json.loads(index.read_text(encoding='utf-8'))
    version = marker.read_text(encoding='utf-8')
    return bool(version) and isinstance(versions, dict) and versions.get(game) == version


def main_cards(build, game=AC1, override=None):
    """Use the settings written by the hub before it starts the bridge."""
    runtime = link_runtime(build, game)
    config = build / 'games' / game / 'settings.toml'
    if not config.is_file():
        config = build / 'settings.toml'
    cards = {}
    if config.is_file():
        with config.open('rb') as stream:
            cards = tomllib.load(stream).get('memcard', {})
    base = build if (build / 'setup-files.json').is_file() else ROOT
    default = (build.parent if build.name == 'runtime' else base) / 'saves'
    saves = (runtime / (override or cards.get('dir') or default)).resolve()
    paths = []
    for slot in (1, 2):
        custom = None if override else cards.get(f'card{slot}')
        paths.append((runtime / custom).resolve() if custom else saves / f'card{slot}.mcd')
    return saves, paths, [cards.get(f'enable{i}', True) for i in (1, 2)]


@contextmanager
def card_session(build, game=AC1, override=None):
    # Use byte-range locks on both platforms so Wine and native Linux
    # agree on ownership. Closing the helper releases the lock on exit.
    saves, paths, enabled = main_cards(build, game, override)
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


def bind_cards(folder, session, second=False, game=AC1):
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
    for settings in (folder/'settings.toml', folder/'games'/game/'settings.toml'):
        old = settings.read_text(encoding='utf-8')
        rest = re.sub(r'(?ms)^[ \t]*\[memcard\][^\n]*\n.*?(?=^[ \t]*\[|\Z)', '', old)
        settings.write_text(rest.rstrip() + '\n\n' + '\n'.join(section) + '\n', encoding='utf-8')
    return saves


def role_settings(path, disc, disc_index):
    # Keep each role's video/input choices when changing the selected image.
    if path.is_file():
        old = path.read_text(encoding='utf-8')
    else:
        old = '''[video]
renderer = "opengl"
window_width = 640
fullscreen = 0
vsync = "on"
fast_boot = true
auto_skip_fmv = true
bios_hle = true
rewind = false
'''
    if not re.search(r'(?m)^[ \t]*\[disc\]', old):
        old = old.rstrip() + '\n\n[disc]\n'
    section = re.search(r'(?ms)^[ \t]*\[disc\][^\n]*\n?(.*?)(?=^[ \t]*\[|\Z)', old)
    rest = re.sub(r'(?m)^[ \t]*(?:path|selected)[ \t]*=.*\n?', '', section[1])
    image = json.dumps(disc.as_posix(), ensure_ascii=False)
    fields = f'path = {image}\nselected = {disc_index}\n'
    text = old[:section.start(1)].rstrip() + '\n' + fields + rest + old[section.end():]
    path.write_text(text, encoding='utf-8')


def stage(build, folder, disc, game=AC1, disc_index=1):
    runtime = link_runtime(build, game)
    title = TITLES[game]
    if not managed_ready(build, game) or not playable(runtime, game):
        raise RuntimeError(f'Run Generate & rebuild for {title.name} before using Link VS.')
    config = Path('games') / game
    with (build / config / 'game.toml').open('rb') as stream:
        serial = tomllib.load(stream).get('game', {}).get('id')
    if serial and serial != title.serial:
        raise ValueError(f'Unexpected game configuration for {title.name}.')
    (folder / config).mkdir(parents=True, exist_ok=True)
    for name in (executable(game), title.binary + '.execution.json'):
        shutil.copy2(runtime / name, folder / name)
    if WINDOWS:
        for source in dict.fromkeys((build, runtime)):
            for dll in source.glob('*.dll'):
                shutil.copy2(dll, folder / dll.name)
    shutil.copy2(build / config / 'game.toml', folder / config / 'game.toml')
    for name in ('game_options.toml', 'input.ini', 'keybinds.ini'):
        source = build / config / name
        if source.is_file():
            shutil.copy2(source, folder / config / name)
            if name != 'game_options.toml':
                shutil.copy2(source, folder / name)
    for name in ('assets', 'bios', 'features/bundled'):
        source = build / name
        if not source.is_dir():
            source = runtime / name
        shutil.copytree(source, folder / name, dirs_exist_ok=True)
    headers = runtime / 'psxrecomp_codegen_include'
    if headers.is_dir():
        shutil.copytree(headers, folder / headers.name, dirs_exist_ok=True)
    settings = folder / 'settings.toml'
    local = folder / config / 'settings.toml'
    role_settings(settings, disc, disc_index)
    if local.exists():
        role_settings(local, disc, disc_index)
    else:
        shutil.copy2(settings, local)


def game_command(folder, game, disc, saves):
    return [folder / executable(game), '--no-launcher', '--game', folder / 'games' / game / 'game.toml',
            '--disc', disc, '--memcard-dir', saves]


def game_environment(build=None):
    # APPIMAGE outranks argv[0] in the native path resolver, bypassing the
    # staged role's settings. Each new connection also owns its own endpoint.
    env = dict(os.environ, PSX_OVERLAY_AUTOCOMPILE_OFF='1', PSX_DEV_INPUT='0')
    for name in ('APPIMAGE', 'PSX_SIO1_FD', 'PSX_SIO1_PORT', 'PSX_SIO1_TOKEN',
                 'PSX_SIO1_PAD', 'PSX_SIO1_DEVICE', 'AC1_LINK_PLAYER',
                 'AC1_LINK_FOLDER', 'PSX_LOAD_SLOT', 'PSX_FORCE_FAST_FORWARD'):
        env.pop(name, None)
    if build is not None:
        player = build / 'unity-player'
        frontend = 'AC1Frontend.dll' if WINDOWS else 'libAC1Frontend.so'
        if (player / frontend).is_file():
            env['AC1_LINK_PLAYER'] = str(player.resolve())
    return env


def default_disc(build, game, disc_index):
    directory = Path('games') / game
    # A shared settings.toml can point to an entirely different title.
    settings = build / directory / 'settings.toml'
    if settings.is_file():
        with settings.open('rb') as stream:
            saved = tomllib.load(stream).get('disc', {})
        if saved.get('path') and (game != MOA or saved.get('selected') == disc_index):
            candidate = build / saved['path']
            if candidate.is_file():
                return candidate
    with (build / directory / 'game.toml').open('rb') as stream:
        config = tomllib.load(stream)['game']
    roster = config.get('discs') or [config.get('disc')]
    if len(roster) < disc_index or not roster[disc_index - 1]:
        raise ValueError('Supply a local disc with --disc.')
    image = Path(roster[disc_index - 1])
    return (build if (build / image).is_file() else ROOT) / image


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--trace', action='store_true')
    parser.add_argument('--disc', type=Path)
    args = parse_title(parser)
    if sys.platform != 'linux':
        parser.error('The local cable currently requires Linux')
    import fcntl
    managed = os.getenv('RECOMPLAUNCHER_DATA')
    default = ROOT if (ROOT / 'setup-files.json').is_file() else ROOT / 'build/linux'
    if managed:
        default = Path(managed) / 'runtime'
    build = runtime_root(Path(os.environ.get('AC1RECOMP_BUILD_DIR') or default).resolve())
    if not args.disc and (build / 'games' / args.game / 'game.toml').is_file():
        args.disc = default_disc(build, args.game, args.disc_index)
    if not args.disc or not args.disc.is_file() or not build.is_dir():
        parser.error(f'Build {TITLES[args.game].name} and supply a local disc')
    args.disc = args.disc.resolve()
    with (build / '.link-local.lock').open('w') as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            parser.error('A local link session is already running')
        base = build if build.name == 'runtime' else ROOT
        folders = [link_dir(base / '.cache/link', args.game) / f'player{i}' for i in (1, 2)]
        for folder in folders:
            stage(build, folder, args.disc, args.game, args.disc_index)
        with card_session(build, args.game, args.memcard_dir) as cards:
            return run_pair(folders, cards, args, build)


def run_pair(folders, cards, args, build=None):
    children = []
    try:
        left, right = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        with left, right:
            for index, (folder, endpoint) in enumerate(zip(folders, (left, right)), 1):
                saves = bind_cards(folder, cards, second=index == 2, game=args.game)
                fd = endpoint.fileno()
                env = game_environment(build)
                env.update(PSX_SIO1_FD=str(fd), PSX_SIO1_PAD=str(index))
                if args.trace:
                    env['PSX_SIO1_TRACE'] = '1'
                with (folder/'game.log').open('w') as log:
                    cmd = game_command(folder, args.game, args.disc, saves)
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
    except (OSError, ValueError, RuntimeError) as exc:
        sys.exit(str(exc))
