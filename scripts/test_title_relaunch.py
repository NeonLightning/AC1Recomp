"""Exercise the real setup host's first relaunch without running the generator."""
import os
from pathlib import Path
import runpy
import shlex
import subprocess
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
PSX = ROOT / "psxrecomp"
# Reuse the framework test's isolated host environment and argv recorder.
HELPERS = runpy.run_path(str(PSX / "runtime/tests/test_codegen_host_handover_launcher.py"))

PROBE = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "psxrecomp_codegen_host.h"

int recomp_launcher_relaunch_exe(char *out, size_t cap) {
    const char *recorder = getenv("TEST_RECORDER");
    if (!recorder || strlen(recorder) >= cap) return 0;
    strcpy(out, recorder);
    return 1;
}

int main(int argc, char **argv) {
    PsxrecompCodegenHostConfig cfg = {0};
    cfg.cmake_target = "psx-runtime";
    cfg.exe_basename = "Probe";
    cfg.gen_marker_relpath = "generated/missing.c";
    psxrecomp_codegen_host_forward_if_built(&cfg, argc, argv);
    if (!psxrecomp_codegen_host_sources_missing(&cfg)) return 3;
    /* Emulate returning from the wizard. Never request an install or build. */
    psxrecomp_codegen_host_relaunch_or_exit(getenv("TEST_DISC"));
    return 4;
}
"""


class FirstRelaunch(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory(prefix="title relaunch ")
        cls.addClassCleanup(tmp.cleanup)
        cls.root = Path(tmp.name).resolve()
        suffix = ".exe" if os.name == "nt" else ""
        cls.setup = cls.root / ("setup" + suffix)
        cls.recorder = cls.root / ("record args" + suffix)
        third_party = ROOT / "recomp-ui/src"
        cc = shlex.split(os.environ.get("CC", "cc"))
        probe = cls.root / "probe.c"
        product = cls.root / "recorder.c"
        probe.write_text(PROBE)
        product.write_text(HELPERS["PRODUCT"])
        subprocess.run([*cc, "-std=gnu11", "-o", cls.setup, probe, HELPERS["HOST_C"],
                        "-DAC1_TITLE_MENU=1", '-DPSX_SETUP_BIOS_STEMS="SCPH5552"',
                        '-DPSX_SETUP_FRAMEWORK_REL="psxrecomp"',
                        "-I", PSX / "host", "-I", PSX / "runtime/include",
                        "-I", third_party, "-I", third_party / "common"], check=True)
        subprocess.run([*cc, "-std=gnu11", "-o", cls.recorder, product], check=True)

    def handoff(self, argv, disc="chosen disc.cue"):
        with tempfile.TemporaryDirectory(dir=self.root) as temp:
            project = Path(temp)
            (project / "psxrecomp").mkdir()
            (project / "psxrecomp/psxrecomp_cli.py").touch()
            (project / "game.toml").write_text("[game]\n")
            out = project / "argv.txt"
            sandbox = project / "sandbox"
            env = HELPERS["host_environment"](sandbox)
            env.update(PSXRECOMP_PROJECT_ROOT=temp, TEST_RECORDER=str(self.recorder),
                       TEST_DISC=disc, HANDOVER_ARGS_OUT=str(out))
            self.assertFalse(HELPERS["roots_outside"](env, sandbox))
            self.assertFalse(set(argv).intersection(HELPERS["FORBIDDEN_ARGS"]))
            self.assertFalse(set(env).intersection(HELPERS["FORBIDDEN_VARS"]))
            proc = subprocess.run([self.setup, *argv], cwd=project, env=env, timeout=10,
                                  capture_output=True, text=True)
            self.assertEqual(proc.returncode, 0, proc.stderr)
            # Windows starts the product asynchronously.
            deadline = time.monotonic() + 5
            while time.monotonic() < deadline and (not out.exists() or not out.stat().st_size):
                time.sleep(.05)
            self.assertTrue(out.is_file(), proc.stderr)
            self.assertFalse(HELPERS["sandbox_leftovers"](sandbox))
            lines = out.read_text().splitlines()
            self.assertEqual(lines[0], "started")
            return lines[1:]

    def test_setup_overrides_survive_with_only_the_chosen_disc(self):
        keep = ["--game", "local title/game.toml", "--renderer", "opengl",
                "--memcard-dir", "external cards", "--bios", "bios image.bin",
                "--debug-port", "9300", "--window-title", "Raven 2",
                "--game-mode", "--no-game-mode"]
        caller = ["--launcher", "--disc", "retired disc.cue", *keep[:4],
                  "--headless", "--headless-opengl", "--launcher-disc-check",
                  "--hidden-window", "--no-launcher", "--setup", "--tool", "--unknown", "ignored",
                  *keep[4:], "--disc", "old disc.cue"]
        self.assertEqual(self.handoff(caller), ["--no-launcher", "--disc", "chosen disc.cue", *keep])

    def test_empty_disc_does_not_reuse_original_disc(self):
        self.assertEqual(self.handoff(["--disc", "old.cue", "--renderer", "vulkan"], disc=""),
                         ["--no-launcher", "--renderer", "vulkan"])

    def test_literal_titles_and_trailing_backslashes(self):
        args = ["--window-title", 'Raven "Alpha" & Omega', "--memcard-dir", "C:\\Save folder\\"]
        self.assertEqual(self.handoff(args), ["--no-launcher", "--disc", "chosen disc.cue", *args])

    def test_missing_option_values_do_not_consume_following_switches(self):
        args = ["--renderer", "--game-mode", "--bios", "", "--window-title"]
        self.assertEqual(self.handoff(args), ["--no-launcher", "--disc", "chosen disc.cue", "--game-mode"])

    def test_default_relaunch(self):
        self.assertEqual(self.handoff([]), ["--no-launcher", "--disc", "chosen disc.cue"])


if __name__ == "__main__":
    unittest.main()
