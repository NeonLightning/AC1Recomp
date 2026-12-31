"""psxrecomp_cli.py rebuild: host portability and configure-flag precedence.

No cmake, compiler or game runs: configure/build are replaced by recorders, so
these cases pin what the CLI asks CMake for, and that the pre-build mtime clamp
works on hosts without lutimes (Windows CPython).
"""
import hashlib
import json
import os
from pathlib import Path
import sys
import tempfile
import time
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools')]
import psxrecomp_cli as cli  # noqa: E402


class OverlayCompilerTest(unittest.TestCase):
    def test_bundled_clang_beats_host_gcc(self):
        with tempfile.TemporaryDirectory() as tmp:
            clang = Path(tmp) / 'bin' / 'clang'
            clang.parent.mkdir()
            clang.touch()
            with mock.patch.object(cli.sys, 'platform', 'linux'), \
                 mock.patch.dict(os.environ, {'RETCOMM_TOOLCHAIN_DIR': tmp}), \
                 mock.patch.object(cli.shutil, 'which') as host_which:
                self.assertEqual(cli.overlay_compiler(Path('/unused')), clang)
                host_which.assert_not_called()

    def test_local_clang_sdk_beats_host_gcc(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            clang = root / 'overlay_toolchain/clang-sdk/bin/clang'
            clang.parent.mkdir(parents=True)
            clang.touch()
            with mock.patch.object(cli.sys, 'platform', 'linux'), \
                 mock.patch.dict(os.environ, {}, clear=True), \
                 mock.patch.object(cli.shutil, 'which') as host_which:
                self.assertEqual(cli.overlay_compiler(root, root), clang)
                host_which.assert_not_called()

    def test_host_compiler_remains_the_fallback(self):
        with mock.patch.object(cli.sys, 'platform', 'linux'), \
             mock.patch.dict(os.environ, {}, clear=True), \
             mock.patch.object(cli.shutil, 'which',
                               side_effect=lambda name: '/usr/bin/gcc' if name == 'gcc' else None):
            self.assertEqual(cli.overlay_compiler(Path('/unused')), Path('/usr/bin/gcc'))


class OverlayPrewarmTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.exe_dir = self.root / 'build-release'
        self.toolkit = self.exe_dir / 'overlay_toolchain'
        self.config = self.root / 'game.toml'
        self.config.write_text(
            '[game]\nid = "SCUS-94182"\n'
            '[prepare_disc]\nboot_exe = "SCUS_941.82"\n'
            '[recompiler]\nout_dir = "generated"\n')
        marker = self.root / 'generated/SCUS_941.82_dispatch.c'
        marker.parent.mkdir()
        marker.write_text('void psx_cps_mark_game(void) {}\n')
        for rel in ('python/bin/python3', 'compile_overlays.py', 'psxrecomp-game',
                    'tcc/tcc', 'include/overlay_api.h', 'clang-sdk/bin/clang'):
            path = self.toolkit / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        (self.toolkit / 'compiler.txt').write_text('clang-sdk/bin/clang\n')

    def tearDown(self):
        self.tmp.cleanup()

    def test_prewarm_uses_stable_paths_flavor_cps_and_two_jobs(self):
        stable = self.root / 'xdg'
        captures = stable / 'captures/SCUS-94182/overlay_captures.json'
        captures.parent.mkdir(parents=True)
        captures.write_text('[{"load_addr":"0x80100000"}]')
        proc = mock.Mock()
        proc.stdout = ['compiled\n']
        proc.wait.return_value = 0
        with mock.patch.dict(os.environ, {
                'PSX_OVERLAY_CACHE_DIR': str(stable / 'cache'),
                'PSX_OVERLAY_CAPTURE_ROOT': str(stable / 'captures')}, clear=True), \
             mock.patch.object(cli.subprocess, 'Popen', return_value=proc) as popen:
            self.assertTrue(cli.prewarm_overlay_cache(
                self.root, self.exe_dir, self.config, cli.load_sections(self.config),
                self.toolkit, 2, mock.Mock()))
        cmd = popen.call_args.args[0]
        self.assertEqual(cmd[cmd.index('--jobs') + 1], '2')
        self.assertEqual(cmd[cmd.index('--flavor') + 1], '2')
        self.assertEqual(cmd[cmd.index('--compiler') + 1], 'gcc')
        self.assertEqual(cmd[cmd.index('--captures') + 1], str(captures))
        self.assertEqual(cmd[cmd.index('--out-dir') + 1], str(stable / 'cache'))
        self.assertEqual(cmd[cmd.index('--gcc') + 1],
                         str(self.toolkit / 'clang-sdk/bin/clang'))
        self.assertIn('--cps', cmd)
        self.assertEqual(popen.call_args.kwargs['env']['PSX_OVERLAY_CAPTURES'],
                         str(captures))

    def test_empty_capture_store_skips_compiler(self):
        with mock.patch.dict(os.environ, {}, clear=True), \
             mock.patch.object(cli.subprocess, 'Popen') as popen:
            self.assertTrue(cli.prewarm_overlay_cache(
                self.root, self.exe_dir, self.config, cli.load_sections(self.config),
                self.toolkit, 0, mock.Mock()))
        popen.assert_not_called()


class ClampFutureMtimesTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.future = time.time() + 3600

    def tearDown(self):
        self.tmp.cleanup()

    def touch_future(self, rel):
        path = self.root / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text('x')
        os.utime(path, (self.future, self.future))
        return path

    def test_clamps_without_lutimes(self):
        # Windows CPython: os.utime is absent from supports_follow_symlinks and
        # follow_symlinks=False raises NotImplementedError, not OSError.
        log = self.touch_future('build-release.log')
        with mock.patch.object(cli, '_UTIME_NOFOLLOW', False):
            self.assertEqual(cli.clamp_future_mtimes(self.root), 1)
        self.assertLessEqual(log.stat().st_mtime, time.time())

    def test_skips_build_dir(self):
        self.touch_future('build-release/out.o')
        src = self.touch_future('src/a.c')
        self.assertEqual(
            cli.clamp_future_mtimes(self.root, skip=self.root / 'build-release'), 1)
        self.assertLessEqual(src.stat().st_mtime, time.time())

    def test_never_retimes_symlink_target_without_lutimes(self):
        outside = tempfile.TemporaryDirectory()
        self.addCleanup(outside.cleanup)
        target = Path(outside.name) / 'target.txt'
        target.write_text('x')
        os.utime(target, (self.future, self.future))
        try:
            os.symlink(target, self.root / 'link.txt')
        except (OSError, NotImplementedError):
            self.skipTest('symlinks unavailable on this host')
        with mock.patch.object(cli, '_UTIME_NOFOLLOW', False):
            self.assertEqual(cli.clamp_future_mtimes(self.root), 0)
        self.assertGreater(target.stat().st_mtime, time.time())


class RebuildConfigureFlagsTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        (self.root / 'game.toml').write_text('[game]\nid = "TEST-00001"\n')
        self.configures = []

    def tearDown(self):
        self.tmp.cleanup()

    def rebuild(self, extra, pgo=False):
        args = cli.build_parser().parse_args(
            ['rebuild', '--config', str(self.root / 'game.toml'),
             '--project-root', str(self.root), '--build-dir', 'build-x',
             *(['--force-pgo', '--disc', str(self.root / 'game.toml')] if pgo
               else ['--no-pgo']),
             *[f'--cmake-extra={e}' for e in extra]])
        exe = self.root / 'build-x' / 'psx-runtime.exe'

        def configure(root, build_dir, pgo, extra, progress):
            self.configures.append((pgo, list(extra)))

        with mock.patch.object(cli, 'activate_embedded_toolchain', return_value=True), \
             mock.patch.object(cli, '_cmake_configure', side_effect=configure), \
             mock.patch.object(cli, '_cmake_build'), \
             mock.patch.object(cli, 'run_pgo_train'), \
             mock.patch.object(cli, '_resolve_runtime_exe', return_value=(exe, '')), \
             mock.patch.object(cli, 'stage_overlay_toolchain_for_product'), \
             mock.patch.object(cli, 'prewarm_overlay_cache'):
            self.assertEqual(cli.cmd_rebuild(args, mock.Mock()), cli.EXIT_OK)

    @staticmethod
    def debug_tools(extra):
        values = [e.split('=', 1)[1] for e in extra if e.startswith('-DPSX_DEBUG_TOOLS=')]
        return values[-1]  # CMake applies the last -D for a name

    def test_shipping_build_defaults_debug_tools_off(self):
        self.rebuild([])
        self.assertEqual([self.debug_tools(e) for _, e in self.configures], ['OFF'])

    def test_cmake_extra_overrides_debug_tools(self):
        self.rebuild(['-DPSX_DEBUG_TOOLS=ON'])
        self.assertEqual([self.debug_tools(e) for _, e in self.configures], ['ON'])

    def test_pgo_instrument_stage_keeps_debug_tools_on(self):
        # PGO training drives the debug server; a user OFF must not break it,
        # while the optimized stage still honours the user's choice.
        self.rebuild(['-DPSX_DEBUG_TOOLS=OFF'], pgo=True)
        self.assertEqual([(p, self.debug_tools(e)) for p, e in self.configures],
                         [('generate', 'ON'), ('use', 'OFF')])


class StandaloneEmittersTest(unittest.TestCase):
    def test_only_reuse_verified_pair(self):
        with tempfile.TemporaryDirectory() as temp, mock.patch.dict(os.environ, {
            "RECOMPLAUNCHER_DATA": "", "PSXRECOMP_GAME": "", "PSXRECOMP_BIOS": ""
        }), mock.patch.object(cli, "_build_recompiler_targets",
                              side_effect=RuntimeError("configure")) as build:
            root = Path(temp).resolve()
            folder = root / "psxrecomp/recompiler/build"
            folder.mkdir(parents=True)
            (root / "psxrecomp/bios").mkdir()
            (folder.parent / "CMakeLists.txt").touch()
            ext = ".exe" if sys.platform == "win32" else ""
            pair = tuple(folder / (name + ext) for name in ("psxrecomp-game", "psxrecomp-bios"))
            for tool in pair:
                tool.write_bytes(tool.name.encode())
            manifest = root / "setup-files.json"
            index = {t.relative_to(root).as_posix(): hashlib.sha256(t.read_bytes()).hexdigest()
                     for t in pair}
            manifest.write_text(json.dumps(index))
            self.assertEqual(cli.ensure_emitters(root, mock.Mock()), pair)
            build.assert_not_called()
            with self.assertRaisesRegex(RuntimeError, "configure"):
                cli.ensure_emitters(root, mock.Mock(), force=True)
            pair[1].write_bytes(b"modified")
            with self.assertRaisesRegex(RuntimeError, "configure"):
                cli.ensure_emitters(root, mock.Mock())
            manifest.write_text("{")
            self.assertIsNone(cli._packaged_emitters(root))
            manifest.unlink()
            self.assertIsNone(cli._packaged_emitters(root))


class EmitterHostToolsTest(unittest.TestCase):
    """A successful native-tools check must reach the emitter build on POSIX."""

    def build(self, platform, *, download=True, ensured=True):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            cmake = root / 'cmake'
            ninja = root / 'ninja'
            cmake.touch()
            ninja.touch()
            tools = {'cmake': cmake, 'ninja': ninja}
            with mock.patch.object(cli.sys, 'platform', platform), \
                 mock.patch.object(cli, 'activate_embedded_toolchain', return_value=False) as activate, \
                 mock.patch.object(cli, 'ensure_toolchain_for_rebuild', return_value=ensured) as ensure, \
                 mock.patch.object(cli, 'resolve_embedded_toolchain_bin', return_value=None), \
                 mock.patch.object(cli, 'recompiler_source_dir', return_value=ROOT / 'recompiler'), \
                 mock.patch.object(cli, 'find_psxrecomp_game', side_effect=FileNotFoundError), \
                 mock.patch.object(cli, '_which_tool', side_effect=tools.get), \
                 mock.patch.object(cli.subprocess, 'run', return_value=mock.Mock(
                     returncode=0, stdout='', stderr='')) as run:
                built = cli._build_recompiler_targets(
                    root, mock.Mock(), ('psxrecomp-game', 'psxrecomp-bios'),
                    download_toolchain=download, build_dir_override=root / 'build')
                self.assertEqual(built, root / 'build')
                self.assertEqual(run.call_count, 2)
                configure, compile = [call.args[0] for call in run.call_args_list]
                self.assertEqual(configure[0], str(cmake))
                self.assertIn(str(ROOT / 'recompiler'), configure)
                self.assertEqual(compile[0], str(cmake))
                for target in ('psxrecomp-game', 'psxrecomp-bios'):
                    self.assertIn(target, compile)
                if download:
                    ensure.assert_called_once_with(root, mock.ANY, download=True)
                else:
                    ensure.assert_not_called()
                return activate.call_count

    def test_successful_native_ensure_builds_emitters(self):
        for platform in ('linux', 'darwin'):
            with self.subTest(platform=platform):
                self.assertEqual(self.build(platform), 1)

    def test_explicit_no_download_keeps_system_tool_fallback(self):
        for platform in ('linux', 'darwin', 'win32'):
            with self.subTest(platform=platform):
                self.build(platform, download=False)

    def test_windows_successful_ensure_still_requires_usable_pack(self):
        with self.assertRaisesRegex(RuntimeError, 'bin/ is not usable'):
            self.build('win32')


class CmakeBuildToolTest(unittest.TestCase):
    """Build must run the cmake that configured the tree, never a PATH cmake.

    On Windows a PATH ``cmake`` is often MSYS2's, which rewrites the Windows
    build directory as ``/f/.../F:/...`` and fails.
    """

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.build = Path(self.tmp.name) / 'build-release'
        self.build.mkdir()
        self.configured = Path(self.tmp.name) / 'toolchain' / 'bin' / 'cmake.exe'
        self.configured.parent.mkdir(parents=True)
        self.configured.write_text('')

    def tearDown(self):
        self.tmp.cleanup()

    def build_cmd(self):
        calls = []

        def run(cmd, **_):
            calls.append(cmd)
            return mock.Mock(returncode=0, stdout='', stderr='')

        with mock.patch.object(cli.subprocess, 'run', side_effect=run):
            cli._cmake_build(self.build, 'psx-runtime', mock.Mock())
        return calls[0]

    def test_uses_cmake_command_from_cache(self):
        (self.build / 'CMakeCache.txt').write_text(
            'CMAKE_GENERATOR:INTERNAL=Ninja\n'
            f'CMAKE_COMMAND:INTERNAL={self.configured}\n')
        with mock.patch.object(cli, '_which_tool', return_value=Path('/msys/usr/bin/cmake')):
            self.assertEqual(self.build_cmd()[0], str(self.configured))

    def test_falls_back_to_path_without_cache(self):
        with mock.patch.object(cli, '_which_tool', return_value=Path('/usr/bin/cmake')):
            self.assertEqual(self.build_cmd()[0], str(Path('/usr/bin/cmake')))

    def test_stale_cache_entry_falls_back_to_path(self):
        (self.build / 'CMakeCache.txt').write_text(
            f'CMAKE_COMMAND:INTERNAL={self.configured.parent / "gone.exe"}\n')
        with mock.patch.object(cli, '_which_tool', return_value=Path('/usr/bin/cmake')):
            self.assertEqual(self.build_cmd()[0], str(Path('/usr/bin/cmake')))

    def test_no_cmake_anywhere_is_an_error(self):
        with mock.patch.object(cli, '_which_tool', return_value=None):
            with self.assertRaises(RuntimeError):
                cli._cmake_build(self.build, 'psx-runtime', mock.Mock())


if __name__ == '__main__':
    unittest.main()
