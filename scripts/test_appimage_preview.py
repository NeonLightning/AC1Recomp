"""Synthetic local preview folder cases. Never launch the editor or a game."""
import os
from pathlib import Path
import shutil
import sys
import tempfile
import unittest
from unittest import mock

if sys.platform.startswith('linux'):
    sys.path.insert(0, str(Path(__file__).resolve().parent / 'appimage'))
    import preview_project as preview


@unittest.skipUnless(sys.platform.startswith('linux'), 'Linux AppImage')
class PreviewSlot(unittest.TestCase):
    A = '0.4.0-1234567890abcdef-1234567890abcdef'
    B = '0.4.0-fedcba0987654321-1234567890abcdef'

    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix='preview folder ')
        self.addCleanup(tmp.cleanup)
        self.home = Path(tmp.name).resolve()
        self.root = self.home / 'config with spaces' / 'ACRecomp'
        self.payload = self.home / 'read only' / 'project'
        self.slot = self.root / 'project-preview'
        for game in preview.GAMES:
            (self.payload / 'runtime/games' / game).mkdir(parents=True)
        (self.payload / 'runtime/CMakeLists.txt').write_text('fixture')
        (self.payload / 'runtime/setup-files.json').write_text('{}')
        (self.payload / 'ArmoredCoreLauncher').write_text('fixture')
        (self.payload / 'ArmoredCoreLauncher').chmod(0o755)

    def open_then_close(self, key):
        path, lock = preview.acquire(self.root, self.payload, key)
        os.close(lock)
        return path

    def test_one_clean_folder_and_user_files(self):
        old = self.root / 'project-0.4.0-0123012301230123'
        old.mkdir(parents=True)
        (old / 'unrelated').write_text('stable')
        path = self.open_then_close(self.A)
        for filename in ('runtime/build-release/AC1', 'runtime/games/project-phantasma/generated/f.c',
                         'runtime/cache/temporary', 'runtime/settings.toml', 'runtime/games/armored-core/disc/SCUS_941.82'):
            f = path / filename
            f.parent.mkdir(parents=True, exist_ok=True)
            f.write_text('clear me')
        keep = ['saves/card1.mcd', 'saves/slot0.pst', 'runtime/undub/patch.acu',
                'replacements/project-phantasma/textures/test', 'replacements/master-of-arena/dump/test', 'mods/installed/test',
                'runtime/games/armored-core/disc/game.cue', 'runtime/games/armored-core/disc/two tracks/Track 02.BIN']
        for name in keep:
            f = path / name
            f.parent.mkdir(parents=True, exist_ok=True)
            f.write_text(name)
        self.assertEqual(path, self.open_then_close(self.A))
        self.assertTrue((path / 'runtime/build-release/AC1').is_file())
        self.assertEqual(path, self.open_then_close(self.B))
        self.assertFalse((path / 'runtime/build-release').exists())
        self.assertFalse((path / 'runtime/cache/temporary').exists())
        self.assertFalse((path / 'runtime/settings.toml').exists())
        self.assertFalse((path / 'runtime/games/project-phantasma/generated').exists())
        self.assertFalse((path / 'runtime/games/armored-core/disc/SCUS_941.82').exists())
        for name in keep:
            self.assertEqual((path / name).read_text(), name)
        self.assertEqual((old / 'unrelated').read_text(), 'stable')
        self.assertEqual(set(x.name for x in self.slot.iterdir()), {'.owner', 'source'})
        self.assertEqual((path / 'saves').resolve(), self.root / 'preview-data/saves')

    def test_live_lock_allows_same_build_only(self):
        path, lock = preview.acquire(self.root, self.payload, self.A)
        try:
            self.assertEqual(path, self.open_then_close(self.A))
            with self.assertRaisesRegex(RuntimeError, 'Close the running'):
                self.open_then_close(self.B)
            self.assertEqual(preview.identity(path), self.A)
        finally:
            os.close(lock)
        self.assertEqual(path, self.open_then_close(self.B))

    def test_bad_slot_is_never_adopted(self):
        self.slot.mkdir(parents=True)
        f = self.slot / 'do not touch'
        f.write_bytes(b'owned')
        with self.assertRaises((OSError, RuntimeError)):
            self.open_then_close(self.A)
        self.assertEqual(f.read_bytes(), b'owned')

    def test_keeps_real_save_folder_if_link_was_replaced(self):
        path = self.open_then_close(self.A)
        (path / 'saves').unlink()
        (path / 'saves').mkdir()
        card = path / 'saves/card1.mcd'
        card.write_bytes(b'protected')
        with self.assertRaises(RuntimeError):
            self.open_then_close(self.B)
        self.assertEqual(card.read_bytes(), b'protected')
        self.assertEqual(preview.identity(path), self.A)

    def test_foreign_link_never_followed(self):
        path = self.open_then_close(self.A)
        outside = self.home / 'user'
        outside.mkdir()
        (outside / 'keep').write_text('mine')
        (path / 'runtime/cache/link').symlink_to(outside, target_is_directory=True)
        self.open_then_close(self.B)
        self.assertEqual((outside / 'keep').read_text(), 'mine')
        (self.slot / 'incoming').symlink_to(outside, target_is_directory=True)
        with self.assertRaises(RuntimeError):
            self.open_then_close(self.A)
        self.assertEqual((outside / 'keep').read_text(), 'mine')

    def test_interrupted_copy_keeps_working_install(self):
        path = self.open_then_close(self.A)
        (path / 'proof').write_text('keep')
        with mock.patch.object(shutil, 'copytree', side_effect=OSError('disk full')):
            with self.assertRaises(OSError):
                self.open_then_close(self.B)
        self.assertEqual((path / 'proof').read_text(), 'keep')
        self.assertFalse((self.slot / 'incoming').exists())
        self.assertEqual(preview.identity(path), self.A)
        self.open_then_close(self.B)

    def test_interrupted_rename_recovers(self):
        path = self.open_then_close(self.A)
        (path / 'saves/x').write_text('a')
        path.rename(self.slot / 'retired')
        self.assertEqual(path, self.open_then_close(self.B))
        self.assertEqual((path / 'saves/x').read_text(), 'a')
        self.assertFalse((self.slot / 'retired').exists())

    def test_managed_mode_refuses_slot(self):
        with mock.patch.dict(os.environ, {'RECOMPLAUNCHER_DATA': str(self.home / 'managed')}):
            with self.assertRaises(RuntimeError):
                preview.main([str(self.root), str(self.payload), self.A, 'libs'])
        self.assertFalse(self.root.exists())


if __name__ == '__main__':
    unittest.main()
