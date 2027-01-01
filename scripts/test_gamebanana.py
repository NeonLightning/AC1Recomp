"""Run with python3 -B scripts/test_gamebanana.py. No network or game files."""
import contextlib
import hashlib
import io
import json
from pathlib import Path
import stat
import tempfile
import unittest
from unittest.mock import patch
import zipfile

import gamebanana as gb
import pack_media


EXAMPLES = Path(__file__).resolve().parents[1] / "examples"
CLOCK = EXAMPLES / "hangar-clock"
AC = "SCUS-94182"
PP = "SLUS-00670"
MOA = "SLUS-01030"


def contents(folder=CLOCK):
    return {p.name: p.read_bytes() for p in folder.iterdir() if p.is_file()}


def archive(items=None, prefix=""):
    data = io.BytesIO()
    with zipfile.ZipFile(data, "w", compression=zipfile.ZIP_DEFLATED) as z:
        for name, value in (contents() if items is None else items).items():
            z.writestr(prefix + name if isinstance(name, str) else name, value)
    return data.getvalue()


class LocalTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.mods = self.root / "mods/installed"

    def test_shipped_examples(self):
        mods = [CLOCK, *sorted(EXAMPLES.glob("solstice*"))]
        self.assertEqual(len(mods), 11)
        for serial in (AC, PP, MOA):
            dest = self.root / serial / "mods/installed"
            for sample in mods:
                original = contents(sample)
                info = gb.tomllib.loads(original["manifest.toml"].decode())
                self.assertEqual(gb.install(archive(original), dest, serial), info["name"])
                self.assertEqual(contents(dest / info["id"]), original)
            self.assertEqual(len(list(dest.iterdir())), 11)

    def test_wrapper_and_duplicate_in_store_named_folder(self):
        self.assertEqual(gb.install(archive(prefix="Clock/"), self.mods, PP), "Hangar Clock")
        dest = self.mods / "ac1.hangar-clock"
        for name in ("store-1234", "ac1.hangar-clock/1.0.0"):
            new = self.mods / name
            new.parent.mkdir(exist_ok=True)
            dest.rename(new)
            dest = new
            original = contents(dest)
            with self.assertRaisesRegex(gb.Problem, "Already"):
                gb.install(archive(), self.mods, AC)
            self.assertEqual(contents(dest), original)

    def test_path_and_payload_rejections(self):
        symlink = zipfile.ZipInfo("info.txt")
        symlink.external_attr = (stat.S_IFLNK | 0o777) << 16
        for name in ("../escape.txt", "folder/../escape.txt", "/tmp/item.txt", r"a\file.txt",
                     "C:/item.txt", "NUL.txt", "AUX.png", "folder./x.jpg", "x:stream.txt",
                     "hud.JSON", "a/manifest.toml", "x.py", "a.dll", "a.exe", symlink):
            with self.subTest(name=name):
                with self.assertRaises(gb.Problem):
                    gb.install(archive({**contents(), name: b"data"}), self.mods, AC)
        self.assertFalse(self.mods.exists())

    def test_preview_data_and_link_policy(self):
        slot = self.root / "project-preview"
        mods = slot / "source/mods"
        mods.parent.mkdir(parents=True)
        target = self.root / "preview-data/mods"
        target.mkdir(parents=True)
        (slot / ".owner").write_text("AC1Recomp standalone preview v1\n")
        mods.symlink_to(target, target_is_directory=True)
        gb.install(archive(), mods / "installed", MOA)
        self.assertTrue((target / "installed/ac1.hangar-clock/hud.json").is_file())
        mods.unlink()
        mods.symlink_to(self.root, target_is_directory=True)
        with self.assertRaises(gb.Problem):
            gb.install(archive(), mods / "installed", MOA)
        self.assertFalse((self.root / "installed").exists())

    def test_wrong_game_id_and_plugin(self):
        for src, old, new in ((CLOCK, b'game_id = "*"', b'game_id = "SLUS-00670"'),
                              (CLOCK, b'ac.hud.v1', b'unknown.native'),
                              (CLOCK, b'ac1.hangar-clock', b'../clock'),
                              (CLOCK, b'ac1.hangar-clock', b'con.a'),
                              (CLOCK, b'declarative', b'native')):
            files = contents(src)
            self.assertIn(old, files["manifest.toml"])
            files["manifest.toml"] = files["manifest.toml"].replace(old, new)
            with self.assertRaises(gb.Problem):
                gb.install(archive(files), self.mods, AC)
        self.assertFalse(self.mods.exists())

    def test_limits_and_failed_staging(self):
        for limit in ("ARCHIVE_LIMIT", "EXPANDED_LIMIT", "FILES_LIMIT"):
            with patch.object(gb, limit, 1), self.assertRaises(gb.Problem):
                gb.install(archive(), self.mods, AC)
        with self.assertRaises(gb.Problem):
            gb.install(archive({**contents(), "hud.json": b"{}"}), self.mods, AC)
        self.assertEqual(list(self.mods.iterdir()), [])
        self.assertEqual(list(self.mods.parent.iterdir()), [self.mods])

    def make_media(self, kind="fmv", key="armored-core-1.0"):
        folder = self.root / "source"
        folder.mkdir(exist_ok=True)
        out = self.root / ("test-" + kind + ".zip")
        if kind == "textures":
            f = folder / "texpage-P4-3631D2A04EC85311-9CBCDEA9305D7528-64x256-4-2-8x2-P0-15.png"
            f.write_bytes(b"\x89PNG\r\n\x1a\n" + bytes(32))
        else:
            (folder / "123.mp4").write_bytes(bytes(4) + b"ftyp" + bytes(32))
            (folder / "123.webm").write_bytes(b"\x1a\x45\xdf\xa3" + bytes(10))
            (folder / "124.webm").write_bytes(b"\x1a\x45\xdf\xa3" + bytes(10))
        pack_media.build(folder, out, kind, key, "local.test-" + kind, 'A "demo"', "Local", "1.0.0")
        with zipfile.ZipFile(out) as z:
            return {name: z.read(name) for name in z.namelist()}

    def test_media_packer(self):
        movies = self.make_media()
        self.assertEqual(json.loads(movies["fmv.json"])["movies"]["armored-core-1.0"],
                         {"123": "123.mp4", "124": "124.webm"})
        textures = self.make_media("textures")
        for items in (movies, textures):
            with self.assertRaises(gb.Problem):
                gb.install(archive(items), self.mods, PP)
            with patch.object(gb, "SMALL_ARCHIVE", 1), patch.object(gb, "CHUNK", 7):
                self.assertEqual(gb.install(io.BytesIO(archive(items, "wrapper/")), self.mods, AC), 'A "demo"')
        self.assertTrue((self.mods / "local.test-fmv/fmv/123.mp4").is_file())
        self.assertEqual(len(list((self.mods / "local.test-textures").rglob("*.png"))), 1)

    def test_detail_round_trip(self):
        png = b"\x89PNG\r\n\x1a\n" + bytes(32)
        source = self.root / "patches"
        source.mkdir()
        images = {
            "detaila-texupload-C16-1AAABBBBCCCCDDDD-320x240-0-0-320x240.png": png,
            "detail-texpage-P4-0123456789ABCDEF-0123456789abcdef-64x256-4-2-8x2-P0-15.png": png,
            "detail-texupload-STP8-0000000000000001-0000000000000002-8x3-2-1-14x2-P0-255.PNG": png,
            "detail-texupload-C16-abcdabcdabcdabcd-32x18-1-0-31x18.png": png,
            "detail-texpage-STC16-2222222222222222-256x256-0-0-256x256.png": png,
            "texupload-P8-AAAAAAAAAAAAAAAA-BBBBBBBBBBBBBBBB-32x4-0-0-64x4-P0-255.jpg": b"\xff\xd8\xff" + bytes(32),
            "TEXPAGE-C16-FF00000000000000-256x256-0-0-256x256.WebP": b"RIFF" + bytes(4) + b"WEBP" + bytes(8),
        }
        for name, data in images.items():
            (source / name).write_bytes(data)
        for disc, serial in gb.DISCS.items():
            with self.subTest(disc=disc):
                path = self.root / (disc + ".zip")
                mods = self.root / disc / "mods/installed"
                self.assertEqual(pack_media.build(source, path, "textures", disc, "local.detail",
                                                  "Detail", "Local", "1.0.0"), len(images))
                with zipfile.ZipFile(path) as zipped:
                    info = gb.tomllib.loads(zipped.read("manifest.toml").decode())
                    self.assertEqual(info["target"], [{"game_id": serial}])
                    self.assertEqual(info["plugin"], [{"id": "ac.textures.v1", "feature": "textures",
                                                       "netplay": "host_only"}])
                with self.assertRaisesRegex(gb.Problem, "target"):
                    gb.install(path.read_bytes(), mods, PP if serial == AC else AC)
                self.assertEqual(gb.install(path.read_bytes(), mods, serial), "Detail")
                self.assertEqual(contents(mods / "local.detail/textures" / disc), images)

    def test_rgba_detail_keys(self):
        key = "texupload-P8-AAAAAAAAAAAAAAAA-BBBBBBBBBBBBBBBB-32x4-0-0-64x4-P0-255.png"
        rgba = "detaila-" + key
        self.assertEqual(gb.texture_key(key), gb.texture_key(rgba))
        for alias in (key, "detail-" + key, rgba):
            seen = {}
            self.assertTrue(gb.register_texture(seen, "disc1", rgba))
            self.assertTrue(gb.register_texture(seen, "disc2", alias))
            with self.assertRaises(gb.Problem):
                gb.register_texture(seen, "disc1", alias)
        for invalid in ("DETAILA-" + key, "detail-" + rgba, rgba[:-3] + "jpg",
                        rgba.replace("-P0-", "-P1-"), rgba.replace("0-0-64", "0-0-65")):
            with self.assertRaises(gb.Problem):
                gb.register_texture({}, "disc1", invalid)

    def test_invalid_detail(self):
        files = self.make_media("textures", "project-phantasma")
        original = next(k for k in files if k.endswith(".png"))
        png = files.pop(original)
        root = "textures/project-phantasma/"
        name = "detail-" + Path(original).name
        jpg = b"\xff\xd8\xff" + bytes(32)
        for invalid in (name.replace("detail-", "Detail-"), "detail-" + name, name + ".png",
                        name.replace("texpage", "Texpage"), name.replace(".png", ".jpg"),
                        name.replace(".png", ".webp"), name.replace("64x256", "64x128"),
                        name.replace("4-2-8x2", "3-2-8x2"), name.replace("8x2", "8x0"),
                        name.replace("4-2-8x2", "252-2-8x2"), name.replace("P0-15", "P7-4"),
                        name.replace("P0-15", "P0-16"), name.replace("-P0-15", ""),
                        name.replace("9CBCDEA9305D7528-", ""), name.replace("9CBCDEA9305D7528", "123"),
                        "detail-texupload-C16-AAAAAAAAAAAAAAAA-8x2-0-0-8x2-P0-15.png"):
            with self.subTest(invalid=invalid), self.assertRaises(gb.Problem):
                gb.install(archive({**files, root + invalid: jpg if invalid.endswith(".jpg") else png}), self.mods, PP)
        for path, data in (("textures/armored-core-1.0/" + name, png), (root + name, jpg)):
            with self.subTest(path=path), self.assertRaises(gb.Problem):
                gb.install(archive({**files, path: data}), self.mods, PP)
        self.assertFalse(any(self.mods.glob("*")))
        self.assertFalse(any(self.mods.parent.glob(".import-*")))

    def test_detail_packer_rejects_conflicts_and_invalid_patches(self):
        source = self.root / "inputs"
        source.mkdir()
        png = b"\x89PNG\r\n\x1a\n" + bytes(32)
        name = "texupload-C16-1234567890ABCDEF-32x18-1-0-31x18.png"
        (source / name).write_bytes(png)
        out = self.root / "bad.zip"
        for invalid in ("detail-" + name, "detail-" + name.replace("31x18", "031x18"),
                        "DETAIL-" + name, "detail-detail-" + name,
                        "detail-" + name + ".png", "detail-" + name[:-3] + "jpg"):
            extra = source / invalid
            extra.write_bytes(png)
            with self.subTest(invalid=invalid), self.assertRaises(gb.Problem):
                pack_media.build(source, out, "textures", "project-phantasma", "local.bad", "Test", "Local", "1.0.0")
            self.assertFalse(out.exists())
            extra.unlink()

    def test_detail_requires_palette_from_zero_only_for_indexed_patches(self):
        files = self.make_media("textures")
        image = next(k for k in files if k.endswith(".png"))
        png = files.pop(image)
        source = self.root / "patches"
        source.mkdir()
        for mode, span in (("P4", "P1-15"), ("STP4", "P01-14"), ("P8", "P1-255"), ("STP8", "P6-240")):
            key = f"texupload-{mode}-0123456789ABCDEF-0123456789abcdef-32x16-0-0-16x8-{span}.png"
            with self.subTest(mode=mode):
                self.assertTrue(gb.texture_key(key))
                self.assertTrue(gb.texture_key("detail-" + key.replace(span, "P0-0")))
                self.assertIsNone(gb.texture_key("detail-" + key))
                patch_name = "detail-" + key
                path = "textures/armored-core-1.0/" + patch_name
                with self.assertRaisesRegex(gb.Problem, "P0"):
                    gb.install(archive({**files, path: png}), self.mods, AC)
                (source / patch_name).write_bytes(png)
                with self.assertRaisesRegex(gb.Problem, "P0"):
                    pack_media.build(source, self.root / "bad.zip", "textures", "armored-core-1.0",
                                     "local.patch", "Patch", "Local", "1.0.0")
                (source / patch_name).unlink()
        self.assertFalse(self.mods.exists())

    def test_detail_normalized_key_conflicts(self):
        files = self.make_media("textures")
        image = next(k for k in files if k.endswith(".png"))
        png = files.pop(image)
        full = Path(image).name
        padded = full.replace("-4-2-8x2-P0-15", "-04-02-08x02-P00-015")
        detail = "detail-" + full
        root = "textures/armored-core-1.0/"
        for alternate in (full, padded, "detail-" + padded):
            for left, right in ((detail, alternate), (alternate, detail)):
                with self.subTest(left=left, right=right), self.assertRaisesRegex(gb.Problem, "per texture key"):
                    gb.install(archive({**files, root + left: png, root + right: png}), self.mods, AC)
        self.assertFalse(self.mods.exists())
        source = self.root / "patches"
        source.mkdir()
        (source / detail).write_bytes(png)
        # Uppercase legacy names sort before the patch, lowercase ones after.
        for alternate in (full.upper(), padded, "detail-" + padded):
            (source / alternate).write_bytes(png)
            with self.subTest(name=alternate), self.assertRaisesRegex(gb.Problem, "per texture key"):
                pack_media.build(source, self.root / "bad.zip", "textures", "armored-core-1.0",
                                 "local.patch", "Patch", "Local", "1.0.0")
            (source / alternate).unlink()
        # Both legacy aliases stay installable. The same selector in the
        # other revision is independent despite its shared game serial.
        second = "textures/armored-core-1.1/" + detail
        pack = {**files, image: png, root + padded: png, second: png}
        gb.install(archive(pack), self.mods, AC)
        for name in (image, root + padded, second):
            self.assertEqual((self.mods / "local.test-textures" / name).read_bytes(), png)

    def test_bad_movie_map(self):
        movies = self.make_media()
        for key, value in (("armored-core-1.0", "../123.mp4"), ("armored-core-1.0", "1000.mp4"),
                           ("project-phantasma", "123.mp4"), ("unknown", "123.mp4")):
            bad = json.dumps({"format": 1, "movies": {key: {"123": value, "124": "124.webm"}}})
            with self.assertRaises(gb.Problem):
                gb.install(archive({**movies, "fmv.json": bad}), self.mods, AC)
        for bad in ({"fmv/999.mp4": b"junk"}, {"fmv/123.mp4": b"junk"},
                    {"fmv/124.webm": b"junk"}, {"fmv.json": b"x" * 65537}, {"fmv.ini": b""}):
            with self.assertRaises(gb.Problem):
                gb.install(archive({**movies, **bad}), self.mods, AC)
        self.assertFalse(any(self.mods.glob("*")))
        self.assertFalse(any(self.mods.parent.glob(".import-*")))

    def test_bad_texture(self):
        pack = self.make_media("textures")
        image = next(name for name in pack if name.endswith(".png"))
        for extra in ({image: b"junk"}, {"textures/armored-core-1.0/other.png": pack[image]},
                      {image.replace("armored-core-1.0", "master-of-arena"): pack[image]},
                      {"textures/armored-core-1.0/config.yaml": b""}):
            with self.assertRaises(gb.Problem):
                gb.install(archive({**pack, **extra}), self.mods, AC)
        self.assertFalse(any(self.mods.glob("*")))
        self.assertFalse(any(self.mods.parent.glob(".import-*")))

    def test_media_limits(self):
        movies = self.make_media()
        for limit in ("MEDIA_FILES", "MEDIA_EXPANDED"):
            with patch.object(gb, limit, 1), self.assertRaises(gb.Problem):
                gb.install(archive(movies), self.mods, AC)
        with self.assertRaises(gb.Problem):
            gb.install(archive({**contents(), "123.mp4": movies["fmv/123.mp4"]}), self.mods, AC)


class StoreTests(unittest.TestCase):
    def setUp(self):
        self.data = archive()
        self.file = {"_idRow": 29, "_sFile": "hangar-100.zip", "_nFilesize": len(self.data),
                     "_sMd5Checksum": hashlib.md5(self.data, usedforsecurity=False).hexdigest(),
                     "_sAnalysisResult": "ok", "_sAvState": "done", "_sAvResult": "clean"}
        self.mod = {"_idRow": 28, "_aGame": {"_idRow": gb.GAME}, "_aFiles": [self.file]}

    def test_store_whitelist(self):
        gb.check_url("https://filecache20.gamebanana.com/mods/a.zip")
        for url in ("http://gamebanana.com/mods/1", "https://example.org",
                    "https://gamebanana.com.example.org", "https://user@gamebanana.com",
                    "https://gamebanana.com:444/a"):
            with self.assertRaises(gb.Problem):
                gb.check_url(url)

    def test_public_catalog_only(self):
        records = [{**self.mod, "_sName": "one\ttwo\nfile\t3"},
                   {**self.mod, "_bIsPrivate": True}, {**self.mod, "_bIsWithheld": True},
                   {**self.mod, "_aGame": {"_idRow": 1}}]
        out = io.StringIO()
        with patch.object(gb, "query", return_value={"_aRecords": records, "_aMetadata": {"_bIsComplete": False}}):
            with contextlib.redirect_stdout(out):
                gb.catalog(1)
        self.assertEqual(out.getvalue().splitlines(), ["mod\t28\tone two file 3\tUnknown\t-", "more\t2"])

    def test_public_ratings_are_warnings_not_visibility_flags(self):
        index = dict(self.mod, _sName="Movie", _bHasContentRatings=True)
        blocked = [dict(index, **{key: True}) for key in
                   ("_bIsPrivate", "_bIsTrashed", "_bIsWithheld", "_bIsObsolete")]
        blocked.extend([dict(index, _sInitialVisibility="hide"),
                        dict(index, _aGame={"_idRow": 1})])
        entries = [index, *blocked, dict(self.mod, _idRow=30, _sName="Clock")]
        out = io.StringIO()
        with patch.object(gb, "query", return_value={"_aRecords": entries}) as query:
            with contextlib.redirect_stdout(out):
                gb.catalog(1)
            query.assert_called_once()
        self.assertEqual(out.getvalue().splitlines(), [
            "mod\t28\t[Content warning] Movie\tUnknown\t-",
            "mod\t30\tClock\tUnknown\t-"])

    def test_rated_files_keep_warning_and_scan_checks(self):
        profile = dict(self.mod, _aContentRatings={"ps": "Flashing Lights & Patterns",
                                                  "other": "Other\nnotice"})
        file = self.file
        for state, expected in (("pending", "Waiting for scan"), ("done", "ready")):
            profile["_aFiles"] = [dict(file, _sAvState=state)]
            out = io.StringIO()
            with patch.object(gb, "query", return_value=profile) as query:
                with contextlib.redirect_stdout(out):
                    gb.choices(28)
                query.assert_called_once_with("28/ProfilePage")
            self.assertEqual(out.getvalue().splitlines(), [
                "rating\tFlashing Lights & Patterns, Other notice",
                f"file\t29\thangar-100.zip\t-\t{expected}"])
        with patch.object(gb, "query", return_value=dict(profile, _bIsPrivate=True)):
            with self.assertRaises(gb.Problem):
                gb.choices(28)

    def test_no_download_without_current_scan(self):
        for update in ({"_sAvState": "pending"}, {"_sAvResult": "unknown"}, {"_bIsArchived": True},
                       {"_sAnalysisResult": "unsafe"}, {"_sFile": "run.exe"}, {"_idRow": 37},
                       {"_nFilesize": gb.ARCHIVE_LIMIT + 1}, {"_sMd5Checksum": None}):
            mod = {**self.mod, "_aFiles": [{**self.file, **update}]}
            with patch.object(gb, "query", return_value=mod), patch.object(gb, "fetch") as fetch:
                with self.assertRaises(gb.Problem):
                    gb.download(28, 29, io.BytesIO())
                fetch.assert_not_called()

    def test_one_fresh_download_for_a_timed_out_mirror(self):
        for error in (TimeoutError(), gb.urllib.error.URLError(TimeoutError()),
                      gb.urllib.error.HTTPError("https://gamebanana.com", 408, "Timeout", {}, None)):
            with patch.object(gb, "query", return_value=self.mod) as profile, \
                 patch.object(gb, "fetch", side_effect=[error, self.file["_sMd5Checksum"]]) as fetch:
                gb.download(28, 29, io.BytesIO())
                self.assertEqual(profile.call_count, 2)
                self.assertEqual(fetch.call_count, 2)
        with patch.object(gb, "query", return_value=self.mod), patch.object(gb, "fetch", side_effect=TimeoutError) as fetch:
            with self.assertRaises(TimeoutError):
                gb.download(28, 29, io.BytesIO())
            self.assertEqual(fetch.call_count, 2)

    def test_timeout_rechecks_listing_and_preserves_scan_gate(self):
        pending = dict(self.mod, _aFiles=[dict(self.file, _sAvState="pending")])
        with patch.object(gb, "query", side_effect=[self.mod, pending]), patch.object(gb, "fetch", side_effect=TimeoutError) as fetch:
            with self.assertRaisesRegex(gb.Problem, "Waiting for scan"):
                gb.download(28, 29, io.BytesIO())
            fetch.assert_called_once()

    def test_denied_download_never_retries(self):
        denied = gb.urllib.error.HTTPError("https://gamebanana.com", 403, "Forbidden", {}, None)
        with patch.object(gb, "query", return_value=self.mod), patch.object(gb, "fetch", side_effect=denied) as fetch:
            with self.assertRaises(gb.urllib.error.HTTPError):
                gb.download(28, 29, io.BytesIO())
            fetch.assert_called_once()

    def test_slow_download_resume_progress_and_range_validation(self):
        class Response(io.BytesIO):
            status = 200

            def geturl(self):
                return "https://filecache1.gamebanana.com/pack.zip"

        class Partial(Response):
            def read1(self, n):
                if self.tell():
                    raise TimeoutError
                return super().read1(12)

        with patch.object(gb, "query", return_value=self.mod), patch.object(gb.urllib.request, "build_opener") as build:
            opener = build.return_value
            total = len(self.data)
            correct = f"bytes 12-{total-1}/{total}"
            for status, value, rest in [(200, correct, self.data), (206, correct + "0", self.data[12:]),
                                        (206, correct, bytes(total-12)), (206, correct, self.data[12:])]:
                part = Response(rest)
                part.status = status
                part.headers = {"Content-Range": value}
                opener.open.side_effect = [Partial(self.data), part]
                out = io.StringIO()
                with contextlib.redirect_stdout(out):
                    if status != 206 or value != correct or rest != self.data[12:]:
                        with self.assertRaises(gb.Problem):
                            gb.download(28, 29, io.BytesIO(), True)
                    else:
                        self.assertEqual(gb.download(28, 29, io.BytesIO(), True).read(), self.data)
                        self.assertIn("progress\tDownloading 100%", out.getvalue())
                        self.assertIn("progress\tReconnecting", out.getvalue())
                self.assertEqual(opener.open.call_args.args[0].get_header("Range"), "bytes=12-")

    def test_multiple_timeouts_resume_only_the_remaining_bytes(self):
        class Piece(io.BytesIO):
            def __init__(self, start, data, last=False):
                super().__init__(data[start:] if last else data[start:start + 12])
                self.status = 206 if start else 200
                self.headers = {"Content-Range": f"bytes {start}-{len(data)-1}/{len(data)}"}
                self.last = last

            def geturl(self):
                return "https://gamebanana.com/dl/29"

            def read1(self, n):
                if self.tell() and not self.last:
                    raise TimeoutError
                return super().read1(n)

        with patch.object(gb, "query", return_value=self.mod) as query, patch.object(gb.urllib.request, "build_opener") as build:
            calls = build.return_value.open
            calls.side_effect = [Piece(0, self.data), Piece(12, self.data), Piece(24, self.data, True)]
            self.assertEqual(gb.download(28, 29, io.BytesIO()).read(), self.data)
            self.assertEqual(query.call_count, 3)
            self.assertEqual([c.args[0].get_header("Range") for c in calls.call_args_list],
                             [None, "bytes=12-", "bytes=24-"])

    def test_slow_mirror_does_not_retry_forever(self):
        def stall(url, size, output, progress):
            output.write(b"x")
            raise TimeoutError
        with patch.object(gb, "query", return_value=self.mod), patch.object(gb, "fetch", side_effect=stall) as fetch:
            with self.assertRaises(TimeoutError):
                gb.download(28, 29, io.BytesIO())
            self.assertEqual(fetch.call_count, 9)

    def test_retry_does_not_accept_a_changed_archive(self):
        changed = dict(self.mod, _aFiles=[dict(self.file, _nFilesize=len(self.data) + 3)])
        with patch.object(gb, "query", side_effect=[self.mod, changed]), patch.object(gb, "fetch", side_effect=TimeoutError) as fetch:
            with self.assertRaisesRegex(gb.Problem, "file changed"):
                gb.download(28, 29, io.BytesIO())
            fetch.assert_called_once()

    def test_check_integrity(self):
        class Response(io.BytesIO):
            status = 200

            def geturl(self):
                return "https://gamebanana.com/dl/29"

        with patch.object(gb, "query", return_value=self.mod), patch.object(gb.urllib.request, "build_opener") as build:
            opener = build.return_value
            opener.open.return_value = Response(self.data)
            self.assertEqual(gb.download(28, 29, io.BytesIO()).read(), self.data)
            for invalid in (bytes(len(self.data)), self.data[:-1], self.data + b"x"):
                opener.open.return_value = Response(invalid)
                with self.assertRaises(gb.Problem):
                    gb.download(28, 29, io.BytesIO())


if __name__ == "__main__":
    unittest.main()
