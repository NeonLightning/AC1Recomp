"""Exercise guest and Unity timing checks with small synthetic logs."""
import tempfile
import unittest
from unittest.mock import patch
from pathlib import Path

from check_cache_fps import check, check_unity


@patch("builtins.print", lambda *args, **kwargs: None)
class CacheTimingTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.log = Path(directory.name) / "unity-game.log"

    def test_active_windows_only(self):
        self.log.write_text(
            "Compiler busy 0 frames  |  Simulation max 0.00 ms\n"
            "[FPS] game: 40.0 fps\n"
            "Compiler busy 28 frames  |  Simulation max 36.00 ms\n"
            "[FPS] game: 55.0 fps\n"
            "Cache simulation: 28 frames over_budget=2 over_double=1\n")
        self.assertTrue(check(self.log, 55))
        self.assertFalse(check(self.log, 55.1))

    def test_all_windows(self):
        self.log.write_text(
            "Simulation 9.12 ms avg  48.00 ms max  |  VK fence max 0.04 ms\n"
            "Compiler busy 0 frames  |  Simulation max 0.00 ms\n"
            "[FPS] game: 54.9 fps\n"
            "Simulation 8.01 ms avg  25.00 ms max\n"
            "Compiler busy 20 frames  |  Simulation max 20.00 ms\n"
            "Cache simulation: 20 frames over_budget=2 over_double=0\n"
            "[FPS] game: 60.0 fps\n")
        self.assertTrue(check(self.log, 55))
        self.assertFalse(check(self.log, 55, all_windows=True))
        self.assertTrue(check(self.log, 54, all_windows=True))
        self.log.write_text(self.log.read_text().replace("Simulation 8.01 ms avg  25.00 ms max", ""))
        with self.assertRaisesRegex(ValueError, "missing simulation peak"):
            check(self.log, 55, all_windows=True)

    def test_interleaved_wine_output(self):
        self.log.write_text(
            "[FPS] game: 54.9 fps (0.92x) | frames: 28\n"
            "AC1 performance: Game 55 FPS\n"
            "Compiler busy 28 frames  |  Simulati[FPS] game: 60.0 fps\n"
            "on max 36.00 ms\n"
            "AC1 performance: Game 60 FPS\n"
            "Compiler busy 0 frames  |  Simulation max 0.00 ms\n")
        self.assertFalse(check(self.log, 55, interleaved=True))
        self.assertTrue(check(self.log, 54, interleaved=True))
        original = self.log.read_text()
        self.log.write_text(original + "AC1 performance: [FPS] game: 60.0 fps\n")
        self.assertFalse(check(self.log, 55, interleaved=True))
        self.log.write_text(original + "[FPS] game: 60.0 fps\n")
        with self.assertRaisesRegex(ValueError, "unpaired"):
            check(self.log, 55, interleaved=True)
        self.log.write_text(original.replace("55 FPS", "57 FPS"))
        with self.assertRaisesRegex(ValueError, "misaligned"):
            check(self.log, 55, interleaved=True)

    def test_inconsistent_counts(self):
        self.log.write_text(
            "Compiler busy 30 frames  |  Simulation max 17.00 ms\n"
            "[FPS] game: 60.0 fps\n"
            "Cache simulation: 29 frames over_budget=1 over_double=0\n")
        with self.assertRaisesRegex(ValueError, "incomplete"):
            check(self.log, 55)

    def test_unity_dip(self):
        self.log.write_text("Unity 70.0 FPS  |  1% low 50.0\nUnity 54.9 FPS  |  1% low 33.1\n")
        self.assertFalse(check_unity(self.log, 55))

    def test_blend_contribution(self):
        timing = "Unity 60.0 FPS  |  1% low 50.0\n"
        for peak in ("0.00", "8.34", "8.33"):
            self.log.write_text(timing + f"Blend age 0.00 ms avg | {peak} ms max\n")
            if peak == "8.33":
                self.assertTrue(check_unity(self.log, 55, require_blend=True))
            else:
                with self.assertRaisesRegex(ValueError, "blend contribution"):
                    check_unity(self.log, 55, require_blend=True)

    def test_missing_unity_data(self):
        self.log.write_text("AC1 timing\n")
        with self.assertRaisesRegex(ValueError, "missing Unity"):
            check_unity(self.log, 55)


if __name__ == "__main__":
    unittest.main()
