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
# Session flags use the existing launcher/cheats.hpp mask. Each game applies
# its own allow-list and network / achievement checks in the runtime.
CHEATS = {'credits': 1, 'ap': 2, 'energy': 4, 'ammo': 8, 'parts': 16,
          'plus': 32, 'time': 64, 'weak': 128}
MEDIA = ('armored-core-1.0', 'armored-core-1.1', 'project-phantasma', 'master-of-arena')


class WrongDisc(ValueError):
    """Return the player to just the affected Easy Setup input."""

    def __init__(self, key):
        expected = {
            'ac1': 'Armored Core USA v1.0 (SCUS-94182) or v1.1 (SLUS-01323)',
            'acpp': 'Project Phantasma USA (SLUS-00670)',
            'moa1': 'Master of Arena USA Disc 1 (SLUS-01030)',
            'moa2': 'Master of Arena USA Disc 2 (SLUS-01081)',
        }
        super().__init__(f'wrong-input {key} Select {expected[key]}. Check your CHD, raw ISO or BIN/CUE dump.')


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
                fields = line.rstrip().split(' ', 3)
                if (len(fields) == 4 and fields[0] == 'AC1CACHE'
                        and fields[1].isdecimal() and fields[2].isdecimal() and int(fields[2])):
                    progress(.55 + .40 * min(int(fields[1]) / int(fields[2]), 1), fields[3])
                else:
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


def disc_hashes(prep, slot):
    hashes = prep['known_sha1']
    numbers = prep.get('known_disc_numbers', [1] * len(hashes))
    return [digest for digest, number in zip(hashes, numbers, strict=True) if number == slot]


def refresh_mission_mode(data, title, meta, mode):
    # A new policy is a cache operation. Keep the generated game and
    # discard no pre-existing modules. Ordinary repeat setup stays cheap.
    if (not mode or title not in ('armored-core', 'project-phantasma', 'master-of-arena') or not (sys.platform.startswith('linux') or sys.platform == 'win32')
            or os.environ.get('AC1_PRECACHE') == '0'):
        return
    backend = os.getenv('PSX_OVERLAY_BACKEND') or meta.get('runtime', {}).get('overlay_backend', 'auto')
    helper = data / 'scripts/precompile_cache.py'
    if str(backend).lower() not in ('auto', 'gcc', '') or not helper.is_file():
        return
    # Repeat setup without a mode returns above. Explicitly choosing Combat
    # focused on Windows also upgrades an already generated on-demand player.
    setup = ('--setup-dir', data) if sys.platform == 'win32' and mode == 'combat' else ()
    run(helper, '--project-root', data, '--runtime-dir', data,
        '--game', title, '--scope', 'mapped', '--mode', mode, *setup)


def prepare(data, title, sources, version, cache_mode=None):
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
        if not path.is_file() or path.suffix.lower() not in ('.chd', '.cue', '.bin', '.iso'):
            raise WrongDisc(keys[i])
        lib = None
        if path.suffix.lower() == '.chd':
            lib = ensure_chd_reader(data, report, build=False)
            if lib is None:
                raise ValueError('Missing packaged CHD reader')
            os.environ[LIB_ENV] = str(lib)
        try:
            identity = verify_disc_path(path, prep, skip_hash=False, progress=report, chd_lib=lib)
        except (DiscVerifyError, ValueError, FileNotFoundError) as error:
            raise WrongDisc(keys[i]) from error
        allowed = disc_hashes(prep, i + 1)
        if identity['sha1'] not in allowed:
            raise WrongDisc(keys[i])
        if current and len(allowed) > 1:
            receipt = cues[i].with_suffix('.disc-receipt.json')
            try:
                previous = json.loads(receipt.read_text())['source_data_track']['sha1']
            except (OSError, ValueError, KeyError, TypeError):
                previous = None
            current = previous == identity['sha1']
    if current:
        refresh_mission_mode(data, title, meta, cache_mode)
        return False
    marker.unlink(missing_ok=True)
    if len(sources) != len(keys):
        raise ValueError(f'Choose all discs for {title}')
    common = ['--config', config, '--project-root', data]
    if len(cues) == 2:
        progress(.18, 'Preparing Master of Arena disc 2')
        run(cli.parent / 'tools/prepare_disc.py', *common, '--cue-name', cues[1].name,
            '--bin-name', cues[1].with_suffix('.bin').name, '--boot-exe', 'SLUS_010.81', sources[1])
    progress(.26, 'Generating ' + game['name'])
    # Keep the adapter offline even if part of the archive was lost.
    common.append('--no-toolchain-download')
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
    shutil.copytree(build / 'features/bundled', data / 'features/bundled', dirs_exist_ok=True)
    if not all(c.is_file() for c in cues):
        raise ValueError('Missing prepared disc')
    tmp = marker.with_suffix('.tmp')
    tmp.write_text(version)
    tmp.replace(marker)
    return True


def replacement_folder(profile, title, meta, cue):
    pack = title
    if title == 'armored-core':
        # The prepared AC1 executable uses the same serial for both revisions.
        # The receipt still identifies the player's original data track.
        pack = 'armored-core-1.0'
        try:
            sha = json.loads(cue.with_suffix('.disc-receipt.json').read_text())['source_data_track']['sha1']
            prep = meta['prepare_disc']
            boot = prep['known_boot_exes'][prep['known_sha1'].index(sha)]
            if boot == 'SLUS_013.23':
                pack = 'armored-core-1.1'
        except (OSError, KeyError, ValueError, IndexError, TypeError):
            pass
    return profile / 'replacements' / pack


def main():
    # The embedded interpreter runs with -I and ignores PYTHONUTF8.
    # Redirected Windows streams otherwise reject Unicode emitter output.
    if os.name == 'nt':
        for stream in (sys.stdout, sys.stderr):
            if stream is not None:
                stream.reconfigure(encoding='utf-8')
        pack = INSTALL / 'toolchain'
        os.environ['RETCOMM_TOOLCHAIN_DIR'] = str(pack)
    parser = argparse.ArgumentParser()
    parser.add_argument('--prepare', action='store_true')
    parser.add_argument('--mission-cache', choices=('combat','quick','load','full'),
                        help='AC1 US 1.0 missions, US 1.1 pilot test, Project Phantasma and Master of Arena combat. New setups default to combat. Existing builds keep their policy unless you specify one.')
    parser.add_argument('--title', choices=TITLES)
    parser.add_argument('--disc', type=int, choices=(1, 2))
    parser.add_argument('--save-loading', choices=('on', 'off'))
    parser.add_argument('--lock-30fps', choices=('on', 'off'))
    parser.add_argument('--mods-menu', action='store_true', help='Edit installed local add-ons before Play.')
    parser.add_argument('--cheat', action='append', choices=CHEATS, default=[])
    for name in ('undub', 'movies', 'music'):
        parser.add_argument('--' + name, choices=('on', 'off'))
    mod_options = {
        'resolution': ('off', *(str(i) + 'x' for i in range(2, 13))),
        'pgxp': ('off', 'on'),
        'ram': ('off', 'on'),
        'cdspeed': ('off', '2', '4', '8', '16', '32'),
        'filter': ('off', 'sharp', 'smooth'),
        'post': ('off', 'fxaa', 'fxaa_hq'),
        'textures': ('off', 'on'),
        'bezel': ('off', 'raven', 'eclipse', 'crown'),
        'crt': ('off', 'crt', 'composite', 'trinitron'),
        'audio': ('off', 'on'),
        'loading': ('off', 'on'),
        'rewind': ('off', 'on'),
    }
    for name, values in mod_options.items():
        parser.add_argument('--mod-' + name, choices=values)
    for _, keys in TITLES.values():
        for key in keys:
            parser.add_argument('--' + key, type=Path)
    args = parser.parse_args()
    if args.prepare and os.name == 'nt' and not (INSTALL / 'toolchain/bin/cmake.exe').is_file():
        parser.error('Bundled build tools are missing. Extract the complete package again.')
    if args.mission_cache:
        if not args.prepare:parser.error('--mission-cache requires --prepare')
        os.environ['AC1_MISSION_CACHE']=args.mission_cache
    profile = Path(os.environ['RECOMPLAUNCHER_DATA']).resolve()
    data = profile / 'runtime'
    if INSTALL.is_relative_to(profile) or data.resolve() == INSTALL:
        raise ValueError('Use a dedicated RecompLauncher data folder')
    for folder in ('runtime/cache', 'runtime/logs', 'runtime/undub', 'saves', 'mods/installed'):
        (profile / folder).mkdir(parents=True, exist_ok=True)
    for pack in MEDIA:
        for kind in ('dump/fmv', 'dump/textures', 'music'):
            (profile / 'replacements' / pack / kind).mkdir(parents=True, exist_ok=True)
    os.environ.update(RETCOMM_TOOLCHAIN_CACHE=str(data / 'toolchain'),
                      XDG_CACHE_HOME=str(data / 'cache'), PYTHONDONTWRITEBYTECODE='1',
                      PYTHONUTF8='1', PYTHONNOUSERSITE='1')
    os.environ.setdefault('CMAKE_BUILD_PARALLEL_LEVEL', str(min(os.cpu_count() or 2, 6)))
    index = INSTALL / 'setup-files.json'
    version = digest(index)
    # prepare.done is shared by the pack. Keep per-title checks too so
    # installing one game can never start another game's setup host.
    ready = data / 'games/prepared.json'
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
            rebuilt = False
            for title, sources in selected.items():
                if sources and len(sources) != len(TITLES[title][1]):
                    raise WrongDisc(next(k for k in TITLES[title][1] if not getattr(args, k)))
                rebuilt |= prepare(data, title, sources, version, args.mission_cache)
            built = {}
            for name, (base, _) in TITLES.items():
                marker = data / 'games' / name / 'prepared.json'
                if marker.is_file() and marker.read_text() == version and (data / (base + EXT)).is_file():
                    built[name] = version
            tmp = ready.with_suffix('.tmp')
            tmp.write_text(json.dumps(built), encoding='utf-8')
            tmp.replace(ready)
            progress(1, 'Ready to play' if rebuilt else 'Already built')
        return 0
    if not args.title:
        parser.error('Pick a title in RecompLauncher')
    config = data / 'games' / args.title / 'game.toml'
    exe = data / (TITLES[args.title][0] + EXT)
    marker = config.with_name('prepared.json')
    if (not ready.is_file() or json.loads(ready.read_text(encoding='utf-8')).get(args.title) != version
            or not exe.is_file() or not marker.is_file() or marker.read_text() != version):
        print('Run Easy Setup for this game first.', file=sys.stderr)
        return 20
    meta = tomllib.loads(config.read_text(encoding='utf-8'))
    game = meta['game']
    roster = game.get('discs') or [game['disc']]
    slot = 1
    if len(roster) > 1 and (data / 'settings.toml').is_file():
        settings = tomllib.loads((data / 'settings.toml').read_text(encoding='utf-8'))
        slot = settings.get('disc', {}).get('selected', 1)
    if args.disc:
        slot = args.disc
    if args.lock_30fps:
        os.environ['AC1_LOCK_30FPS'] = '1' if args.lock_30fps == 'on' else '0'
    if args.title == 'armored-core' and args.save_loading:
        os.environ['AC1_FAST_SAVE_LOAD'] = '1' if args.save_loading == 'on' else '0'
    # "Use game settings" must not inherit an override from a parent session.
    for name in mod_options:
        key = 'AC1_RL_' + name.upper()
        choice = getattr(args, 'mod_' + name)
        if choice:
            os.environ[key] = choice
        else:
            os.environ.pop(key, None)
    os.environ.pop('AC1_RL_MUSIC', None)
    cue = data / roster[1 if slot == 2 and len(roster) > 1 else 0]
    if not cue.is_file() or not cue.with_suffix('.bin').is_file():
        print('Prepared disc missing. Run Easy Setup again.', file=sys.stderr)
        return 20
    if args.mods_menu:
        editor = INSTALL.parent / ('ArmoredCoreLauncher' + EXT)
        result = subprocess.call([editor, '--edit-local-mods', args.title], cwd=data)
        if result:
            return 0 if result == 2 else result
    pack = replacement_folder(profile, args.title, meta, cue)
    # Accept older managed profiles without re-enabling loose media lookup.
    os.environ.pop('AC1_RL_MOVIES', None)
    if args.movies:
        os.environ['AC1_RL_MOVIES'] = args.movies
    if args.undub:
        os.environ['AC1_UNDUB'] = str(data / 'undub') if args.undub == 'on' else ''
    if args.music:
        index = list(TITLES).index(args.title)
        os.environ['AC1_MUSIC_DIR'] = str(pack / 'music')
        os.environ['AC1_MUSIC'] = f"{index}|{data / 'launcher.ini'}" if args.music == 'on' else ''
        os.environ['AC1_RL_MUSIC'] = args.music
    if args.cheat:
        mask = sum(CHEATS[name] for name in set(args.cheat))
        os.environ['AC1_CHEATS'] = f"{game['id']}:{mask}"
    return subprocess.call([exe, '--no-launcher', '--game', config, '--disc', cue,
                            '--memcard-dir', profile / 'saves'], cwd=data)


if __name__ == '__main__':
    try:
        sys.exit(main())
    except WrongDisc as error:
        print(error, flush=True)
        sys.exit(1)
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as error:
        print(f'AC1Recomp: {error}', file=sys.stderr)
        sys.exit(1)
