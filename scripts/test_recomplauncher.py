"""Offline checks for the packaged RecompLauncher profile and adapter."""
import json
import os
import re
from pathlib import Path
import sys
import subprocess
import tempfile
import tomllib
import unittest
from unittest.mock import patch

import recomplauncher as adapter

ROOT = Path(__file__).resolve().parents[1]
PROFILE = json.loads((ROOT / 'recomplauncher.json').read_text())


class ManagedLaunch(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name).resolve()
        self.profile = self.root / 'recompdata'
        self.data = self.profile / 'runtime'
        (self.root / 'setup-files.json').write_text('{}')
        self.version = adapter.digest(self.root / 'setup-files.json')
        self.enterContext(patch.object(adapter, 'INSTALL', self.root))
        self.enterContext(patch.dict(os.environ, RECOMPLAUNCHER_DATA=str(self.profile)))

    def play(self, *args):
        with patch.object(sys, 'argv', ['adapter', *args]), patch.object(
            adapter.subprocess, 'call', return_value=0
        ) as child:
            result = adapter.main()
            return result, child.call_args

    @unittest.skipUnless(sys.platform.startswith('linux'), 'Linux AppImage')
    def test_managed_apprun_exposes_data_root_without_image_override(self):
        source = (ROOT / 'scripts/build_appimage.sh').read_text()
        start = source.index('cat >"${TEMP}/AppRun" <<EOF')
        end = source.index('\nEOF', start) + 4
        env = dict(os.environ, TEMP=str(self.root), NAME='kit', TOOL_ID='test',
                   VERSION='test', BUILD_ID='test', APPIMAGE='/other/path/test.AppImage')
        subprocess.run(['bash', '-eu', '-c', source[start:end]], env=env, check=True)
        launcher = self.root / 'usr/share/kit/project/ArmoredCoreLauncher'
        launcher.parent.mkdir(parents=True)
        launcher.write_text('#!/bin/sh\nset -eu\ntest -z "${APPIMAGE:-}"\n'
                            'echo "$RECOMPLAUNCHER_DATA"\necho "$RETCOMM_TOOLCHAIN_DIR"\n')
        launcher.chmod(0o755)
        sdk = self.data / 'cache/ACRecomp/toolchain-test'
        files = ('bin/clang', 'bin/clang++', 'bin/cmake', 'bin/ninja', 'bin/llvm-ar',
                 'bin/llvm-ranlib', 'python/bin/python3', 'bin/ld.lld')
        resources = ('retcomm-toolchain.json', 'deps/lib/libSDL3.a', 'deps/lib/libz.a',
                     'sysroot/usr/include/GL/gl.h', 'sysroot/usr/include/curl/curl.h',
                     'sysroot/usr/lib/x86_64-linux-gnu/libGL.so',
                     'sysroot/usr/lib/x86_64-linux-gnu/libcurl.so')
        for tool in files + resources:
            src = launcher.parent.parent / 'toolchain' / tool
            src.parent.mkdir(parents=True, exist_ok=True)
            src.write_text('cached from package')
            if tool in files:
                src.chmod(0o755)
        overlay = sdk.parent / 'overlays/cache/keep'
        for damage in ('fresh', 'missing', 'empty', 'linker', 'metadata', 'sysroot', 'reuse'):
            if damage == 'missing':
                (sdk / 'bin/cmake').unlink()
            if damage == 'empty':
                (sdk / 'python/bin/python3').write_bytes(b'')
            if damage == 'linker':
                (sdk / 'bin/ld.lld').chmod(0o644)
            if damage == 'metadata':
                (sdk / 'retcomm-toolchain.json').unlink()
            if damage == 'sysroot':
                (sdk / resources[-1]).write_bytes(b'')
            if damage == 'reuse':
                # A healthy SDK remains usable without a second copy.
                (launcher.parent.parent / 'toolchain/bin/clang').unlink()
            result = subprocess.check_output(['sh', self.root / 'AppRun'], env=env, text=True)
            self.assertEqual(result.splitlines(), [str(self.profile), str(sdk)])
            if damage == 'fresh':
                overlay.write_text('user cache')
            self.assertEqual(overlay.read_text(), 'user cache')
            self.assertTrue(all((sdk / n).read_text() == 'cached from package' for n in files + resources))
            self.assertTrue(all(os.access(sdk / n, os.X_OK) for n in files))
            self.assertFalse(list(sdk.parent.glob('.toolchain.*')))

    def test_focused_inputs_reach_the_writable_setup_project(self):
        from setup_release import MISSION_INPUTS
        from precompile_cache import combat_keys
        self.assertEqual(set(MISSION_INPUTS),{
            "scripts/ac1_overlay_plan.json","scripts/precompile_cache.py","scripts/ac1_combat.txt",
            "scripts/pp_compiler.py","scripts/pp_overlay_plan.json",
            "scripts/moa_compiler.py","scripts/moa_overlay_plan.json"})
        index={name:adapter.digest(ROOT/name) for name in MISSION_INPUTS}
        with patch.object(adapter,"INSTALL",ROOT):
            adapter.stage(self.data,index)
            focus=self.data/"scripts/ac1_combat.txt"
            self.assertEqual(combat_keys(focus),combat_keys())
            focus.write_bytes(b"obsolete")
            adapter.stage(self.data,index)
            self.assertEqual(combat_keys(focus),combat_keys())
            self.assertEqual({name:adapter.digest(self.data/name) for name in MISSION_INPUTS},index)

    def test_pack(self):
        self.assertEqual(PROFILE['repo'], 'NeonLightning/AC1Recomp')
        self.assertNotIn('retroachievements', PROFILE)
        self.assertEqual(PROFILE['saves'], ['{data}/saves'])
        self.assertEqual(PROFILE['prepare']['done'], ['{data}/runtime/games/prepared.json'])
        self.assertTrue(PROFILE['prepare']['keeps_copy'])
        for operation in ('start', 'prepare'):
            programs = PROFILE[operation]['program']
            self.assertIn('AC1Recomp-x86_64.AppImage', programs)
            self.assertNotIn('AppRun', programs)
            self.assertLess(programs.index('AC1Recomp-x86_64.AppImage'),
                            programs.index('ArmoredCoreLauncher'))
        inputs = {row['id']: row for row in PROFILE['inputs']}
        self.assertEqual(len(inputs), 4)
        ready = {}
        for game in PROFILE['games']:
            title = game['args'][0].split('=')[1]
            base, keys = adapter.TITLES[title]
            self.assertEqual(list(keys), game['inputs'])
            cfg = Path('games', title, 'game.toml')
            content = (ROOT / cfg).read_bytes()
            meta = tomllib.loads(content.decode())
            discs = meta['game'].get('discs') or [meta['game']['disc']]
            self.assertEqual(len(discs), len(keys))
            dest = self.data / cfg
            dest.parent.mkdir(parents=True)
            dest.write_bytes(content)
            dest.with_name('prepared.json').write_text(self.version)
            (self.data / (base + adapter.EXT)).touch()
            ready[title] = self.version
            (self.data / 'games/prepared.json').write_text(json.dumps(ready))
            for slot, (key, disc) in enumerate(zip(keys, discs), 1):
                row = inputs[key]
                self.assertIn('--' + key + '={input:' + key + '}', PROFILE['prepare']['args'])
                prep = meta['prepare_disc']
                if key == 'ac1':
                    self.assertEqual(row['check']['iso9660'], 'SYSTEM.CNF')
                    self.assertEqual({s.replace('-', '') for s in row['check']['ids']},
                                     {s.replace('_', '').replace('.', '') for s in prep['known_boot_exes']})
                else:
                    self.assertEqual(row['check']['ids'][0].replace('-', ''),
                                     row['check']['iso9660'].replace('_', '').replace('.', ''))
                self.assertIn('iso', row['formats'][0]['extensions'])
                self.assertEqual(len(row['dumps']), 3 if key == 'ac1' else 2)
                hashes = adapter.disc_hashes(prep, slot)
                self.assertEqual(len(hashes), len(row['dumps']))
                for sha, dump in zip(hashes, row['dumps']):
                    idx = prep['known_sha1'].index(sha)
                    self.assertEqual(dump['crc32'], prep['known_crc32'][idx])
                    self.assertEqual(dump['size'], prep['known_sizes'][idx])
                    if len(keys) == 2:
                        self.assertNotIn(sha, adapter.disc_hashes(prep, 3 - slot))
                path = self.data / disc
                path.parent.mkdir(exist_ok=True)
                path.touch()
                path.with_suffix('.bin').touch()
                result, call = self.play(*game['args'], '--disc=' + str(slot))
                self.assertEqual(result, 0)
                self.assertIn(path, call.args[0])
                self.assertIn(self.profile / 'saves', call.args[0])
                self.assertEqual(call.kwargs['cwd'], self.data)
                self.assertIn('--no-launcher', call.args[0])
                for choice, value in [('on','1'), ('off','0')]:
                    with patch.dict(os.environ, AC1_LOCK_30FPS='0' if value=='1' else '1'):
                        status, launch = self.play(*game['args'], '--lock-30fps='+choice)
                        self.assertEqual(status, 0)
                        self.assertIn('--no-launcher', launch.args[0])
                        self.assertEqual(os.environ['AC1_LOCK_30FPS'], value)
        self.assertEqual(set(ready), set(adapter.TITLES))

    @unittest.skipUnless(sys.platform.startswith('linux'), 'Uses executable Python stubs')
    def test_managed_title_process_receives_disc_settings_and_session_switches(self):
        # Exercise the real adapter through to a disposable process instead of
        # relying on mocked subprocess calls to preserve argument boundaries.
        install = self.root / 'kit with spaces' / 'runtime'
        profile = self.root / 'outside profile Ω'
        runtime = profile / 'runtime'
        tool = install / 'scripts/recomplauncher.py'
        tool.parent.mkdir(parents=True)
        tool.write_bytes((ROOT / 'scripts/recomplauncher.py').read_bytes())
        (install / 'setup-files.json').write_text('{}')
        (runtime / 'games').mkdir(parents=True)
        (runtime / 'games/prepared.json').write_text(
            json.dumps(dict.fromkeys(adapter.TITLES, self.version)))
        settings = runtime / 'settings.toml'
        settings.write_text('[video]\nrenderer = "opengl"\n[disc]\nselected = 2\n')
        (runtime / 'launcher.ini').write_text('lock_30fps=1\n')
        (profile / 'saves').mkdir()
        (profile / 'saves/keep.mcd').write_bytes(b'synthetic card')
        env = dict(PATH=os.defpath, HOME=str(self.root), LANG='C.UTF-8',
                   RECOMPLAUNCHER_DATA=str(profile), RECOMPLAUNCHER='1',
                   AC1_LOCK_30FPS='1', AC1_RL_RESOLUTION='12x')
        stub = """#!/usr/bin/env python3
import json, os, sys
from pathlib import Path
print(json.dumps([sys.argv, os.getcwd(), os.getenv('RECOMPLAUNCHER_DATA'),
                  os.getenv('AC1_LOCK_30FPS'), os.getenv('AC1_RL_RESOLUTION'),
                  Path('settings.toml').read_text()]))
sys.exit(37)
"""
        for game in PROFILE['games']:
            title = game['args'][0].split('=', 1)[1]
            exe = runtime / adapter.TITLES[title][0]
            exe.write_text(stub)
            exe.chmod(0o700)
            config = runtime / 'games' / title / 'game.toml'
            config.parent.mkdir()
            config.write_bytes((ROOT / 'games' / title / 'game.toml').read_bytes())
            config.with_name('prepared.json').write_text(self.version)
            meta = tomllib.loads(config.read_text())['game']
            roster = meta.get('discs') or [meta['disc']]
            for entry in roster:
                cue = runtime / entry
                cue.parent.mkdir(exist_ok=True)
                cue.touch()
                cue.with_suffix('.bin').touch()
            # A single-disc game must ignore a shared Disc 2 preference.
            # Arena uses it unless overridden just for this launch.
            for slot, extra in [(len(roster), []), (1, ['--disc=1'])]:
                with self.subTest(title=title, slot=slot, override=bool(extra)):
                    protected = [config, settings, runtime / 'launcher.ini', profile / 'saves/keep.mcd']
                    before = {p: p.read_bytes() for p in protected}
                    proc = subprocess.run(
                        [sys.executable, '-IB', tool, *game['args'], *extra,
                         '--lock-30fps=off', '--mod-resolution=4x'],
                        env=env, cwd=self.root, text=True, capture_output=True, timeout=15)
                    self.assertEqual(proc.returncode, 37, proc.stderr)
                    argv, cwd, data, cap, scale, video = json.loads(proc.stdout)
                    self.assertEqual(argv, [str(exe), '--no-launcher', '--game', str(config),
                                            '--disc', str(runtime / roster[slot - 1]),
                                            '--memcard-dir', str(profile / 'saves')])
                    self.assertEqual((cwd, data, cap, scale), (str(runtime), str(profile), '0', '4x'))
                    self.assertEqual(video, before[settings].decode())
                    self.assertEqual({p: p.read_bytes() for p in protected}, before)

    def test_local_mods_and_feature_groups(self):
        settings = {s['id']:s for s in PROFILE['settings']}
        mods = PROFILE['mods']
        self.assertEqual(mods['loader'], 'folder')
        self.assertEqual(mods['starts_with'], ['manifest.toml'])
        stores = mods.get('stores', {})
        if 'gamebanana' in stores:
            self.assertIs(type(stores['gamebanana']), int)
            self.assertGreater(stores['gamebanana'], 0)
        self.assertEqual([s['id'] for s in PROFILE['settings'] if s['group'] == 'Mods'], ['local_mod_menu'])
        self.assertEqual(PROFILE['folders']['mods'][0]['path'], '{data}/mods/installed')
        self.assertEqual(PROFILE['folders']['replacements'][0]['path'], '{data}/replacements')
        self.assertEqual(PROFILE['config'][0]['file'][0]['path'], '{data}/runtime/settings.toml')
        self.assertTrue(all(g['opens']=='game' and g['console']=='ps1' for g in PROFILE['games']))
        self.assertEqual(settings['local_mod_menu']['choices'][0]['args'], [])
        self.assertEqual(settings['local_mod_menu']['choices'][1]['args'], ['--mods-menu'])
        for group, names in {
                'Video': ('mod_resolution','mod_filter','mod_pgxp','mod_post','mod_crt','mod_bezel'),
                'System': ('undub','mod_ram','mod_cdspeed','mod_rewind','mod_loading'),
                'Audio': ('mod_audio','music'), 'Controls': ('target_assist',),
                'Cheats': ('cheat_ap','cheat_time','cheat_parts')}.items():
            for name in names:
                self.assertEqual(settings[name]['group'], group)
        self.assertIn('disables RetroAchievements',settings['target_assist']['help'])
        self.assertEqual(settings['target_assist']['defaults'],{'controller.hard_lock':'false'})
        self.assertEqual(self.play('--title=armored-core','--mods-menu'), (20, None))
        self.assertEqual({f.name for f in self.profile.iterdir()}, {'saves','mods','runtime','replacements'})
        self.assertEqual({f.name for f in (self.profile/'mods').iterdir()}, {'installed'})
        for pack in adapter.MEDIA:
            for kind in ('dump/textures','dump/fmv','music'):
                self.assertTrue((self.profile/'replacements'/pack/kind).is_dir())

    def test_editor_is_optional_and_cancel_does_not_play(self):
        title = 'armored-core'
        config = self.data / 'games' / title / 'game.toml'
        config.parent.mkdir(parents=True)
        config.write_bytes((ROOT/'games'/title/'game.toml').read_bytes())
        meta = tomllib.loads(config.read_text())
        cue = self.data / meta['game']['disc']
        cue.parent.mkdir()
        cue.touch()
        cue.with_suffix('.bin').touch()
        (self.data / ('AC1'+adapter.EXT)).touch()
        config.with_name('prepared.json').write_text(self.version)
        (self.data/'games/prepared.json').write_text(json.dumps({title:self.version}))
        argv = ['adapter', '--title='+title, '--mods-menu']
        with patch.object(sys, 'argv', argv), patch.object(adapter.subprocess, 'call', return_value=2) as child:
            self.assertEqual(adapter.main(), 0)
            child.assert_called_once_with([self.root.parent/('ArmoredCoreLauncher'+adapter.EXT),
                                           '--edit-local-mods',title],cwd=self.data)
        for revision, sha in enumerate(meta['prepare_disc']['known_sha1']):
            cue.with_suffix('.disc-receipt.json').write_text(json.dumps({'source_data_track':{'sha1':sha}}))
            extra = ['--music=on','--movies=on','--undub=on','--mod-pgxp=on','--mod-ram=on',
                     '--mod-resolution=12x','--cheat=ap','--cheat=time','--cheat=ap']
            with patch.object(sys, 'argv', argv + extra), patch.object(
                    adapter.subprocess, 'call', side_effect=[0,0]) as child:
                self.assertEqual(adapter.main(),0)
                self.assertEqual(child.call_count,2)
                self.assertIn('--no-launcher',child.call_args.args[0])
                pack = self.profile/'replacements'/('armored-core-1.1' if revision else 'armored-core-1.0')
                self.assertEqual(os.environ['AC1_RL_MOVIES'],'on')
                self.assertFalse((pack/'fmv').exists())
                self.assertFalse((pack/'textures').exists())
                self.assertEqual(os.environ['AC1_MUSIC_DIR'],str(pack/'music'))
                self.assertEqual(os.environ['AC1_UNDUB'],str(self.data/'undub'))
                self.assertEqual(os.environ['AC1_RL_RESOLUTION'],'12x')
                self.assertEqual(os.environ['AC1_RL_PGXP'],'on')
                self.assertEqual(os.environ['AC1_CHEATS'],'SCUS-94182:66')
            with patch.object(sys, 'argv', argv[:-1]), patch.object(
                    adapter.subprocess, 'call', return_value=0) as child:
                self.assertEqual(adapter.main(), 0)
                child.assert_called_once()
                for key in ('RESOLUTION', 'PGXP', 'RAM', 'MUSIC'):
                    self.assertNotIn('AC1_RL_' + key, os.environ)

    def test_display_cap(self):
        [cap] = [row for row in PROFILE['settings'] if row['id'] == 'lock_30fps']
        self.assertEqual((cap['group'],cap['in']), ('Video','args'))
        self.assertEqual([c['args'] for c in cap['choices']],
                         [['--lock-30fps=on'], ['--lock-30fps=off']])

    def test_dynamic_frame_skip(self):
        key = 'video.dynamic_frame_skip'
        [switch] = [row for row in PROFILE['settings'] if row['id'] == 'dynamic_frame_skip']
        self.assertEqual(switch['group'], 'Video')
        self.assertEqual(switch['defaults'], {key: 'false'})
        self.assertEqual([c['set'] for c in switch['choices']], [{key: 'false'}, {key: 'true'}])

    def test_settings(self):
        # A managed choice must parse as a TOML literal or be accepted by
        # the adapter without a disc. Exit 20 means setup is still needed.
        with patch('sys.stderr'):
            for setting in PROFILE['settings']:
                for choice in setting.get('choices', []):
                    if 'args' in choice:
                        result, call = self.play('--title=armored-core', *choice['args'])
                        self.assertEqual(result, 20)
                        self.assertIsNone(call)
                    else:
                        for key, value in choice['set'].items():
                            tomllib.loads(f'{key} = {value}')

    @unittest.skipUnless(sys.platform.startswith('linux'), 'Linux SDK')
    def test_change_cache_mode_without_regenerating_game(self):
        helper = self.data / 'scripts/precompile_cache.py'
        helper.parent.mkdir(parents=True)
        helper.touch()
        with patch.dict(os.environ, AC1_PRECACHE='1', PSX_OVERLAY_BACKEND='auto'), \
                patch.object(adapter, 'run') as run:
            adapter.refresh_mission_mode(self.data, 'armored-core', {}, None)
            adapter.refresh_mission_mode(self.data, 'unmapped', {}, 'load')
            run.assert_not_called()
            for mode in ('combat', 'load', 'full', 'quick'):
                for title in ('armored-core','project-phantasma','master-of-arena'):
                    adapter.refresh_mission_mode(self.data, title, {}, mode)
                    run.assert_called_once_with(helper, '--project-root', self.data, '--runtime-dir',
                                                self.data, '--game', title, '--scope', 'mapped', '--mode', mode)
                    run.reset_mock()

    def test_compiled_cache_identity_matches_each_game_manifest(self):
        # Disc executables have a dot in their filename. Cache directories use
        # the manifest's game ID, shared by both Master of Arena discs.
        launcher = (ROOT / 'launcher/main.cpp').read_text(encoding='utf-8')
        table = launcher.split('static const GameDef kGames[] = {', 1)[1].split('};', 1)[0]
        rows = re.findall(r'\{\s*"([^"]+)"(?:,\s*"[^"]*"){3},\s*"([^"]+)"\s*\}', table)
        self.assertEqual(len(rows), len(adapter.TITLES))
        self.assertEqual(set(dict(rows)), set(adapter.TITLES))
        for title, overlay_id in rows:
            with self.subTest(title=title):
                folder = ROOT / 'games' / title
                serial = tomllib.loads((folder / 'game.toml').read_text(encoding='utf-8'))['game']['id']
                self.assertEqual(overlay_id, serial)
                setup = (folder / 'codegen_setup.c').read_text(encoding='utf-8')
                self.assertEqual(re.findall(r'^\s*\.game_id\s*=\s*"([^"]+)"', setup, re.M), [serial])

    def test_wrong_input(self):
        for row in PROFILE['inputs']:
            key = row['id']
            self.assertTrue(str(adapter.WrongDisc(key)).startswith(f'wrong-input {key} '))


if __name__ == '__main__':
    unittest.main()
