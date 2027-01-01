"""Offline Project Phantasma cache checks using metadata and synthetic bytes only."""
from contextlib import redirect_stdout
from hashlib import sha256
from io import BytesIO, StringIO
import json
import os
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

import precompile_cache as cache

pp = cache.pp_planner()


class CombatPlayerIdentities(unittest.TestCase):
    def test_gpu_players_have_separate_platform_and_manifest_guards(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            path = root / "player.execution.json"
            for serial, linux_id, energy_id, batch_id in (
                    (cache.PP_SERIAL, "e7a0ca91", "bc8c1ea7", "23055889"),
                    (cache.MOA_SERIAL, "f5bee3df", "f832164a", "c11df0da")):
                planner = cache.compiler_planner(serial)
                for platform, arch, stem, prefix in (
                        ("linux", "linux-x64", "HUD", linux_id),
                        ("win32", "win-x64", "WINDOWS_HUD", "0a2a1c64"),
                        ("linux", "linux-x64", "ENERGY", energy_id),
                        ("win32", "win-x64", "WINDOWS_ENERGY", "c2f8033c"),
                        ("linux", "linux-x64", "BATCH", batch_id),
                        ("win32", "win-x64", "WINDOWS_BATCH", "dd0c27f4")):
                    folder = root / serial / "gcc" / arch / planner.CACHE_TAG
                    identity = getattr(planner, stem + "_EXECUTION")
                    self.assertTrue(identity.startswith(prefix))
                    sample = dict(schema=1, profile="ENHANCED", identity=identity)
                    digest = sha256(json.dumps(sample, sort_keys=True, separators=(",", ":")).encode()).hexdigest()
                    path.write_text(json.dumps(sample))
                    with self.subTest(serial=serial, platform=platform), patch.object(cache.sys, "platform", platform):
                        with self.assertRaises(ValueError):
                            planner.verify_player(path, folder, 2, True)
                        with patch.object(planner, stem + "_MANIFEST", digest):
                            planner.verify_player(path, folder, 2, True)
                            for other in (folder.with_name("other"), root / "other" / "gcc" / arch / planner.CACHE_TAG):
                                with self.assertRaises(ValueError):
                                    planner.verify_player(path, other, 2, True)
                            path.write_text(json.dumps(dict(sample, implementations=[])))
                            with self.assertRaises(ValueError):
                                planner.verify_player(path, folder, 2, True)

    @patch.object(cache.sys, "platform", "linux")
    def test_model_players_require_their_own_reviewed_manifest_and_compiler(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            path = root / "player.execution.json"
            for serial, prefix in ((cache.PP_SERIAL, "9e7fbbca"), (cache.MOA_SERIAL, "a887647a")):
                with self.subTest(serial=serial):
                    planner = cache.compiler_planner(serial)
                    self.assertTrue(planner.MODEL_EXECUTION.startswith(prefix))
                    folder = root / serial / "gcc/linux-x64" / planner.CACHE_TAG
                    sample = dict(schema=1, profile="ENHANCED", identity=planner.MODEL_EXECUTION)
                    path.write_text(json.dumps(sample, indent=2))
                    # An identity copied into an incomplete manifest is insufficient.
                    with self.assertRaises(ValueError):
                        planner.verify_player(path, folder, 2, True)
                    digest = sha256(json.dumps(sample, sort_keys=True, separators=(",", ":")).encode()).hexdigest()
                    other = "OPENING_MANIFEST" if serial == cache.PP_SERIAL else "MANIFEST"
                    with patch.object(planner, other, digest), self.assertRaises(ValueError):
                        planner.verify_player(path, folder, 2, True)
                    with patch.object(planner, "MODEL_MANIFEST", digest):
                        planner.verify_player(path, folder, 2, True)
                        for target, flavor, cps in ((folder, 0, True), (folder, 2, False),
                                                    (folder.with_name("other"), 2, True)):
                            with self.assertRaises(ValueError):
                                planner.verify_player(path, target, flavor, cps)
                        path.write_text(json.dumps(dict(sample, implementations=[])))
                        with self.assertRaises(ValueError):
                            planner.verify_player(path, folder, 2, True)

    @patch.object(cache.sys, "platform", "win32")
    def test_windows_combat_requires_reviewed_native_player_and_cache(self):
        def digest(data):
            raw = json.dumps(data, sort_keys=True, separators=(",", ":")).encode("ascii")
            return sha256(raw).hexdigest()

        with TemporaryDirectory() as tmp, redirect_stdout(StringIO()):
            root = Path(tmp)
            build = root / "build"
            build.mkdir()
            for title in ("project-phantasma", "master-of-arena"):
                game, serial = cache.TITLES[title]
                planner = cache.compiler_planner(serial)
                with self.subTest(title=title):
                    self.assertTrue(planner.WINDOWS_EXECUTION.startswith("b6b393b8"))
                    self.assertTrue(planner.WINDOWS_MANIFEST.startswith("b0bd5508"))
                    folder = root / serial / "gcc/win-x64" / planner.CACHE_TAG
                    linux = root / serial / "gcc/linux-x64" / planner.CACHE_TAG
                    path = build / (game + ".execution.json")
                    sample = dict(schema=1, profile="ENHANCED", identity=planner.WINDOWS_EXECUTION,
                                  shared_contract_sha256="1" * 64,
                                  implementations=[dict(name="fixture", contract="v1", source_sha256="2" * 64)])
                    path.write_text(json.dumps(sample, indent=2))
                    # Even a correct execution identity needs the exact reviewed contents.
                    with self.assertRaises(ValueError):
                        planner.verify_player(path, folder, 2, True)
                    with patch.object(planner, "WINDOWS_MANIFEST", digest(sample)):
                        planner.verify_player(path, folder, 2, True)
                        with patch.object(cache, "installed", return_value=(root, root, 2, True)), \
                                patch.object(cache, "mission_folder", return_value=folder), \
                                patch.object(cache, "build_mapped") as mapped:
                            cache.build(root, root, title, "mapped", setup_dir=build, mode="combat")
                            mapped.assert_called_once()
                            self.assertEqual(mapped.call_args.args[5], serial)
                            self.assertIs(mapped.call_args.kwargs["setup_combat"], True)
                            mapped.reset_mock()
                            for mode in ("quick", "load", "full"):
                                with self.subTest(mode=mode):
                                    cache.build(root, root, title, "mapped", setup_dir=build, mode=mode)
                                    self.assertFalse(mapped.call_args.kwargs["setup_combat"])
                            for mode in ("combat", "load"):
                                cache.build(root, build, title, "mapped", mode=mode, request=0)
                                self.assertFalse(mapped.call_args.kwargs["setup_combat"])
                            mapped.reset_mock()
                            with patch.dict(os.environ, PSX_OVERLAY_ARCH_ABI="linux-x64"), self.assertRaises(ValueError):
                                cache.build(root, root, title, "mapped", setup_dir=build, mode="combat")
                            with patch.object(planner, "WINDOWS_MANIFEST", "0" * 64), self.assertRaises(ValueError):
                                cache.build(root, root, title, "mapped", setup_dir=build, mode="combat")
                            mapped.assert_not_called()
                        other = cache.MOA_SERIAL if serial == cache.PP_SERIAL else cache.PP_SERIAL
                        for target, flavor, cps in ((folder, 0, True), (folder, 2, False), (linux, 2, True),
                                                    (folder.with_name("unknown"), 2, True),
                                                    (root / other / "gcc/win-x64" / planner.CACHE_TAG, 2, True),
                                                    (root / serial / "gcc/win-arm64" / planner.CACHE_TAG, 2, True)):
                            with self.subTest(target=target, flavor=flavor, cps=cps), self.assertRaises(ValueError):
                                planner.verify_player(path, target, flavor, cps)
                        with patch.object(cache.sys, "platform", "linux"):
                            for target in (folder, linux):
                                with self.assertRaises(ValueError):
                                    planner.verify_player(path, target, 2, True)
                        path.write_text(json.dumps(dict(sample, implementations=[])))
                        with self.assertRaises(ValueError):
                            planner.verify_player(path, folder, 2, True)
                    # A matching digest cannot by itself authorize other profiles or Linux players.
                    for change in (dict(schema=2), dict(profile="STRICT"), dict(identity=planner.EXECUTION),
                                   dict(identity=planner.MODEL_EXECUTION)):
                        bad = dict(sample, **change)
                        path.write_text(json.dumps(bad))
                        with self.subTest(change=change), patch.object(planner, "WINDOWS_MANIFEST", digest(bad)), \
                                self.assertRaises(ValueError):
                            planner.verify_player(path, folder, 2, True)


class PPPlan(unittest.TestCase):
    def test_bounded_numeric_inputs_and_schedules(self):
        p = pp.read_plan()
        self.assertEqual(pp.SERIAL, cache.PP_SERIAL)
        self.assertEqual(p["maps"], [52, 55, 56, 57, 60, 61, 62, 64, 65, 66, 67, 68, 71])
        self.assertEqual(set(map(int, p["missions"])), set(range(18)) | set(range(21, 34)))
        for name, expected, count in (("missions", pp.MISSION_HASH, 394), ("focused", pp.FOCUS_HASH, 99)):
            raw = cache.mission_table(p[name])
            self.assertEqual(sha256(raw).hexdigest(), expected)
            self.assertEqual(len(raw.splitlines()), count)
        for key, row in zip(p["targets"], p["regions"], strict=True):
            kind, base, offset, size, digest, pcs, roots = row
            self.assertEqual(kind, 1)
            self.assertEqual(int(key[:8], 16), base)
            self.assertEqual((base % 4096, offset % 4, size % 4096), (0, 0, 4))
            self.assertLessEqual(offset + size, pp.ARCHIVE[1] * 2048)
            self.assertLessEqual(base + size, 0x200000)
            self.assertRegex(digest, "^[a-f0-9]{64}$")
            self.assertTrue(cache.addresses(base, size, pcs))
            if roots:
                self.assertTrue(cache.addresses(base, size, roots))
        self.assertEqual(len(set().union(*p["focused"].values())), 7)
        self.assertEqual(len(set(p["targets"]) - set().union(*p["missions"].values())), 11)
        self.assertEqual(len(p["missions"]["0"]), 40)
        self.assertEqual(pp.phase(0), "A.C. Test")
        self.assertEqual(pp.phase(16), "Mission 16")
        self.assertEqual(pp.phase(29), "Arena map 65")

    def test_shared_campaign_region_does_not_expand_arena(self):
        plan = pp.read_plan()
        common = "00056000_C031A8A4"
        test_only = "00056000_78682318"
        rows = dict(zip(plan["targets"], plan["regions"], strict=True))
        shared = rows[common]
        self.assertEqual(shared[:4], [1, 0x56000, 18102064, 90116])
        self.assertEqual(shared[1:3], rows[test_only][1:3])
        self.assertGreater(shared[3], rows[test_only][3])
        self.assertEqual(len(cache.addresses(shared[1], shared[3], shared[5])), 13880)
        self.assertEqual(len(cache.addresses(shared[1], shared[3], shared[6])), 34)
        for n in pp.REQUESTS:
            focused = plan["focused"][str(n)]
            full = plan["missions"][str(n)]
            self.assertEqual(common in focused, n <= 17)
            self.assertEqual(common in full, n <= 17)
            self.assertEqual(test_only in full, n == 0)
            self.assertNotIn(test_only, focused)
            self.assertEqual(len(focused), 5 if n == 0 else 4 if n <= 17 else 2)
            if n <= 17:
                for key in focused:
                    region = rows[key]
                    self.assertEqual(region[2] - region[1], shared[2] - shared[1])

    def test_plan_and_schedule_reject_changes(self):
        with TemporaryDirectory() as tmp:
            p = Path(tmp) / "plan"
            p.write_bytes(pp.PLAN.read_bytes() + b" ")
            with self.assertRaises(ValueError):
                pp.read_plan(p)
            p.unlink()
            if os.name != "nt":
                p.symlink_to(pp.PLAN)
                with self.assertRaises(ValueError):
                    pp.read_plan(p)
            missions = pp.read_plan()["missions"]
            missions["0"].pop()
            with self.assertRaises(ValueError):
                cache.schedule_stem(missions, pp.SERIAL)

    def test_archive_checks_sector_and_digest(self):
        raw = bytearray(2352)
        raw[1:11] = b"\xff" * 10
        raw[15] = 2
        expected = bytes(2048)
        with patch.object(pp, "ARCHIVE", [0, 1, sha256(expected).hexdigest()]):
            self.assertEqual(pp.read_archive(BytesIO(raw)), expected)
            for i in (0, 15, 18, 20, 24):
                corrupt = raw.copy()
                corrupt[i] ^= 1
                with self.assertRaises(ValueError):
                    pp.read_archive(BytesIO(corrupt))
            raw[18] = raw[22] = 32
            with self.assertRaises(ValueError):
                pp.read_archive(BytesIO(raw))
            with self.assertRaises(ValueError):
                pp.read_archive(BytesIO(raw[:-1]))

    def test_wrong_image_does_not_read_metadata(self):
        with TemporaryDirectory() as tmp, patch.object(pp, "read_plan") as hints:
            image = Path(tmp) / "disc"
            image.write_bytes(b"wrong")
            self.assertIsNone(pp.select(image, "full", None, False))
            with patch.object(pp, "IMAGE_SIZE", 5):
                self.assertIsNone(pp.select(image, "full", None, False))
            hints.assert_not_called()

    def test_prepatched_sources_keep_module_identities(self):
        original = pp.read_plan()
        moved = pp.undub_plan(original)
        self.assertEqual(original, pp.read_plan())
        self.assertEqual(moved["archive"], pp.UNDUB_ARCHIVE)
        self.assertEqual(list(moved["intro"]), list(pp.INTRO_REGIONS))
        before = original["regions"] + list(pp.INTRO_REGIONS.values())
        after = moved["regions"] + list(moved["intro"].values())
        self.assertEqual(len(after), 75)
        shifts = set()
        for old, new in zip(before, after, strict=True):
            self.assertEqual(old[:2] + old[3:], new[:2] + new[3:])
            shifts.add(new[2] - old[2])
            self.assertLessEqual(new[2] + new[3], pp.UNDUB_ARCHIVE[1] * 2048)
        self.assertEqual(shifts, {s * 2048 for s in (1, 34, 45, 46)})
        for start, size in ((0, 4), (4079 * 2048, 2049), (4744 * 2048, 4)):
            with self.assertRaises(ValueError):
                pp.undub_plan({"regions": [[1, 0, start, size]]})

    def test_prepatched_image_requires_match_before_reading_archive(self):
        with TemporaryDirectory() as tmp, patch.object(pp, "UNDUB_SIZE", 4), \
                patch.object(pp, "read_archive", return_value=b"archive") as archive:
            image = Path(tmp) / "disc"
            image.write_bytes(b"mock")
            with patch.object(pp, "read_plan") as hints:
                self.assertIsNone(pp.select(image, "full", None, False))
                hints.assert_not_called()
            with patch.object(pp, "UNDUB_SHA1", pp.hashlib.sha1(b"mock").hexdigest()):
                self.assertEqual(pp.select(image, "quick", None, False)[1:], ([], None))
                archive.assert_not_called()
                for mode, req, setup in (("full", None, False), ("combat", None, True), ("load", 21, False)):
                    plan, keys, data = pp.select(image, mode, req, setup)
                    self.assertTrue(keys)
                    self.assertEqual(plan, pp.undub_plan(pp.read_plan()))
                    self.assertEqual(data, b"archive")
                    self.assertTrue(archive.call_args.args[1])

    def test_mode_and_request_boundaries(self):
        with TemporaryDirectory() as tmp, patch.object(pp, "IMAGE_SIZE", 4), \
                patch.object(pp, "IMAGE_SHA1", pp.hashlib.sha1(b"mock").hexdigest()), \
                patch.object(pp, "read_archive", return_value=b"archive") as archive:
            image = Path(tmp) / "disc"
            image.write_bytes(b"mock")
            for mode in ("quick", "combat", "load"):
                self.assertEqual(pp.select(image, mode, None, False)[1:], ([], None))
            self.assertEqual(pp.select(image, "quick", 1, False)[1:], ([], None))
            archive.assert_not_called()
            for mode, setup, size in (("combat", True, 7), ("full", False, 73)):
                _, keys, _ = pp.select(image, mode, None, setup)
                self.assertEqual(len(keys), size)
            for req in sorted(pp.REQUESTS):
                plan, keys, _ = pp.select(image, "combat", req, False)
                self.assertEqual(keys, plan["focused"][str(req)])
                _, all_keys, _ = pp.select(image, "load", req, False)
                self.assertEqual(all_keys, plan["missions"][str(req)])
            for bad in (True, -1, 18, 19, 20, 34, "0", 3.0):
                with self.assertRaises(ValueError):
                    pp.select(image, "combat", bad, False)
            with self.assertRaises(ValueError):
                pp.select(image, "combat", 0, True)

    def test_rehydration_preserves_call_donors(self):
        data = b"p" * 4100 + b"q" * 4100
        rows = [[1, 0x40000 + i * 0x2000, off, 4100, sha256(data[off:off+4100]).hexdigest(),
                 [0, 1], [0, 1]] for i, off in enumerate((0, 4100))]
        keys = [cache.primary_key(cache.from_region(r, data)) for r in rows]
        plan = dict(regions=rows, targets=keys, missions={"0": keys})
        with patch.object(pp, "select", return_value=(plan, keys[:1], data)):
            groups, selected, _ = cache.pp_inputs(None, "combat", 0, False)
            self.assertEqual(selected, keys[:1])
            self.assertEqual([cache.primary_key(row) for row in groups[0]], keys)
            self.assertTrue(groups[0][0]["executed_pcs"])
            self.assertFalse(groups[0][1]["executed_pcs"])
            self.assertFalse(groups[0][1]["dispatch_entry_pcs"])
            keys[1] = "00042000_00000000"
            with self.assertRaises(ValueError):
                cache.pp_inputs(None, "combat", 0, False)

class PPBuild(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(TemporaryDirectory()))
        self.out = self.root / "cache"
        self.folder = self.out / pp.SERIAL / "gcc/linux-x64" / pp.CACHE_TAG
        self.manifest = self.root / "ArmoredCoreProjectPhantasma.execution.json"
        self.manifest.write_text(json.dumps(dict(schema=1, profile="ENHANCED", identity=pp.EXECUTION)))
        self.meta = pp.read_plan()
        self.keys = sorted(set().union(*self.meta["focused"].values()))
        self.enterContext(redirect_stdout(StringIO()))
        self.enterContext(patch.object(cache, "mission_folder", return_value=self.folder))
        self.enterContext(patch.object(cache.subprocess, "Popen", side_effect=AssertionError("unexpected compiler")))

    @patch.object(cache.sys, "platform", "linux")
    def test_generated_player_guard(self):
        pp.verify_player(self.manifest, self.folder, 2, True)
        for folder, flavor, cps in ((self.folder, 2, False), (self.folder, 0, True),
                                    (self.folder.parent / "wrong", 2, True),
                                    (self.out / "SCUS-94182/gcc/linux-x64" / pp.CACHE_TAG, 2, True)):
            with self.assertRaises(ValueError):
                pp.verify_player(self.manifest, folder, flavor, cps)
        self.manifest.write_text(json.dumps(dict(schema=1, profile="ENHANCED", identity="0" * 64)))
        with self.assertRaises(ValueError):
            pp.verify_player(self.manifest, self.folder, 2, True)

    @patch.object(cache.sys, "platform", "linux")
    def test_opening_identity_requires_reviewed_implementation_manifest(self):
        sample = dict(schema=1, profile="ENHANCED", identity=pp.OPENING_EXECUTION)
        self.manifest.write_text(json.dumps(sample))
        with self.assertRaisesRegex(ValueError,"Unverified"):
            pp.verify_player(self.manifest, self.folder, 2, True)
        sample["identity"] = "69cc29ce" + "0"*56
        self.manifest.write_text(json.dumps(sample))
        with self.assertRaises(ValueError):
            pp.verify_player(self.manifest, self.folder, 2, True)

    @patch.object(cache.sys, "platform", "linux")
    def test_only_explicit_linux_generate_prepares_combat(self):
        with patch.object(cache, "installed", return_value=(self.root, self.root, 2, True)), \
                patch.object(cache, "build_mapped") as mapped:
            for setup in (None, self.root):
                for mode in cache.MODES:
                    cache.build(self.root, self.root, "project-phantasma", "mapped",
                                setup_dir=setup, mode=mode)
                    self.assertEqual(mapped.call_args.args[5], pp.SERIAL)
                    self.assertEqual(mapped.call_args.kwargs["setup_combat"],
                                     bool(setup) and mode == "combat")
            with patch.object(cache.sys, "platform", "win32"), self.assertRaises(ValueError):
                cache.build(self.root, self.root, "project-phantasma", "mapped")
            with self.assertRaises(ValueError):
                cache.build(self.root, self.root, "master-of-arena", "mapped")

    def invoke(self, mode, request=None, setup=False, keys=None, check=False):
        selected = keys or []
        rows = [[{}]] if selected else []
        with patch.object(cache, "pp_inputs", return_value=(rows, selected, self.meta["missions"])), \
                patch.object(cache, "mapped_inputs", side_effect=AssertionError("AC1 data used")), \
                patch.object(cache, "compiler_selection", side_effect=AssertionError("AC1 variants used")):
            cache.build_mapped(self.root, self.root, self.root, self.root, self.out, pp.SERIAL,
                               2, True, check, False, mode, request, setup_combat=setup)

    def test_no_compile_for_policy_only_and_reused_schedule(self):
        with patch.object(cache, "run_compiler") as compiler:
            self.invoke("combat", setup=True, keys=self.keys, check=True)
            self.assertFalse(self.out.exists())
            for mode in ("quick", "combat", "load"):
                self.invoke(mode)
                self.assertEqual((self.folder / (cache.PP_STEM + ".mode")).read_text(), mode + "\n")
                for suffix, identity in ((".plan", pp.MISSION_HASH), (".focus", pp.FOCUS_HASH)):
                    raw = (self.folder / (cache.PP_STEM + suffix)).read_bytes()
                    self.assertEqual(sha256(raw).hexdigest(), identity)
            self.assertFalse((self.folder / (cache.PP_STEM + ".full")).exists())
            self.assertFalse(list(self.folder.glob("ac1-*")))
            compiler.assert_not_called()

    def fake_compile(self, *args, **kwargs):
        self.assertEqual(kwargs["serial"], pp.SERIAL)
        self.assertTrue(kwargs["primary_only"])
        keys = json.loads(kwargs["selection"].read_bytes())
        self.assertEqual(keys, kwargs["stage"][0])
        kwargs["folders"].add(self.folder)
        self.folder.mkdir(parents=True, exist_ok=True)
        for key in keys:
            for ext in (".ranges", ".so" if os.name != "nt" else ".dll"):
                (self.folder / (key + ext)).write_bytes(b"synthetic")
        return len(keys), 0, 0

    def test_two_opening_passes_keep_independent_roots(self):
        intro=list(pp.INTRO_REGIONS)
        for mode, setup, primary in (("combat", True, self.keys), ("full", False, self.meta["targets"])):
            keys=primary+intro
            visits=[]
            def compile_rows(*args,**kwargs):
                picked=json.loads(kwargs["selection"].read_bytes())
                visits.append(picked)
                self.assertEqual(bool(kwargs["primary_only"]), True)
                self.assertEqual(kwargs["stage"][0],keys)
                self.assertEqual(kwargs["serial"],pp.SERIAL)
                self.folder.mkdir(exist_ok=True,parents=True)
                kwargs["folders"].add(self.folder)
                for key in picked:
                    for ext in (".ranges",".so" if os.name!="nt" else ".dll"):
                        (self.folder/(key+ext)).write_bytes(b"test")
                return len(picked),0,0
            for name in ("compile_overlays.py","psxrecomp-game"+cache.SUFFIX):
                (self.root/name).write_bytes(b"test")
            def run():
                with patch.object(cache,"pp_inputs",return_value=([[{}],[{}]],keys,self.meta["missions"])), \
                        patch.object(cache,"run_compiler",side_effect=compile_rows), \
                        patch.object(cache,"compiler_path",return_value=self.manifest):
                    cache.build_mapped(self.root,self.root,self.manifest,self.root,self.out,pp.SERIAL,
                                       2,True,False,False,mode,None,setup_combat=setup)
            run()
            self.assertEqual(visits,[primary,intro])
            if mode=="full":
                run()
                self.assertEqual(len(visits),2)
                (self.folder/(intro[0]+".ranges")).unlink()
                run()
                self.assertEqual(visits,[primary,intro]*2)
                with patch.dict(pp.INTRO_REGIONS,{intro[0]:["changed-demand"]}):
                    run()
                self.assertEqual(len(visits),6)

    def test_bad_opening_order_fails_before_compile(self):
        with patch.object(cache,"pp_inputs",return_value=([[{}],[{}]],self.keys,self.meta["missions"])):
            with self.assertRaisesRegex(ValueError, "opening module order"):
                cache.build_mapped(self.root,self.root,self.root,self.root,self.out,pp.SERIAL,
                                   2,True,False,False,"combat",None,setup_combat=True)

    def test_combat_setup_and_live_paths(self):
        with patch.object(cache, "run_compiler", side_effect=self.fake_compile) as run:
            self.invoke("combat", setup=True, keys=self.keys)
            self.assertTrue(run.call_args.kwargs["parallel_pilot"])
            self.assertFalse(run.call_args.kwargs["live"])
            for request in (0, 16, 29):
                self.invoke("load", request, keys=self.meta["missions"][str(request)])
                self.assertTrue(run.call_args.kwargs["live"])
                self.assertEqual(run.call_args.kwargs["stage"][1], pp.phase(request))
            self.assertFalse((self.folder / (cache.PP_STEM + ".full")).exists())

    def test_full_receipt_is_title_specific_and_requires_paired_files(self):
        keys = self.meta["targets"]
        with patch.object(cache, "run_compiler", side_effect=self.fake_compile) as run, \
                patch.object(cache, "compiler_path", return_value=self.manifest):
            for name in ("compile_overlays.py", "psxrecomp-game" + cache.SUFFIX):
                (self.root / name).write_bytes(b"synthetic")
            def full():
                with patch.object(cache, "pp_inputs", return_value=([[{}]], keys, self.meta["missions"])):
                    cache.build_mapped(self.root, self.root, self.manifest, self.root, self.out, pp.SERIAL,
                                       2, True, False, False, "full")
            full()
            full()
            self.assertEqual(run.call_count, 1)
            marker = self.folder / (cache.PP_STEM + ".full")
            ac1 = cache.full_receipt(self.folder, keys, self.root, self.manifest, self.manifest, True)
            self.assertNotEqual(marker.read_bytes(), ac1)
            self.invoke("quick")
            full()
            self.assertEqual(run.call_count, 1)
            (self.folder / (keys[0] + ".ranges")).unlink()
            full()
            self.assertEqual(run.call_count, 2)


class AC1Opening(unittest.TestCase):
    def test_extra_word_runs_are_bounded_and_cover_old_entries(self):
        meta=json.loads(cache.MAPPED_PLAN.read_bytes())
        regions=meta["inputs"][0]["regions"]
        self.assertEqual(len(cache.AC1_OPENING),2)
        for key,(index,exec_runs,dispatch) in cache.AC1_OPENING.items():
            self.assertIn(index,meta["sources"]["mount"])
            self.assertIn(key,meta["mount"])
            self.assertNotIn(key,meta["full"])
            _,base,_,length,_,prior,entries=regions[index]
            self.assertTrue(key.startswith(f"{base:08X}_"))
            calls=set(cache.addresses(base,length,dispatch))
            executed=set(cache.addresses(base,length,exec_runs))
            self.assertLessEqual(set(cache.addresses(base,length,prior)),executed)
            self.assertLessEqual(set(cache.addresses(base,length,entries)),calls)
            self.assertLessEqual(calls,executed)
        with self.assertRaises(ValueError):
            cache.ac1_opening_rows(meta,meta["inputs"][0],b"")

    def test_supplement_never_expands_live_requests(self):
        meta=json.loads(cache.MAPPED_PLAN.read_bytes())
        for mode in cache.MODES:
            for n in [None]+list(map(int,meta["missions"])):
                self.assertFalse(set(cache.partition(meta,mode,n)).intersection(cache.AC1_OPENING))


if __name__ == "__main__":
    unittest.main()
