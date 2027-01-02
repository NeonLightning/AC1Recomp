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
# Managed setup copies only indexed files into its writable project.
MISSION_INPUTS = ('scripts/precompile_cache.py', 'scripts/ac1_overlay_plan.json',
                  'scripts/ac1_combat.txt', 'scripts/pp_compiler.py', 'scripts/pp_overlay_plan.json',
                  'scripts/moa_compiler.py', 'scripts/moa_overlay_plan.json')
# Setup programs do not render a game. Check the downstream player sources
# explicitly, including the separate copy generated for the opening path.
MOD_SOURCES = ('CMakeLists.txt', 'launcher/hud_mod_loader.cpp', 'launcher/model_mod_loader.cpp',
              'launcher/media_mod_loader.cpp', 'psxrecomp/runtime/include/ac_media.h',
              'psxrecomp/runtime/src/ac_movies.h', 'psxrecomp/runtime/src/mod_runtime.cpp',
              'psxrecomp/runtime/src/gpu_hd_textures.cpp', 'psxrecomp/runtime/include/gpu_hd_textures.h',
              'psxrecomp/runtime/src/duckstation_texture_pack.cpp', 'psxrecomp/runtime/include/duckstation_texture_pack.h',
              'launcher/combat_view.hpp', 'launcher/model_head.hpp', 'launcher/model_glb.hpp', 'launcher/model_parts.hpp',
              'launcher/model_fx.hpp', 'launcher/model_albedo.hpp', 'launcher/model_shadow.hpp',
              'psxrecomp/runtime/include/ac_model.h',
              'psxrecomp/runtime/include/gpu_render.h', 'psxrecomp/runtime/src/gpu_render.c',
              'psxrecomp/runtime/src/gpu_gl_renderer.c', 'psxrecomp/runtime/src/gpu_vk_renderer.c',
              'psxrecomp/runtime/include/texture_image_decode.h', 'psxrecomp/runtime/src/texture_image_decode.cpp',
              'psxrecomp/runtime/src/main.cpp', 'psxrecomp/runtime/src/gte.cpp',
              'psxrecomp/runtime/src/gpu.c', 'psxrecomp/runtime/include/gpu_primitive_reject.h',
              'psxrecomp/runtime/third_party/json11/json11.hpp', 'psxrecomp/runtime/third_party/json11/json11.cpp')
# unity/prepare.py creates the opening renderer after the source export.
MOD_INPUTS = (*MOD_SOURCES, 'psxrecomp/runtime/src/opening/gpu.c', 'psxrecomp/runtime/src/vk-hd.inc')
# Only these original example files belong in the public source tree.
# None go into the setup SDK or the player's installed mod directory.
EXAMPLE_FILES = {
    'hangar-clock': ('hud.json',),
    'solstice': ('head.glb',),
    'solstice-core': ('torso.glb',),
    'solstice-arms': ('shoulder-left.glb', 'shoulder-right.glb', 'upper-arm-left.glb',
                      'upper-arm-right.glb', 'forearm-left.glb', 'forearm-right.glb', 'hand-left.glb'),
    'solstice-weapon-arms': tuple('weapon-' + section + '-' + side + '.glb'
                                  for section in ('arm', 'shoulder', 'upper-arm', 'forearm')
                                  for side in ('left', 'right')),
    'solstice-legs': ('pelvis.glb', 'tank-base.glb', *(section + '-' + side + '.glb'
                       for section in ('thigh', 'shin', 'foot', 'quad-upper-front', 'quad-lower-front',
                                       'quad-upper-rear', 'quad-lower-rear')
                       for side in ('left', 'right'))),
    'solstice-boosters': ('booster-left.glb', 'booster-right.glb'),
    'solstice-rifle': ('rifle-right.glb',),
    'solstice-blade': ('blade-left.glb',),
    'solstice-back-left': ('back-weapon-left.glb', 'back-secondary-left.glb'),
    'solstice-back-right': ('back-weapon-right.glb', 'back-secondary-right.glb'),
}
EXAMPLES = {Path('examples', name, filename) for name, files in EXAMPLE_FILES.items()
            for filename in (*files, 'manifest.toml', 'README.txt')}

# Public links in README.md must also resolve in a clean source export.
PLAYER_GUIDES = ('building.md', 'cheats.md', 'controls.md', 'making-mods.md', 'modding.md', 'mods.md',
                 'replacements.md', 'saves.md', 'setup.md', 'troubleshooting.md', 'undub.md', 'video.md')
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
            or path.parts[:1] in {('mods',), ('replacements',), ('undub',)}
            or path.name.endswith('.pst.music')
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
    # The Unity tree is mostly untracked in the original prototype.
    if public: dest.mkdir(parents=True,exist_ok=False)
    # Export only the reviewed manifest, never editor caches or game data.
    if public:
        manifest=ROOT/'unity/sources.json'
        inputs=json.loads(manifest.read_text())
        inputs['sources.json']=hashlib.sha256(manifest.read_bytes()).hexdigest()
        for name,digest in inputs.items():
            src=ROOT/'unity'/name
            if (forbidden(Path(name)) or src.resolve()!=src or not src.is_relative_to(ROOT/'unity')
                    or hashlib.sha256(src.read_bytes()).hexdigest()!=digest):
                sys.exit('Unsafe or changed Unity input: '+name)
            dst=dest/'unity'/name
            dst.parent.mkdir(parents=True,exist_ok=True)
            shutil.copy2(src,dst)
        peer_test = ROOT/'unity/test_slot_peers.py'
        if peer_test.is_file() and not peer_test.is_symlink():
            shutil.copy2(peer_test, dest/'unity/test_slot_peers.py')
    # Only project and SDK sources. Never walk an installation or compiler output.
    for p in tracked(True):
        rel=p.as_posix()
        if p.parts[0] == 'docs' and (len(p.parts) != 2 or p.name not in PLAYER_GUIDES):
            continue
        note = p.name.lower()
        if (note in {'agent.md', 'agents.md', 'skill.md', 'skills.md', 'claude.md', 'handoff.md'}
                or note.endswith(('-agent.md', '_handoff.md'))
                or rel.startswith('psxrecomp/accuracy/') or rel == 'psxrecomp/tools/mdec_pin/FINDING.md'):
            continue
        # Keep data-only examples in the source archive, out of the installed SDK.
        example = public and p in EXAMPLES
        if not example and rel != 'LINK-VS.md' and p.parts[0] not in {'assets','docs','games','launcher','psxrecomp','recomp-ui','scripts','tools',
                              'CMakeLists.txt','README.md','UI_ASSETS.md','VERSION','framework_pins.txt',
                              'recomplauncher.json','.recomp.json','.gitignore','.github'}:
            continue
        # Keep the private measurement tools and their local cache inputs out
        # of both SDK and source exports, even in a dirty development tree.
        if (p.parts[0] == 'scripts' and not (public and p.name == 'test_ac_preload_hd.cpp')
                and (p.name.startswith((
                'scan_', 'test_scan_', 'SCAN_', 'test_ac_preload', 'test_preload_'))
                or p.name in {'RUNTIME_SCAN.md', 'ac1_cache.json', 'runtime_scan.inc', 'runtime_scan.py',
                              'build_scan_runtime.sh', 'test_precompile_offline.sh', 'test_setup_overlays.py', 'test_mission_entry.cpp'})):
            continue
        if not public and rel in {'scripts/Launcher-Wine.sh','scripts/Launcher.sh','scripts/Link-VS.sh',
                                  'scripts/test_model_head.cpp','scripts/test_model_glb.cpp',
                                  'scripts/test_model_albedo.cpp','scripts/make_texture_detail.cpp',
                                  'scripts/model_test_rig.hpp', 'scripts/test_model_fx.cpp',
                                  'scripts/test_model_parts.cpp', 'scripts/test_player_models.py',
                                  'scripts/test_bundled_tools.py', 'scripts/test_gamebanana.py',
                                  'scripts/test_mod_compatibility.py', 'scripts/test_mod_compatibility.cpp',
                                  'scripts/test_media_mods.py', 'scripts/test_media_mods.cpp',
                                  'scripts/test_ac_movies.sh', 'scripts/test_ac_movies.c'}:
            continue
        if rel.startswith('.github/') and not (public and rel=='.github/workflows/release.yml'):
            continue
        if forbidden(p) or set(p.parts)&{'build','dist','__pycache__','.vscode','.idea','overlay_toolchain'}:
            continue
        if rel.startswith(('psxrecomp/docs/','psxrecomp/.github/','psxrecomp/assets/psxrecomp.',
                           'psxrecomp/recompiler/lib/ELFIO/tests/elf_examples/','recomp-ui/test_data/',
                           'recomp-ui/assets/common/img/brand_mark.tga')):
            continue
        if p.suffix.lower() in {'.pyc','.exe','.dll','.so','.o','.elf','.log','.zip','.appimage'}:
            continue
        if p.parts[0]=='games' and (len(p.parts)<3 or p.parts[1] not in GAMES or
            '/'.join(p.parts[2:]) not in {'catalog_identity.json','codegen_setup.c','codegen_setup.h','mission_wait.h','project_wait.h','master_wait.h',
            'game.toml','game_options.toml','psx_symbols.h','seeds/ghidra_funcs.txt','symbols.toml'}):
            continue
        src=ROOT/p
        if not src.is_file() or src.is_symlink():
            continue
        target=dest/p
        target.parent.mkdir(parents=True,exist_ok=True)
        shutil.copy2(src,target)
    if public:
        for name in sorted(EXAMPLES):
            if not (dest/name).is_file():
                sys.exit(f'Missing example file {name}')
        for guide in PLAYER_GUIDES:
            if not (dest/'docs'/guide).is_file():
                sys.exit('Missing player guide '+guide)
    for name in ('CMakeLists.txt','assets/ac1.png','psxrecomp/bios/openbios.bin','psxrecomp/psxrecomp_cli.py',
                 *MISSION_INPUTS, *MOD_SOURCES):
        if not (dest/name).is_file():
            sys.exit('Missing setup input '+name)

USER_FOLDERS = ('saves', 'mods', 'replacements')


def public_files(ext):
    return {'recomplauncher.json', *(name + ext for name in ('ArmoredCoreLauncher', *HOSTS))}


def layout(package, ext):
    """Promote only the four setup programs and SDK manifest after indexing."""
    runtime = package / 'runtime'
    top = public_files(ext)
    if not (runtime/'setup-files.json').is_file() or any(not (runtime/name).is_file() for name in top):
        sys.exit('Incomplete setup staging tree')
    if set(package.iterdir()) != {runtime}:
        sys.exit('Expected a fresh staging folder with only runtime/')
    for folder in USER_FOLDERS:
        (package / folder).mkdir()
    for name in top:
        (runtime / name).rename(package / name)


def check_archive(path):
    win=path.suffix=='.zip'
    ext='.exe' if win else ''
    with (zipfile.ZipFile(path) if win else tarfile.open(path)) as package:
        if not win:
            # Clang aliases share an inode. A renamed archive root must also
            # update each hard-link target or plain tar extraction will fail.
            regular=set()
            for member in package.getmembers():
                if member.isfile():
                    regular.add(member.name)
                elif member.islnk():
                    if (member.linkname not in regular or
                            member.linkname.split('/',1)[0] != member.name.split('/',1)[0]):
                        sys.exit('Broken archive hard link: '+member.name)
                    regular.add(member.name)
        names=package.namelist() if win else package.getnames()
        files={}
        top = public_files(ext)
        empty = set()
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
            elif p.as_posix() in USER_FOLDERS:
                member = package.getinfo(entry) if win else package.getmember(entry)
                if not (member.is_dir() if win else member.isdir()):
                    sys.exit('Invalid user directory '+entry)
                empty.add(p.as_posix())
                continue
            elif p.as_posix() not in top:
                sys.exit('Unexpected top-level release entry: '+entry)
            if forbidden(p) or p.name in {'psxrecomp.png','brand_psx.tga','brand_mark.tga','flags.png'}:
                sys.exit('Unwanted release file '+entry)
            files[p.as_posix()]=entry
        if empty != set(USER_FOLDERS) or not top.issubset(files):
            sys.exit('Missing public executable, manifest or empty user folder')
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
                     *MISSION_INPUTS, *MOD_INPUTS,
                     'scripts/undub.py','scripts/dump_fmvs.py','psxrecomp/runtime/src/undub.hpp',
                     'launcher/native_analog.hpp','launcher/hard_lock.hpp','launcher/title_start.hpp','launcher/title_setup.h',
                     'psxrecomp/runtime/src/ac_pack_paths.hpp',
                     'psxrecomp/runtime/src/frame-skip.h',
                     'psxrecomp/runtime/src/ac_live_menu.inc','psxrecomp/runtime/include/ac_menu_options.hpp','psxrecomp/runtime/include/ac_state_compat.h',
                     'psxrecomp/runtime/include/ac_pp_save_layout.h',
                     'psxrecomp/runtime/src/ac_preload_combat.hpp','psxrecomp/runtime/src/ac_preload_pp.hpp',
                     'psxrecomp/runtime/src/ac_preload_moa.hpp',
                     'psxrecomp/runtime/include/ac_vs.hpp',
                     'launcher/music.inc','launcher/music_titles.hpp','psxrecomp/runtime/src/music.hpp',
                     'psxrecomp/runtime/src/music_xa.h','psxrecomp/runtime/src/music_decoder.c',
                     'psxrecomp/runtime/src/music_decoder.h','psxrecomp/third_party/music/miniaudio.h',
                     'psxrecomp/third_party/music/stb_vorbis.c',
                     'launcher/link_vs.inc', 'psxrecomp/runtime/include/link_pad.hpp',
                     'psxrecomp/runtime/include/mod_semver.hpp',
                     'launcher/gamebanana.inc', 'scripts/gamebanana.py', 'scripts/pack_media.py',
                     'launcher/mod_panel.inc', 'launcher/mod_settings.cpp', 'launcher/mod_settings.hpp',
                     'launcher/ra/client.cpp', 'launcher/ra/CMakeLists.txt', 'launcher/ra/rcheevos/LICENSE',
                     'launcher/ra/panel.inc', 'launcher/ra/runtime.inc',
                     'launcher/ra/game_bridge.c', 'launcher/ra/recomp/rl_ra.c',
                     'launcher/ra/recomp/LICENSE', 'launcher/ra/recomp/cjson/LICENSE',
                     *[f'features/bundled/psx.presentation.bezel/1.0.0/bezels/{name}.png'
                       for name in ('raven', 'eclipse', 'crown')],
                     'psxrecomp/runtime/src/sio1_link.inc', 'scripts/link_local.py',
                     'scripts/link_network.py', 'scripts/link_windows.py',
                     'overlay_toolchain/python/python.exe' if win else 'overlay_toolchain/python/bin/python3',
                     'psxrecomp/recompiler/build/libchdr'+('.dll' if win else '.so'),
                     'psxrecomp/psxrecomp_cli.py','bios/openbios.bin','assets/ac1.png',
                     'ArmoredCoreLauncher'+ext,'psxrecomp/recompiler/build/psxrecomp-game'+ext,
                     'psxrecomp/recompiler/build/psxrecomp-bios'+ext]+['games/'+g+'/game.toml' for g in GAMES]:
            if item not in files:
                sys.exit('Missing setup file '+item)
        def contents(name):
            entry = files[name]
            return package.read(entry) if win else package.extractfile(entry).read()
        index = json.loads(contents('setup-files.json'))
        for name in MISSION_INPUTS:
            if index.get(name) != hashlib.sha256(contents(name)).hexdigest():
                sys.exit('Missing or changed mission schedule input '+name)
        for name in MOD_INPUTS:
            if index.get(name) != hashlib.sha256(contents(name)).hexdigest():
                sys.exit('Missing or changed mod loader input '+name)
        if not win:
            tools = ('bin/clang','bin/clang++','bin/ld.lld','bin/cmake','bin/ninja',
                     'bin/llvm-ar','bin/llvm-ranlib','python/bin/python3')
            resources = ('retcomm-toolchain.json','deps/lib/libSDL3.a','deps/lib/libz.a',
                         'sysroot/usr/include/GL/gl.h','sysroot/usr/include/curl/curl.h',
                         'sysroot/usr/lib/x86_64-linux-gnu/libGL.so',
                         'sysroot/usr/lib/x86_64-linux-gnu/libcurl.so')
            for name in tools + resources:
                entry = files.get('toolchain/' + name)
                member = package.getmember(entry) if entry else None
                if not member or not (member.isfile() or member.islnk()):
                    sys.exit('Incomplete Linux toolchain: ' + name)
                if name in tools and not member.mode & 0o111:
                    sys.exit('Non-executable build tool: ' + name)
            if any(k.startswith('toolchain/') for k in index):
                sys.exit('Do not copy the build toolchain into managed profiles')
        manifest='windows-player.json' if win else 'player.json'
        expected=json.loads((ROOT/'unity'/manifest).read_text())
        frontend='AC1Frontend.dll' if win else 'libAC1Frontend.so'
        expected[frontend]=index.get('unity-player/'+frontend)
        offsets = {key: i for i,key in enumerate(files)}
        for name in sorted(expected, key=lambda n: offsets.get('unity-player/'+n, -1)):
            digest=expected[name]
            key='unity-player/'+name
            if not digest or key not in files or index.get(key)!=digest or hashlib.sha256(contents(key)).hexdigest()!=digest:
                sys.exit('Invalid Unity payload '+key)
        if any(k.startswith('unity-player/') and k[13:] not in expected
               and (not package.getinfo(files[k]).is_dir() if win else package.getmember(files[k]).isfile()) for k in files):
            sys.exit('Unexpected Unity payload')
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
    parser.add_argument('action', choices=['tree','build','export','sdk','archive','layout'])
    parser.add_argument('path',nargs='?',type=Path)
    parser.add_argument('--windows',action='store_true')
    args=parser.parse_args()
    if args.action=='tree': check_tree()
    elif args.action=='build': check_build(args.path,'.exe' if args.windows else '')
    elif args.action=='archive': check_archive(args.path)
    elif args.action=='layout': layout(args.path,'.exe' if args.windows else '')
    else: export(args.path,args.action=='export')
