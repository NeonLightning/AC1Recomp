"""Run the title launcher routing contract with a C++17 compiler and no game files."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class TitleStart(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        directory = tempfile.TemporaryDirectory(prefix="title settings ")
        cls.addClassCleanup(directory.cleanup)
        cls.root = Path(directory.name).resolve()
        cls.binary = cls.root / ("probe.exe" if os.name == "nt" else "probe")
        compiler = shlex.split(os.environ.get("CXX", "c++"))
        subprocess.run([*compiler, "-std=c++17", "scripts/test_title_start.cpp", "-o", cls.binary],
                       check=True, cwd=ROOT)
        cls.config = cls.root / "game folder/game.toml"
        cls.disc = cls.root / "game folder/Disc 2.cue"
        cls.config.parent.mkdir()
        for path in [cls.config, cls.disc, cls.root / "custom.toml", cls.root / "bios image.bin"]:
            path.touch()
        (cls.root / "card folder").mkdir()

    def run_probe(self, *args, env=None):
        # Never use an external launcher session or card directory for a test.
        clean = {k: v for k, v in os.environ.items()
                 if k in ("PATH", "SystemRoot", "SYSTEMROOT", "LANG", "LC_ALL")}
        return subprocess.check_output([self.binary, *args], cwd=self.root,
                                       env={**clean, **(env or {})}, text=True, timeout=10).splitlines()

    def route(self, *args, skip=False, tools=False, env=None, disc=None):
        return self.run_probe(self.config, self.disc if disc is None else disc,
                              "skip" if skip else "default", "tools" if tools else "play",
                              "AC1", *args, env=env)

    def test_only_the_active_installed_player_uses_the_runtime_profile(self):
        runtime = self.root / "runtime"
        generated = runtime / "build-release"
        generated.mkdir(parents=True)

        def check(binary_dir, marker, expected):
            with self.subTest(binary_dir=binary_dir, marker=marker, expected=expected):
                env = {} if marker is None else {"AC1_ACTIVE_PROFILE": marker}
                self.assertEqual(self.run_probe("--profile", binary_dir, env=env), [str(expected)])

        check(generated, "1", generated)
        (runtime / "setup-files.json").write_text("{}")
        check(generated, "1", runtime)
        for marker in (None, "", "0", "yes", "10", str(self.root)):
            check(generated, marker, generated)
        check(runtime, "1", runtime)
        other_dir = runtime / "debug"
        other_dir.mkdir()
        check(other_dir, "1", other_dir)
        dev = self.root / "development"
        (dev / "build-release").mkdir(parents=True)
        (dev / "setup-files.json").write_text("{}")
        check(dev / "build-release", "1", dev / "build-release")

    def test_setup_names_match_builder_modes(self):
        for key, label in (("quick", "Quick setup"), ("load", "Build on load"),
                           ("full", "Full setup"), ("combat", "Combat focused")):
            with self.subTest(key=key):
                self.assertEqual(self.run_probe("--cache-mode", key), [key, label])
        self.assertEqual(self.run_probe("--cache-mode", "unknown"), ["quick", "Quick setup"])

    def test_setup_requires_the_explicit_disc_at_both_checks(self):
        other = self.root / "older.cue"
        other.touch()
        missing = self.root / "missing.cue"
        def check(requested, initial, selected, expected):
            self.assertEqual(self.run_probe("--check-setup", requested, initial, selected), [expected])
        check(self.disc, self.disc, self.disc, "start")
        check(self.disc, self.disc.relative_to(self.root), self.disc, "start")
        for value in (other, missing, ""):
            check(value, self.disc, self.disc, "manual")
            check(self.disc, value, self.disc, "manual")
            check(self.disc, self.disc, value, "manual")
        check(missing, other, other, "manual")

    def test_plain_launch_and_explicit_overrides(self):
        play = ["hub", "--no-launcher", "--game", str(self.config), "--disc", str(self.disc)]
        self.assertEqual(self.route(), play)
        self.assertEqual(self.route("--no-launcher"), ["native"])
        self.assertEqual(self.route(skip=True), ["native"])
        self.assertEqual(self.route(env={"PSX_NO_LAUNCHER": "1"}), ["native"])
        self.assertEqual(self.route("--no-launcher", "--launcher", skip=True,
                                    env={"PSX_NO_LAUNCHER": "1"}), play)
        self.assertEqual(self.route("--launcher", tools=True), ["hub", "--launcher", *play[2:]])
        self.assertEqual(self.route(disc=""), play[:4])

    def test_noninteractive_sessions_never_enter_the_hub(self):
        for key in ("AC1_DISC_TOOLS", "AC1_NATIVE", "PSX_HEADLESS", "AC1_UNITY_RENDER_CHILD",
                    "AC1_UNITY_TRANSPORT", "PSX_SIO1_FD", "PSX_SIO1_PORT", "RECOMPLAUNCHER_DATA",
                    "PSX_HIDDEN_WINDOW", "PSX_NETPLAY", "PSXRECOMP_NO_FORWARD"):
            with self.subTest(variable=key):
                self.assertEqual(self.route("--launcher", env={key: "1"}), ["native"])
        self.assertEqual(self.route(env={"PSXRECOMP_NO_FORWARD": "0"})[0], "hub")
        for args in (["--headless"], ["--headless-opengl"], ["--hidden-window"],
                     ["--launcher-disc-check"], ["--netplay"], ["--net-slot", "1"]):
            with self.subTest(args=args):
                self.assertEqual(self.route("--launcher", *args), ["native"])

    def test_custom_and_unhandled_commands_stay_native(self):
        for args in (["--game", "custom.toml"], ["--unknown", "value"], ["--game"],
                     ["--disc"], ["--renderer"], ["--memcard-dir"], ["--bios"],
                     ["--window-title", ""], ["--debug-port"], ["--renderer", "--launcher"]):
            with self.subTest(args=args):
                self.assertEqual(self.route("--launcher", *args), ["native"])

    def test_disc_override_and_selection(self):
        incoming = ["--disc", "old.cue", "--disc", "game folder/Disc 2.cue"]
        expected = ["hub", "--no-launcher", "--game", str(self.config), "--disc"]
        self.assertEqual(self.route(*incoming, disc="from-args"), expected + [str(self.disc)])
        other = self.root / "game folder/Disc 1.cue"
        self.assertEqual(self.route(*incoming, disc=other), expected + [str(other)])
        self.assertEqual(self.route(disc="from-args"), expected[:-1])

    def test_explicit_options_reach_play_and_tools(self):
        # The hub may relaunch from another cwd. Relative input paths must
        # still point at the files the caller chose, including embedded spaces.
        args = ["--disc", "game folder/Disc 2.cue", "--game", "game folder/game.toml",
                "--renderer", "opengl", "--memcard-dir", "card folder",
                "--bios", "bios image.bin", "--window-title", "Raven 2",
                "--debug-port", "9300", "--game-mode", "--no-game-mode"]
        for tools in (False, True):
            with self.subTest(tools=tools):
                kind, *child = self.route(*args, tools=tools)
                self.assertEqual(kind, "hub")
                self.assertEqual(child.count("--launcher"), int(tools))
                self.assertEqual(child.count("--no-launcher"), int(not tools))
                self.assertEqual(child[-4:], ["--debug-port", "9300", "--game-mode", "--no-game-mode"])
                for option, value in (("--game", self.config), ("--disc", self.disc),
                                      ("--renderer", "opengl"), ("--window-title", "Raven 2"),
                                      ("--memcard-dir", self.root / "card folder"),
                                      ("--bios", self.root / "bios image.bin")):
                    self.assertEqual(child.count(option), 1, child)
                    self.assertEqual(child[child.index(option) + 1], str(value))
        self.assertEqual(self.route(*args, skip=True), ["native"])
        self.assertEqual(self.route("--no-launcher", *args), ["native"])


if __name__ == "__main__":
    unittest.main()
