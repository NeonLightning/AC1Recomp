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

    def test_no_download_without_current_scan(self):
        for update in ({"_sAvState": "pending"}, {"_sAvResult": "unknown"}, {"_bIsArchived": True},
                       {"_sAnalysisResult": "unsafe"}, {"_sFile": "run.exe"}, {"_idRow": 37},
                       {"_nFilesize": gb.ARCHIVE_LIMIT + 1}, {"_sMd5Checksum": None}):
            mod = {**self.mod, "_aFiles": [{**self.file, **update}]}
            with patch.object(gb, "query", return_value=mod), patch.object(gb, "fetch") as fetch:
                with self.assertRaises(gb.Problem):
                    gb.download(28, 29, io.BytesIO())
                fetch.assert_not_called()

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
