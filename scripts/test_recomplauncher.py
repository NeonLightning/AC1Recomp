"""Offline checks for the packaged RecompLauncher profile and adapter."""
import json
import os
from pathlib import Path
import sys
import tempfile
import tomllib
import unittest
from unittest.mock import patch

import recomplauncher as adapter

ROOT = Path(__file__).resolve().parents[1]
PROFILE = json.loads((ROOT / 'recomplauncher.json').read_text())


class ManagedLaunch(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name).resolve()
        self.data = self.root / 'recompdata'
        (self.root / 'setup-files.json').write_text('{}')
        self.version = adapter.digest(self.root / 'setup-files.json')
        self.enterContext(patch.object(adapter, 'INSTALL', self.root))
        self.enterContext(patch.dict(os.environ, RECOMPLAUNCHER_DATA=str(self.data)))

    def play(self, *args):
        with patch.object(sys, 'argv', ['adapter', *args]), patch.object(
            adapter.subprocess, 'call', return_value=0
        ) as child:
            result = adapter.main()
            return result, child.call_args

    def test_pack(self):
        self.assertEqual(PROFILE['saves'], ['{data}/saves'])
        self.assertEqual(PROFILE['prepare']['done'], ['{data}/games/prepared.json'])
        self.assertTrue(PROFILE['prepare']['keeps_copy'])
        inputs = {row['id']: row for row in PROFILE['inputs']}
        self.assertEqual(len(inputs), 4)
        ready = {}
        for game in PROFILE['games']:
            title = game['args'][0].split('=')[1]
            base, keys = adapter.TITLES[title]
            self.assertEqual(list(keys), game['inputs'])
            cfg = Path('games', title, 'game.toml')
            content = (ROOT / cfg).read_bytes()
            meta = tomllib.loads(content.decode())
            discs = meta['game'].get('discs') or [meta['game']['disc']]
            self.assertEqual(len(discs), len(keys))
            dest = self.data / cfg
            dest.parent.mkdir(parents=True)
            dest.write_bytes(content)
            dest.with_name('prepared.json').write_text(self.version)
            (self.data / (base + adapter.EXT)).touch()
            ready[title] = self.version
            (self.data / 'games/prepared.json').write_text(json.dumps(ready))
            for slot, (key, disc) in enumerate(zip(keys, discs), 1):
                row = inputs[key]
                self.assertIn('--' + key + '={input:' + key + '}', PROFILE['prepare']['args'])
                prep = meta['prepare_disc']
                if key == 'ac1':
                    self.assertEqual(row['check']['iso9660'], 'SYSTEM.CNF')
                    self.assertEqual({s.replace('-', '') for s in row['check']['ids']},
                                     {s.replace('_', '').replace('.', '') for s in prep['known_boot_exes']})
                else:
                    self.assertEqual(row['check']['ids'][0].replace('-', ''),
                                     row['check']['iso9660'].replace('_', '').replace('.', ''))
                self.assertIn('iso', row['formats'][0]['extensions'])
                self.assertEqual(len(row['dumps']), 3 if key == 'ac1' else 2)
                hashes = adapter.disc_hashes(prep, slot)
                self.assertEqual(len(hashes), len(row['dumps']))
                for sha, dump in zip(hashes, row['dumps']):
                    idx = prep['known_sha1'].index(sha)
                    self.assertEqual(dump['crc32'], prep['known_crc32'][idx])
                    self.assertEqual(dump['size'], prep['known_sizes'][idx])
                    if len(keys) == 2:
                        self.assertNotIn(sha, adapter.disc_hashes(prep, 3 - slot))
                path = self.data / disc
                path.parent.mkdir(exist_ok=True)
                path.touch()
                path.with_suffix('.bin').touch()
                result, call = self.play(*game['args'], '--disc=' + str(slot))
                self.assertEqual(result, 0)
                self.assertIn(path, call.args[0])
                self.assertIn(self.data / 'saves', call.args[0])
                self.assertIn('--no-launcher', call.args[0])
        self.assertEqual(set(ready), set(adapter.TITLES))

    def test_settings(self):
        # A managed choice must parse as a TOML literal or be accepted by
        # the adapter without a disc. Exit 20 means setup is still needed.
        with patch('sys.stderr'):
            for setting in PROFILE['settings']:
                for choice in setting.get('choices', []):
                    if 'args' in choice:
                        result, call = self.play('--title=armored-core', *choice['args'])
                        self.assertEqual(result, 20)
                        self.assertIsNone(call)
                    else:
                        for key, value in choice['set'].items():
                            tomllib.loads(f'{key} = {value}')

    def test_wrong_input(self):
        for row in PROFILE['inputs']:
            key = row['id']
            self.assertTrue(str(adapter.WrongDisc(key)).startswith(f'wrong-input {key} '))


if __name__ == '__main__':
    unittest.main()
