"""Validate setup builds and export source without local game data or Git history."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
GAMES = ('armored-core', 'project-phantasma', 'master-of-arena')
HOSTS = ('AC1', 'ArmoredCoreProjectPhantasma', 'ArmoredCoreMasterOfArena')
MARKER = b'This executable is the first-run setup host'
SERIAL = re.compile(r'(?:SCUS|SLUS|SLES|SCES|SLPS|SCPS)[_-]\d{3}[.]?\d{2}', re.I)
PRIVATE = {'.git', '.cache', 'disc', 'saves', 'cache', 'prepared_disc', 'overlay_captures.json.d',
           'recompdata', 'build-linux', 'build-windows', 'build-cpu-opt', 'build-recompiler'}
DATA = {'.acu', '.xdelta', '.vcdiff', '.iso', '.img', '.chd', '.cue', '.mcd', '.mcr', '.pst', '.sub', '.ccd', '.rom', '.ranges'}
STATE = {'settings.toml','launcher.ini','launcher-window.ini','config.ini','keybinds.ini','input.ini',
         'state.toml','disc.cfg','bios.cfg','rom.cfg','overlay_captures.json'}

def forbidden(path):
    parts = set(path.parts)
    return (path.is_absolute() or '..' in parts or bool(parts & PRIVATE)
            or (len(path.parts)>2 and path.parts[0]=='mods' and path.parts[2] in {'dump','replacement'})
            or (path.parts[:2] == ('mods','texture-packs') and len(path.parts)>3
                and path.parts[3] in {'fmvs','dumps'})
            or path.parts[:2] in {('mods','music'), ('mods','videos')} or path.name.endswith('.pst.music')
            or ('generated' in parts and 'games' in parts)
            or path.suffix.lower() in DATA or path.name in STATE
            or SERIAL.match(path.name) or (path.suffix.lower()=='.bin' and
            path.as_posix() not in ('bios/openbios.bin','psxrecomp/bios/openbios.bin')))

def check_build(folder, ext):
    cache = (folder/'CMakeCache.txt').read_text()
    for setting in ('PSXRECOMP_FORCE_SETUP_HOST:BOOL=ON','PSXRECOMP_REQUIRE_GAME_C:BOOL=OFF','PSX_SETUP_WIZARD:BOOL=ON'):
        if setting not in cache.splitlines():
            sys.exit(f'Release requires {setting}')
    if 'AC1_RETROACHIEVEMENTS:BOOL=ON' not in cache:
        sys.exit('Release manifest requires RetroAchievements support')
    plan = (folder/'build.ninja').read_text().replace(chr(92),'/')
    if 'PSX_HAS_GAME_DISPATCH' in plan or re.search('games/[^/]+/generated/',plan):
        sys.exit('Game code in build graph')
    for game, name in zip(GAMES, HOSTS):
        commands = subprocess.check_output(['ninja','-C',str(folder),'-t','commands','psx-'+game],text=True)
        if not all(x in commands for x in ('PSX_GAME_SETUP_HOST=1','PSX_HAS_SETUP_WIZARD=1')):
            sys.exit(f'{game} missing setup host or wizard')
        if MARKER not in (folder/(name+ext)).read_bytes():
            sys.exit(f'{name} is not a setup host')
    print('Verified all three first-run setup hosts')

def tracked(extra=False):
    args = ['git','ls-files','-z','--cached']
    if extra:
        args += ['--others','--exclude-standard']
    return (Path(os.fsdecode(s)) for s in subprocess.check_output(args,cwd=ROOT).split(b'\0') if s)

def check_tree():
    for p in tracked():
        if p.is_relative_to('psxrecomp/runtime/tests/fixtures/memcards') or p.as_posix() in {
            'psxrecomp/runtime/tests/test_card_synth.mcd', 'psxrecomp/tools/cycle_testrom/disc/SYSTEM.CNF',
            'psxrecomp/tools/cycle_testrom/disc/cyctest.xml', 'recomp-ui/keybinds.ini',
            'recomp-ui/test_data/msu1_demo_vanilla.rom'}:
            continue
        if (p.parts[0] in ('build','dist') or forbidden(p)
                or p.name in {x+ext for x in HOSTS for ext in ('','.exe')}):
            sys.exit(f'Private or generated input tracked: {p}')

def export(dest, public):
    # Only project and SDK sources. Never walk an installation or compiler output.
    if public:
        dest.mkdir(parents=True,exist_ok=False)
    for p in tracked(True):
        rel=p.as_posix()
        if rel != 'LINK-VS.md' and p.parts[0] not in {'assets','games','launcher','mods','psxrecomp','recomp-ui','scripts','tools',
                              'CMakeLists.txt','README.md','UI_ASSETS.md','VERSION','framework_pins.txt',
                              'recomplauncher.json','.recomp.json','.gitignore','.github'}:
            continue
        if not public and rel in {'scripts/Launcher-Wine.sh','scripts/Launcher.sh','scripts/Link-VS.sh'}:
            continue
        if rel.startswith('.github/') and not (public and rel=='.github/workflows/release.yml'):
            continue
        if forbidden(p) or set(p.parts)&{'build','dist','__pycache__','.vscode','.idea','overlay_toolchain'}:
            continue
        if rel.startswith(('psxrecomp/docs/','psxrecomp/.github/','psxrecomp/assets/psxrecomp.',
                           'psxrecomp/recompiler/lib/ELFIO/tests/elf_examples/','recomp-ui/test_data/',
                           'recomp-ui/assets/common/img/brand_mark.tga','mods/packages/')):
            continue
        if p.suffix.lower() in {'.pyc','.exe','.dll','.so','.o','.elf','.log','.zip','.appimage'}:
            continue
        if p.parts[0]=='games' and (len(p.parts)<3 or p.parts[1] not in GAMES or
            '/'.join(p.parts[2:]) not in {'catalog_identity.json','codegen_setup.c','codegen_setup.h','mission_wait.h',
            'game.toml','game_options.toml','psx_symbols.h','seeds/ghidra_funcs.txt','symbols.toml'}):
            continue
        src=ROOT/p
        if not src.is_file() or src.is_symlink():
            continue
        target=dest/p
        target.parent.mkdir(parents=True,exist_ok=True)
        shutil.copy2(src,target)
    for name in ('CMakeLists.txt','assets/ac1.png','psxrecomp/bios/openbios.bin','psxrecomp/psxrecomp_cli.py'):
        if not (dest/name).is_file():
            sys.exit('Missing setup input '+name)

def check_archive(path):
    win=path.suffix=='.zip'
    ext='.exe' if win else ''
    with (zipfile.ZipFile(path) if win else tarfile.open(path)) as package:
        names=package.namelist() if win else package.getnames()
        files={}
        top = {'ArmoredCoreLauncher'+ext, 'README.txt', 'recomplauncher.json'}
        for entry in names:
            raw=Path(entry.replace(chr(92),'/'))
            if raw.is_absolute() or '..' in raw.parts or not raw.parts[0].startswith('armored-core-recomp-'):
                sys.exit('Unsafe archive path '+entry)
            p=Path(*raw.parts[1:])
            if not p.parts:
                continue
            if p.parts[0] == 'runtime':
                p = Path(*p.parts[1:])
                if not p.parts:
                    continue
                if p.as_posix() in top:
                    sys.exit('Duplicate launcher file in runtime: '+entry)
            elif p.as_posix() not in top:
                sys.exit('Unexpected top-level release entry: '+entry)
            if forbidden(p) or p.name in {'psxrecomp.png','brand_psx.tga','brand_mark.tga','flags.png'}:
                sys.exit('Unwanted release file '+entry)
            files[p.as_posix()]=entry
        if win:
            for name in ("retcomm-toolchain.json", "bin/cmake.exe", "bin/ninja.exe",
                         "bin/clang.exe", "bin/clang++.exe", "bin/ld.lld.exe",
                         "python/python.exe", "include/GL/gl.h",
                         "x86_64-w64-mingw32/lib/libopengl32.a",
                         "deps/lib/libSDL3.a", "deps/lib/libz.a"):
                if 'toolchain/' + name not in files:
                    sys.exit('Incomplete Windows toolchain: ' + name)
        if win and 'Launcher-Wine.sh' not in files:
            sys.exit('Missing Wine launcher')
        for item in ['README.txt','recomplauncher.json','scripts/recomplauncher.py','setup-files.json',
                     'scripts/undub.py','scripts/dump_fmvs.py','psxrecomp/runtime/src/undub.hpp',
                     'launcher/native_analog.hpp','launcher/hard_lock.hpp','psxrecomp/runtime/src/ac_movies.h',
                     'psxrecomp/runtime/src/ac_pack_paths.hpp',
                     'psxrecomp/runtime/src/ac_live_menu.inc','psxrecomp/runtime/include/ac_menu_options.hpp','psxrecomp/runtime/include/ac_state_compat.h',
                     'psxrecomp/runtime/include/ac_vs.hpp',
                     'launcher/music.inc','launcher/music_titles.hpp','psxrecomp/runtime/src/music.hpp',
                     'psxrecomp/runtime/src/music_xa.h','psxrecomp/runtime/src/music_decoder.c',
                     'psxrecomp/runtime/src/music_decoder.h','psxrecomp/third_party/music/miniaudio.h',
                     'psxrecomp/third_party/music/stb_vorbis.c',
                     'launcher/link_vs.inc', 'psxrecomp/runtime/include/link_pad.hpp',
                     'launcher/mod_panel.inc', 'launcher/mod_settings.cpp', 'launcher/mod_settings.hpp',
                     'launcher/ra/client.cpp', 'launcher/ra/CMakeLists.txt', 'launcher/ra/rcheevos/LICENSE',
                     'launcher/ra/panel.inc', 'launcher/ra/runtime.inc',
                     'launcher/ra/game_bridge.c', 'launcher/ra/recomp/rl_ra.c',
                     'launcher/ra/recomp/LICENSE', 'launcher/ra/recomp/cjson/LICENSE',
                     *[f'mods/bundled/psx.presentation.bezel/1.0.0/bezels/{name}.png'
                       for name in ('raven', 'eclipse', 'crown')],
                     'psxrecomp/runtime/src/sio1_link.inc', 'scripts/link_local.py',
                     'scripts/link_network.py', 'scripts/link_windows.py',
                     'overlay_toolchain/python/python.exe' if win else 'overlay_toolchain/python/bin/python3',
                     'psxrecomp/recompiler/build/libchdr'+('.dll' if win else '.so'),
                     'CMakeLists.txt','psxrecomp/psxrecomp_cli.py','bios/openbios.bin','assets/ac1.png',
                     'ArmoredCoreLauncher'+ext,'psxrecomp/recompiler/build/psxrecomp-game'+ext,
                     'psxrecomp/recompiler/build/psxrecomp-bios'+ext]+['games/'+g+'/game.toml' for g in GAMES]:
            if item not in files:
                sys.exit('Missing setup file '+item)
        def contents(name):
            entry = files[name]
            return package.read(entry) if win else package.extractfile(entry).read()
        index = json.loads(contents('setup-files.json'))
        for part in ('vulkan/vulkan.h', 'vulkan/vulkan_core.h', 'vk_shaders_spv.h', 'LICENSE.txt'):
            key = 'psxrecomp/third_party/ac-vulkan/' + part
            if key not in files or index.get(key) != hashlib.sha256(contents(key)).hexdigest():
                sys.exit('Missing or invalid offline Vulkan dependency ' + key)
        deps = (ROOT/'psxrecomp/third_party/deps.manifest').read_text()
        _, name, digest, _ = next(line.split() for line in deps.splitlines()
                                  if line.startswith('psx_libwebp '))
        decoder = 'psxrecomp/third_party/' + name
        if (decoder not in files or index.get(decoder) != digest
                or hashlib.sha256(contents(decoder)).hexdigest() != digest):
            sys.exit('Missing or invalid offline WebP source in setup package')
        manifest = files['recomplauncher.json']
        content = package.read(manifest) if win else package.extractfile(manifest).read()
        if content != (ROOT/'recomplauncher.json').read_bytes():
            sys.exit('RecompLauncher manifest mismatch')
        for name in HOSTS:
            entry=files[name+ext]
            data=package.read(entry) if win else package.extractfile(entry).read()
            if MARKER not in data:
                sys.exit('Full game executable in release: '+entry)
    print('Verified setup archive',path)

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['tree','build','export','sdk','archive'])
    parser.add_argument('path',nargs='?',type=Path)
    parser.add_argument('--windows',action='store_true')
    args=parser.parse_args()
    if args.action=='tree': check_tree()
    elif args.action=='build': check_build(args.path,'.exe' if args.windows else '')
    elif args.action=='archive': check_archive(args.path)
    else: export(args.path,args.action=='export')
