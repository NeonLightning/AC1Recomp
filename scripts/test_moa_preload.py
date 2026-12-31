"""Check both Master layouts and the focused setup without any game files."""
import hashlib
import io
import json
from pathlib import Path
import tomllib
import unittest
from unittest.mock import Mock, patch

import moa_compiler as moa
import precompile_cache as cache


def regions(plan):
    return {**dict(zip(plan["targets"], plan["regions"], strict=True)), **plan["intro"]}


def offsets_hash(plan):
    # Numeric position, length and region digest from the independent per-disc
    # audits. Keys and region digests are identical on both discs.
    offsets = {key: row[2:5] for key, row in regions(plan).items()}
    return hashlib.sha256(json.dumps(offsets, sort_keys=True, separators=(",", ":")).encode()).hexdigest()


class MasterSetup(unittest.TestCase):
    def test_relocated_metadata(self):
        stock = moa.read_plan()
        undub = moa.undub_plan(stock)
        self.assertEqual(offsets_hash(stock), "e8453b7381298ed83ebdcf2aa4dff2832cf331af6f136d211dce09cc8f90bedf")
        self.assertEqual(offsets_hash(undub), "8f789943d2eaa1dc8d2075b7157204021be88edb3ba36a4bec938ae4740fd0b9")
        self.assertEqual((stock["archive"][1], undub["archive"][1]), moa.UNDUB_EXTENTS[-1])
        self.assertEqual(stock, moa.read_plan())
        original, moved = regions(stock), regions(undub)
        self.assertEqual(len(original), 98)
        self.assertEqual(sum(original[k][2] != moved[k][2] for k in original), 97)
        for key, row in original.items():
            other = moved[key]
            self.assertEqual(row[:2] + row[3:], other[:2] + other[3:])
            self.assertLessEqual(other[2] + other[3], undub["archive"][1] * 2048)
        for section, expected in (("missions", moa.MISSION_HASH), ("focused", moa.FOCUS_HASH)):
            self.assertEqual(undub[section], stock[section])
            self.assertEqual(hashlib.sha256(cache.mission_table(undub[section])).hexdigest(), expected)

    def test_reject_crossing_extents(self):
        for offset, size in ((0, 4), (372 * 2048 - 4, 8), (559 * 2048, 2048),
                             (8650 * 2048 - 4, 8), (8650 * 2048, 4)):
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                moa.undub_plan({"regions": [[0, 0, offset, size]], "intro": {}})

    def test_verified_disc_one_only(self):
        config = Path(__file__).resolve().parents[1] / "games/master-of-arena/game.toml"
        prep = tomllib.loads(config.read_text(encoding="utf-8"))["prepare_disc"]
        rows = zip(prep["known_disc_numbers"], prep["known_sizes"], prep["known_sha1"], strict=True)
        for disc, size, digest in rows:
            image = Mock()
            image.stat.return_value.st_size = size
            image.open.return_value = io.BytesIO()
            with self.subTest(disc=disc, size=size), patch.object(hashlib, "file_digest") as file_hash, \
                    patch.object(moa, "read_archive", return_value=b"") as reader:
                file_hash.return_value.hexdigest.return_value = digest
                result = moa.select(image, "combat", None, True)
                if disc == 2:
                    self.assertIsNone(result)
                    reader.assert_not_called()
                    continue
                plan, targets, _ = result
                undub = size == moa.UNDUB_SIZE
                self.assertEqual(plan["archive"], moa.UNDUB_ARCHIVE if undub else moa.ARCHIVE)
                reader.assert_called_once_with(image.open.return_value, undub)
                self.assertEqual(len(targets), 8)
                self.assertEqual(len(plan["intro"]), 7)
                self.assertEqual(len(plan["missions"]), 33)
                self.assertTrue(all(len(keys) == 4 for keys in plan["focused"].values()))

    def test_setup_and_live_modes(self):
        # Exercise the shared planner without reading media or invoking a compiler.
        for size, digest in ((moa.IMAGE_SIZE, moa.IMAGE_SHA1), (moa.UNDUB_SIZE, moa.UNDUB_SHA1)):
            image = Mock()
            image.stat.return_value.st_size = size
            image.open.side_effect = lambda mode: io.BytesIO()
            plan = moa.read_plan()
            if size == moa.UNDUB_SIZE:
                plan = moa.undub_plan(plan)
            by_digest = {row[4]: key for key, row in regions(plan).items()}

            def collect(row, archive, *, primary=None, emit=True):
                key = by_digest[row[4]]
                self.assertEqual(row, regions(plan)[key])
                if primary is not None:
                    self.assertEqual(primary, key)
                return key if emit else None

            cases = (("quick", None, False, 0), ("load", None, False, 0),
                     ("combat", None, False, 0), ("combat", None, True, 15),
                     ("full", None, False, 98), ("combat", 0, False, 4),
                     ("combat", 20, False, 4), ("combat", 21, False, 4),
                     ("combat", 32, False, 4), ("load", 32, False, 9))
            for mode, request, setup, expected in cases:
                with self.subTest(size=size, mode=mode, request=request, setup=setup), \
                        patch.object(hashlib, "file_digest") as file_hash, \
                        patch.object(moa, "read_archive", return_value=b"") as reader, \
                        patch.object(cache, "from_region", collect), \
                        patch.object(cache, "primary_key", lambda key: key):
                    file_hash.return_value.hexdigest.return_value = digest
                    groups, targets, missions = cache.combat_plan_inputs(moa, image, mode, request, setup)
                    self.assertEqual(reader.call_count, int(bool(expected)))
                    self.assertEqual(len(targets), expected)
                    self.assertEqual(sorted(key for group in groups for key in group if key), sorted(targets))
                    self.assertEqual(missions, plan["missions"])
                    if request is not None:
                        section = "focused" if mode == "combat" else "missions"
                        self.assertEqual(targets, plan[section][str(request)])
                    elif expected:
                        self.assertEqual(groups[-1], list(plan["intro"]))

    def test_bad_image_and_bad_archive_rejected(self):
        image = Mock()
        image.stat.return_value.st_size = moa.UNDUB_SIZE
        image.open.return_value = io.BytesIO(b"wrong")
        with patch.object(moa, "read_archive") as reader:
            self.assertIsNone(moa.select(image, "full", None, False))
            reader.assert_not_called()
        for undub in (False, True):
            with self.subTest(undub=undub), self.assertRaises(ValueError):
                moa.read_archive(io.BytesIO(), undub)

    def test_archive_verification(self):
        sector = bytearray(2352)
        sector[:12] = b"\0" + b"\xff" * 10 + b"\0"
        sector[15] = 2
        data = sector[24:2072]
        digest = hashlib.sha256(data).hexdigest()
        with patch.object(moa, "UNDUB_ARCHIVE", [1, 1, digest]):
            self.assertEqual(moa.read_archive(io.BytesIO(bytes(2352) + sector), True), data)
            sector[24] ^= 1
            with self.assertRaisesRegex(ValueError, "archive"):
                moa.read_archive(io.BytesIO(bytes(2352) + sector), True)


if __name__ == "__main__":
    unittest.main()
