"""AC1 combat cache policy. Use only the shipped metadata, without game inputs."""
import json
from pathlib import Path
import unittest
from unittest.mock import patch

import precompile_cache as cache


class AC1CombatSetup(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.plan = json.loads(cache.MAPPED_PLAN.read_bytes())

    def test_generate_selection_by_release(self):
        common = {0x4C000, 0x58000, 0x5B000, 0x67000}
        extra = {0x60000, 0x64000, 0x6C000, 0x6D000, 0x73000}
        for platform, reprint, expected in (
            ("linux", False, common | extra),
            ("linux", True, common),
            ("win32", False, common | extra),
            ("win32", True, common),
        ):
            with self.subTest(platform=platform, reprint=reprint), \
                    patch.object(cache.sys, "platform", platform):
                keys = cache.combat_for_setup(reprint=reprint)
                self.assertEqual(keys, sorted(set(keys)))
                self.assertEqual(len(keys), len(expected))
                self.assertEqual({int(k[:8], 16) for k in keys}, expected)
                self.assertLessEqual(set(keys), cache.combat_keys())
                self.assertLessEqual(set(keys), set(self.plan["missions"]["0"]))
                self.assertTrue(set(keys).isdisjoint(cache.AC1_OPENING))

    def test_live_requests_stay_small(self):
        priority = cache.combat_keys()
        for request, allowed in self.plan["missions"].items():
            with self.subTest(request=request):
                wanted = {0x58000, 0x5B000 if request == "0" else 0x67000}
                expected = [k for k in allowed if int(k[:8], 16) in wanted
                            and k in priority]
                actual = cache.partition(self.plan, "combat", int(request))
                self.assertEqual(actual, expected)
                self.assertIn(len(actual), (1, 2))
        for mode in ("combat", "quick", "load"):
            self.assertEqual(cache.partition(self.plan, mode, None), [])
        self.assertEqual(cache.partition(self.plan, "full", None), self.plan["full"])

    def test_prepare_only_during_explicit_combat_setup(self):
        root = Path(__file__).resolve().parents[1]
        with patch.object(cache, "installed", return_value=(root, root, 2, True)), \
                patch.object(cache, "configured", return_value=root), \
                patch.object(cache, "build_mapped") as mapped:
            for platform in ("linux", "win32"):
                for setup in (None, root):
                    for mode in cache.MODES:
                        for request in (None, 0, 1):
                            with self.subTest(platform=platform, setup=setup, mode=mode, request=request), \
                                    patch.object(cache.sys, "platform", platform):
                                mapped.reset_mock()
                                if platform == "win32" and request is not None and (
                                        setup is not None or mode not in ("load", "combat")):
                                    with self.assertRaises(ValueError):
                                        cache.build(root, root, "armored-core", "mapped", mode=mode,
                                                    setup_dir=setup, request=request)
                                    mapped.assert_not_called()
                                    continue
                                cache.build(root, root, "armored-core", "mapped",
                                            mode=mode, setup_dir=setup, request=request)
                                mapped.assert_called_once()
                                self.assertEqual(mapped.call_args.args[5], "SCUS-94182")
                                self.assertEqual(mapped.call_args.kwargs["setup_combat"],
                                                 setup is not None
                                                 and mode == "combat" and request is None)


if __name__ == "__main__":
    unittest.main()
