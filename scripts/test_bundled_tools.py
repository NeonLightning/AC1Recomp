"""Exercise packaged setup with synthetic files and process-local fakes only."""

import builtins
from hashlib import sha256
from importlib.util import module_from_spec, spec_from_file_location
import json
import os
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch


ROOT = Path(__file__).resolve().parents[1]
RESOLVER = "psxrecomp/tools/toolchain_pack.py"
CLI = "psxrecomp/psxrecomp_cli.py"
WINDOWS_TOOLS = ("cmake", "ninja", "clang", "clang++", "llvm-ar", "llvm-ranlib", "ld.lld")


def load(path, **imports):
    """Load a fresh copy. Keep fake platform, environment and tools private."""
    spec = spec_from_file_location("_offline_" + path.stem, path)
    module = module_from_spec(spec)

    # A deferred import inside activate_embedded_toolchain must also see this
    # fixture's resolver. Never replace global sys.modules or os.environ.
    def local_import(name, *args, **kwargs):
        if name in imports:
            return imports[name]
        return builtins.__import__(name, *args, **kwargs)

    module.__builtins__ = dict(vars(builtins), __import__=local_import)
    with patch.object(sys, "dont_write_bytecode", True):
        spec.loader.exec_module(module)
    return module


def put(path, text="fixture"):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")
    return path


def windows_tools(root):
    put(root / "retcomm-toolchain.json", json.dumps({"version": "1.0.99"}))
    for name in WINDOWS_TOOLS:
        put(root / "bin" / (name + ".exe"))
    put(root / "python/python.exe")
    return root


class BundledWindows(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.tmp = Path(temp.name).resolve()
        self.project = self.tmp / "Local project"
        self.local = self.project / "toolchain"
        self.decoy = windows_tools(self.tmp / "shared")
        self.env = {"PATH": str(self.decoy / "bin"),
                    "RETCOMM_TOOLCHAIN_CACHE": str(self.decoy),
                    "PSXRECOMP_TOOLCHAIN_DIR": str(self.decoy)}
        system = SimpleNamespace(platform="win32", path=[], executable="python.exe")
        environment = SimpleNamespace(environ=self.env, getenv=self.env.get, name="nt",
                                      path=os.path, pathsep=os.pathsep, utime=os.utime,
                                      supports_follow_symlinks=os.supports_follow_symlinks)
        self.probe = Mock(return_value=SimpleNamespace(returncode=0, stderr="", stdout=""))
        # Only the resolver may probe CMake. A separate fake traps CLI commands.
        self.pack = load(ROOT / RESOLVER, sys=system, os=environment,
                         subprocess=SimpleNamespace(run=self.probe))
        self.assertTrue(self.pack.sys_platform_is_windows())
        self.assertFalse(self.pack.BUNDLED_TOOLCHAIN_ONLY)
        self.pack.BUNDLED_TOOLCHAIN_ONLY = True
        for name in ("migrate_legacy_psxrecomp_cache", "heal_broken_toolchain_pointers",
                     "prune_old_toolchain_tags", "clear_project_toolchain_stamp",
                     "write_toolchain_stamp", "download_url", "download_latest_pack",
                     "install_from_zip", "register_toolchain_user_env"):
            forbidden = Mock(name=name, side_effect=AssertionError(name))
            setattr(self.pack, name, forbidden)
            self.addCleanup(forbidden.assert_not_called)
        self.pack.find_cached_pack = Mock(return_value=self.decoy)
        self.addCleanup(self.pack.find_cached_pack.assert_not_called)
        self.cli = load(ROOT / CLI, sys=system, os=environment, toolchain_pack=self.pack,
                        sdk_progress=SimpleNamespace(ProgressReporter=Mock),
                        disc_companion=SimpleNamespace(CompanionError=ValueError,
                                                       inspect_companion=Mock()),
                        psx_chd=Mock(), subprocess=Mock())
        self.assertTrue(self.cli.BUNDLED_TOOLCHAIN_ONLY)
        self.cli.shutil = SimpleNamespace(which=Mock(return_value=str(self.decoy / "bin/cmake.exe")))
        self.cli.load_sections = Mock(return_value={})
        self.cli.clamp_future_mtimes = Mock(return_value=0)
        self.cli._cmake_configure = Mock(side_effect=RuntimeError("stop at configure"))
        self.cli._cmake_build = Mock()
        self.addCleanup(self.cli._cmake_build.assert_not_called)
        self.addCleanup(self.cli.subprocess.run.assert_not_called)
        self.progress = Mock()
        config = put(self.project / "game.toml", "")
        self.args = SimpleNamespace(project_root=str(self.project), config=str(config),
                                    build_dir="build", target=None, exe_basename=None,
                                    no_pgo=True, force_pgo=False, disc=None, cmake_extra=[])
        self.overlay = self.project / "overlay_toolchain"
        put(self.overlay / "compile_overlays.py")
        (self.overlay / "tcc").mkdir()

    def test_standalone_uses_only_project_tools(self):
        self.env["RETCOMM_TOOLCHAIN_DIR"] = str(self.decoy)
        expected = windows_tools(self.local) / "bin"
        self.assertEqual(self.pack.ensure_toolchain(self.project, download=True), expected)
        self.probe.assert_called_once()
        self.assertEqual(self.probe.call_args.args[0], [str(expected / "cmake.exe"), "--version"])
        self.assertEqual(self.env["RETCOMM_TOOLCHAIN_DIR"], str(self.local))
        self.assertFalse((self.local / self.pack.STAMP_NAME).exists())
        self.assertEqual(self.env["PSXRECOMP_TOOLCHAIN_DIR"], str(self.local))

    def test_managed_uses_install_tools(self):
        windows_tools(self.local)  # A stale writable copy must lose.
        install = windows_tools(self.tmp / "Read only install/toolchain")
        self.env.update(RECOMPLAUNCHER_DATA=str(self.tmp / "profile"),
                        RETCOMM_TOOLCHAIN_DIR=str(install))
        self.assertTrue(self.cli.activate_embedded_toolchain(self.project, self.progress))
        self.assertEqual(self.env["CC"], str(install / "bin/clang.exe"))
        self.assertEqual(self.probe.call_args.args[0][0], str(install / "bin/cmake.exe"))

    def test_missing_pack_cannot_install_or_borrow_one(self):
        for options in ({"download": True}, {"from_zip": self.tmp / "external.zip"}):
            with self.subTest(options=options), self.assertRaisesRegex(RuntimeError, "Bundled"):
                self.pack.ensure_toolchain(self.project, **options)
        self.probe.assert_not_called()

    def test_managed_requires_explicit_intact_install(self):
        windows_tools(self.local)
        self.env["RECOMPLAUNCHER_DATA"] = str(self.tmp / "profile")
        self.assertIsNone(self.pack.resolve_toolchain_bin(self.project))
        self.env["RETCOMM_TOOLCHAIN_DIR"] = str(self.tmp / "missing")
        self.assertFalse(self.cli.activate_embedded_toolchain(self.project, self.progress))
        self.probe.assert_not_called()

    def test_missing_or_empty_individual_tools_fail_closed(self):
        windows_tools(self.local)
        required = [self.local / "bin" / (name + ".exe") for name in WINDOWS_TOOLS]
        required.extend((self.local / "python/python.exe", self.local / "retcomm-toolchain.json"))
        for item in required:
            with self.subTest(file=item.name):
                original = item.read_bytes()
                item.unlink()
                for damage in ("missing", "empty"):
                    with self.subTest(damage=damage):
                        if damage == "empty":
                            item.touch()
                        self.assertIsNone(self.pack.resolve_toolchain_bin(self.project))
                        self.assertEqual(self.cli.cmd_rebuild(self.args, self.progress),
                                         self.cli.EXIT_ERROR)
                        self.cli._cmake_configure.assert_not_called()
                item.write_bytes(original)
        self.probe.assert_not_called()
        self.cli.shutil.which.assert_not_called()

    def test_bad_cmake_cannot_fall_back_to_path(self):
        windows_tools(self.local)
        self.probe.return_value.returncode = 1
        with self.assertRaisesRegex(RuntimeError, "Bundled"):
            self.pack.ensure_toolchain(self.project, download=True)
        self.assertEqual(self.cli.cmd_rebuild(self.args, self.progress), self.cli.EXIT_ERROR)
        self.cli._cmake_configure.assert_not_called()
        self.cli.shutil.which.assert_not_called()
        with self.assertRaisesRegex(RuntimeError, "Bundled"):
            self.cli._build_recompiler_targets(self.project, self.progress, ("psxrecomp-game",))
        self.assertTrue(all(c.args[0] == [str(self.local / "bin/cmake.exe"), "--version"]
                            for c in self.probe.call_args_list))

    def test_rebuild_stops_before_using_damaged_overlays(self):
        windows_tools(self.local)
        for name in ("compile_overlays.py", "tcc"):
            item = self.overlay / name
            with self.subTest(name=name):
                backup = item.rename(item.with_suffix(".held"))
                try:
                    self.progress.reset_mock()
                    self.assertEqual(self.cli.cmd_rebuild(self.args, self.progress), self.cli.EXIT_ERROR)
                    self.progress.error.assert_called_once()
                    self.assertIn("overlay", self.progress.error.call_args.args[0].lower())
                    self.cli._cmake_configure.assert_not_called()
                    self.probe.assert_not_called()
                finally:
                    backup.rename(item)
        # Positive control reaches exactly the stub, with no actual build.
        self.progress.reset_mock()
        self.assertEqual(self.cli.cmd_rebuild(self.args, self.progress), self.cli.EXIT_ERROR)
        self.cli._cmake_configure.assert_called_once()
        self.progress.error.assert_called_once_with("stop at configure", code=self.cli.EXIT_ERROR)


class StagePolicy(unittest.TestCase):
    def test_real_stager_indexes_offline_policy(self):
        # Run only the Python indexing logic. Package preparation, dependency
        # downloads and all external commands are replaced with local stubs.
        with TemporaryDirectory() as folder:
            base = Path(folder)
            script = put(base / "scripts/stage_recomplauncher.py",
                         (ROOT / "scripts/stage_recomplauncher.py").read_text(encoding="utf-8"))
            dest = base / "package"
            emit = base / "emit"
            put(emit / "libchdr.dll")
            put(dest / "ArmoredCoreLauncher.exe")
            windows_tools(dest / "toolchain")
            put(base / "recomplauncher.json", "{}")
            put(base / "psxrecomp/third_party/deps.manifest", "psx_libwebp fixture.tar hash local\n")
            (dest / "psxrecomp/recompiler/build").mkdir(parents=True)
            (dest / "psxrecomp/third_party").mkdir()
            kit = dest / "overlay_toolchain"
            put(kit / "python/python311._pth", "")
            put(kit / "compile_overlays.py")
            put(kit / "tcc/tcc.exe")
            put(dest / "CMakeLists.txt", "cmake_minimum_required(VERSION 3.20)\n")
            put(dest / CLI, (ROOT / CLI).read_text(encoding="utf-8"))
            resolver = put(dest / RESOLVER, (ROOT / RESOLVER).read_text(encoding="utf-8"))
            for path in ("src/gpu.c", "src/opening/gpu.c"):
                put(dest / "psxrecomp/runtime" / path, "ac_model_face(")
            stage = SimpleNamespace(stage_toolchain=Mock(return_value=kit),
                                    get_pinned_archive=lambda url, digest, path: put(Path(path)))
            system = SimpleNamespace(argv=[str(script), str(dest), str(emit)], path=[],
                                     executable="python.exe")

            def stage_fixture():
                load(script, sys=system, os=SimpleNamespace(environ={}), subprocess=Mock(),
                     compact_release=SimpleNamespace(compact_runtime=Mock()),
                     setup_release=SimpleNamespace(MISSION_INPUTS=(), MOD_INPUTS=()),
                     release_stage=stage)

            stage_fixture()
            self.assertTrue(load(resolver).BUNDLED_TOOLCHAIN_ONLY)
            cmake = (dest / "CMakeLists.txt").read_text()
            self.assertIn("set(AC1_OFFLINE_SDK ON)", cmake)
            self.assertIn("set(PSX_DEPS_OFFLINE ON CACHE BOOL", cmake)
            index = json.loads((dest / "setup-files.json").read_text())
            for path in ("CMakeLists.txt", RESOLVER, CLI, "overlay_toolchain/compile_overlays.py"):
                self.assertEqual(index[path], sha256((dest / path).read_bytes()).hexdigest())
            # A changed resolver must fail staging rather than publish an unguarded SDK.
            put(dest / "CMakeLists.txt", "cmake_minimum_required(VERSION 3.20)\n")
            put(resolver, "# missing policy marker\n")
            with self.assertRaisesRegex(ValueError, "toolchain policy"):
                stage_fixture()


if __name__ == "__main__":
    unittest.main()
