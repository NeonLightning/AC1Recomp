"""Run with python3 scripts/test_link_network.py on Linux. No discs required."""
import socket
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch
import tomllib
from link_local import bind_cards, card_session, stage
from concurrent.futures import ThreadPoolExecutor
import unittest

from link_network import bridge, handshake, HELLO, main


class RunningGame:
    def poll(self):
        return None


class NetworkTest(unittest.TestCase):
    @patch('link_network.report')
    @patch('urllib.request.urlopen')
    def test_local_address_needs_no_service(self, request, report):
        with patch('sys.argv', ['helper', 'addresses']), \
             patch('subprocess.check_output', return_value=b'[]') as local, \
             patch('socket.socket', side_effect=OSError):
            main()
        request.assert_not_called()
        local.assert_called_once()
        self.assertEqual(local.call_args.args[0][0], 'ip')
        report.assert_called_once_with('LAN', 'Unavailable')

    @patch('link_network.report')
    @patch('urllib.request.urlopen')
    def test_wan_requested_separately(self, request, report):
        with patch('sys.argv', ['helper', 'wan']):
            request.return_value.__enter__.return_value.read.return_value = b'1.2.3.4'
            main()
            request.assert_called_once_with('https://api.ipify.org', timeout=5)
            self.assertEqual(str(report.call_args.args[1]), '1.2.3.4')
            request.side_effect = OSError
            main()
            report.assert_called_with('WAN', 'Unavailable')

    @patch.dict('os.environ', {'AC1_BUILD_DIR': ''})
    def test_packaged_game(self):
        with TemporaryDirectory() as root:
            build = Path(root)
            folder = build / 'link/host'
            disc = build / 'disc.cue'
            (build / 'setup-files.json').write_text('{}')
            (build / 'AC1').write_text('setup')
            with self.assertRaisesRegex(RuntimeError, 'Generate & rebuild'):
                stage(build, folder, disc)
            for name in ('assets', 'bios', 'features/bundled', 'build-release/psxrecomp_codegen_include',
                         'games/armored-core'):
                (build / name).mkdir(parents=True)
            for file in ('game.toml', 'game_options.toml'):
                (build / 'games/armored-core' / file).touch()
            for name in ('AC1', 'AC1.execution.json'):
                (build / 'build-release' / name).write_text('rebuilt')
            stage(build, folder, disc)
            self.assertTrue((folder / 'psxrecomp_codegen_include').is_dir())
            self.assertEqual((folder / 'AC1').read_text(), 'rebuilt')
            self.assertEqual((folder / 'AC1.execution.json').read_text(), 'rebuilt')
            self.assertEqual((build / 'AC1').read_text(), 'setup')

    @patch.dict('os.environ', {'AC1_BUILD_DIR': ''})
    def test_main_cards_and_second_local_player(self):
        with TemporaryDirectory() as temp:
            root = Path(temp)
            (root / 'setup-files.json').write_text('{}')
            config = root / 'games/armored-core/settings.toml'
            config.parent.mkdir(parents=True)
            config.write_text('[memcard]\ndir = "../my saves"\ncard1 = "../custom.mcd"\nenable2 = false\n')
            (root / 'custom.mcd').write_bytes(b'main')
            role = root / 'link/client'
            (role / 'games/armored-core').mkdir(parents=True)
            old = role / 'saves/card1.mcd'
            old.parent.mkdir()
            old.write_bytes(b'old role save')
            for file in (role / 'settings.toml', role / 'games/armored-core/settings.toml'):
                file.write_text('[memcard]\ndir = "saves"\n[video]\nwindow_width = 640\n')
            with card_session(root) as cards:
                self.assertEqual(bind_cards(role, cards), root / 'my saves')
                cfg = tomllib.loads((role / 'settings.toml').read_text())
                self.assertEqual(cfg['video']['window_width'], 640)
                self.assertFalse(cfg['memcard']['enable2'])
                Path(cfg['memcard']['card1']).write_bytes(b'updated')
                self.assertEqual((root / 'custom.mcd').read_bytes(), b'updated')
                copy = bind_cards(role, cards, second=True)
                self.assertEqual((copy / 'card1.mcd').read_bytes(), b'updated')
                (copy / 'card1.mcd').write_bytes(b'player two')
                self.assertEqual((root / 'custom.mcd').read_bytes(), b'updated')
                self.assertEqual(old.read_bytes(), b'old role save')
                self.assertNotIn('card1', tomllib.loads((role / 'settings.toml').read_text())['memcard'])

    def test_fragmentation_and_ready_signal(self):
        peer, network = socket.socketpair()
        local, game = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        with ThreadPoolExecutor(1) as pool, peer, network, local, game:
            task = pool.submit(bridge, network, local, RunningGame())
            game.settimeout(1)
            peer.settimeout(1)
            peer.sendall(b'\x01\x20\x02')
            self.assertEqual(game.recv(2), b'\x01\x20')
            peer.sendall(b'\x52\x02\x43\x01\x00')
            game.settimeout(.1)
            with self.assertRaises(TimeoutError):
                game.recv(2)
            game.settimeout(1)
            game.sendall(b'\x01\x20')
            self.assertEqual(peer.recv(2), b'\x01\x20')
            self.assertEqual([game.recv(2) for _ in range(3)],
                             [b'\x02\x52', b'\x02\x43', b'\x01\x00'])
            peer.shutdown(socket.SHUT_WR)
            self.assertEqual(task.result(2), 'Peer disconnected.')

    def test_reject_incompatible_peer(self):
        with socket.socket() as listener:
            listener.bind(('127.0.0.1', 0))
            listener.listen(1)
            with socket.create_connection(listener.getsockname(), 2) as client:
                conn, _ = listener.accept()
                with conn:
                    client.sendall(b'bad')
                    with self.assertRaises(ConnectionError):
                        handshake(conn)
                    self.assertEqual(client.recv(len(HELLO)), HELLO)


if __name__ == '__main__':
    unittest.main()
