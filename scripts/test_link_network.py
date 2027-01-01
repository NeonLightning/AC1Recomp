"""Run with python3 scripts/test_link_network.py on Linux. No discs required."""
import io
import json
import socket
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import MagicMock, patch
import tomllib
import link_local
from link_local import AC1, MOA, bind_cards, card_session, stage
from concurrent.futures import ThreadPoolExecutor
import unittest

from link_network import bridge, connect, handshake, HELLO, main



PP = 'project-phantasma'
# Independent expected names. Mismatched titles must never share a cable.
TITLES = {
    AC1: ('AC1', 'AC1_BUILD_DIR', 'SCUS-94182', b'AC1/SIO1/1\n'),
    PP: ('ArmoredCoreProjectPhantasma', 'ACPP_BUILD_DIR', 'SLUS-00670', b'ACP/SIO1/1\n'),
    MOA: ('ArmoredCoreMasterOfArena', 'ACMOA_BUILD_DIR', 'SLUS-01030', b'ACM/SIO1/1\n'),
}


class LinkTitlesTest(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.build = self.root / 'runtime'
        self.generated = self.build / 'build-release'
        self.generated.mkdir(parents=True)
        for name in ('assets', 'bios', 'features/bundled'):
            (self.build / name).mkdir(parents=True)
        (self.build / 'setup-files.json').write_text('{}')
        for game, (binary, _, serial, _) in TITLES.items():
            config = self.build / 'games' / game
            config.mkdir(parents=True)
            roster = [f'games/{game}/disc {i}.cue' for i in range(1, 3 if game == MOA else 2)]
            for image in roster:
                (self.build / image).touch()
            discs = 'discs = ' + json.dumps(roster) if game == MOA else 'disc = ' + json.dumps(roster[0])
            (config / 'game.toml').write_text(f'[game]\nid = "{serial}"\n{discs}\n')
            (config / 'settings.toml').write_text('[memcard]\ndir = "../../saves"\n')
            for name in ('keybinds.ini', 'input.ini'):
                (config / name).write_text(game)
            (self.generated / binary).write_text('rebuilt ' + game)
            (self.generated / (binary + '.execution.json')).write_text('receipt ' + game)
        for p in (patch('link_local.ROOT', self.root),
                  patch.dict('os.environ', {'AC1_BUILD_DIR': '', 'ACPP_BUILD_DIR': '',
                                            'ACMOA_BUILD_DIR': '', 'RECOMPLAUNCHER_DATA': '',
                                            'AC1RECOMP_BUILD_DIR': str(self.build)})):
            p.start()
            self.addCleanup(p.stop)

    def test_shared_player_and_focus_isolation(self):
        player = self.build / 'unity-player'
        player.mkdir()
        with patch.dict('os.environ', {'AC1_LINK_PLAYER': 'stale', 'AC1_LINK_FOLDER': 'stale',
                                      'PSX_LOAD_SLOT': '1', 'PSX_DEV_INPUT': '1'}):
            env = link_local.game_environment(self.build)
            self.assertNotIn('AC1_LINK_PLAYER', env)
            self.assertNotIn('AC1_LINK_FOLDER', env)
            self.assertNotIn('PSX_LOAD_SLOT', env)
            self.assertEqual(env['PSX_DEV_INPUT'], '0')
            (player / 'libAC1Frontend.so').touch()
            self.assertEqual(link_local.game_environment(self.build)['AC1_LINK_PLAYER'], str(player))
            with patch('link_local.WINDOWS', True):
                self.assertNotIn('AC1_LINK_PLAYER', link_local.game_environment(self.build))
                (player / 'AC1Frontend.dll').touch()
                self.assertEqual(link_local.game_environment(self.build)['AC1_LINK_PLAYER'], str(player))

    def test_temporary_card_root_precedes_persisted_paths(self):
        path = self.build / 'games' / MOA / 'settings.toml'
        saved = '[memcard]\ndir="main"\ncard1="old.mcd"\nenable2=false\n'
        path.write_text(saved)
        alt = self.root / 'second card folder'
        with link_local.card_session(self.build, MOA, alt) as (folder, paths, enabled, owner):
            self.assertEqual(folder, alt)
            self.assertEqual(paths, [alt / 'card1.mcd', alt / 'card2.mcd'])
            self.assertEqual(enabled, [True, False])
            self.assertTrue(owner)
            self.assertTrue((alt / '.link-cards.lock').is_file())
        self.assertEqual(path.read_text(), saved)

    def test_each_title_and_split_hello(self):
        self.assertEqual(HELLO, b'AC1/SIO1/1\n')
        for game, (_, _, _, hello) in TITLES.items():
            for other, (_, _, _, incoming) in TITLES.items():
                with self.subTest(game=game, peer=other):
                    peer = MagicMock()
                    peer.recv.side_effect = [incoming[:2], incoming[2:4], incoming[4:]]
                    if game == other:
                        handshake(peer, game)
                        self.assertEqual(peer.recv.call_args.args, (len(hello) - 4,))
                    else:
                        with self.assertRaisesRegex(ConnectionError, 'Incompatible'):
                            handshake(peer, game)
                    peer.sendall.assert_called_once_with(hello)

    def test_client_closes_wrong_peer_and_server_can_retry(self):
        first, second = MagicMock(), MagicMock()
        first.recv.return_value = HELLO
        second.recv.return_value = TITLES[MOA][3]
        with patch('socket.create_connection', return_value=first):
            with self.assertRaises(ConnectionError):
                connect('client', '127.0.0.1', 2000, PP)
        first.close.assert_called_once()
        with patch('socket.socket') as listener, patch('link_network.report'):
            listener.return_value.__enter__.return_value.accept.side_effect = [(first, None), (second, None)]
            self.assertIs(connect('host', '-', 2000, MOA), second)
        self.assertEqual(first.close.call_count, 2)
        second.sendall.assert_called_once_with(TITLES[MOA][3])

    def test_setup_host_with_receipt_is_never_playable(self):
        folder = self.root / 'role'
        for windows in (False, True):
            for game, (base, _, _, _) in TITLES.items():
                with self.subTest(windows=windows, game=game), patch('link_local.WINDOWS', windows):
                    binary = self.generated / (base + ('.exe' if windows else ''))
                    binary.write_bytes(b'a' * (1024 * 1024 - 7) + b'Cannot open runtime folder: %s\n')
                    with self.assertRaisesRegex(RuntimeError, 'Generate & rebuild'):
                        stage(self.build, folder, self.root / 'disc', game)
                    binary.write_bytes(b'This executable is the first-run setup host')
                    stage(self.build, folder, self.root / 'disc', game)
                    self.assertEqual(binary.read_bytes(), (folder / binary.name).read_bytes())
                    binary.unlink()
                    with self.assertRaises(RuntimeError):
                        stage(self.build, folder, self.root / 'disc', game)

    def test_managed_per_game_receipt_and_cross_title(self):
        (self.build / 'setup-files.json').unlink()
        title = self.build / 'games' / PP
        marker = title / 'prepared.json'
        ready = self.build / 'games/prepared.json'
        ready.write_text(json.dumps({AC1: 'new', PP: 'new'}))
        marker.write_text('old')
        for path in self.generated.iterdir():
            path.rename(self.build / path.name)
        folder = self.root / 'role'
        with self.assertRaises(RuntimeError):
            stage(self.build, folder, self.root / 'disc', PP)
        marker.write_text('new')
        with patch.dict('os.environ', {'ACPP_BUILD_DIR': 'build-release'}):
            stage(self.build, folder, self.root / 'disc', PP)
        self.assertEqual((folder / TITLES[PP][0]).read_text(), 'rebuilt ' + PP)
        self.assertIsNone(next(folder.glob('**/game_options.toml'), None))
        (title / 'game.toml').write_text('[game]\nid = "SCUS-94182"\n')
        with self.assertRaisesRegex(ValueError, 'Unexpected game'):
            stage(self.build, folder, self.root / 'disc', PP)
        with self.assertRaises(RuntimeError):
            stage(self.build, folder, self.root / 'disc', MOA)

    def test_missing_managed_receipts_and_direct_source_build(self):
        (self.build / 'setup-files.json').unlink()
        for path in self.generated.iterdir():
            path.rename(self.build / path.name)
        folder = self.root / 'role'
        with patch.dict('os.environ', {'RECOMPLAUNCHER_DATA': str(self.root)}):
            with self.assertRaises(RuntimeError):
                stage(self.build, folder, self.root / 'disc', MOA)
        stage(self.build, folder, self.root / 'disc', MOA)
        self.assertEqual((folder / TITLES[MOA][0]).read_text(), 'rebuilt ' + MOA)

    def test_saved_disc_must_belong_to_selected_game_and_slot(self):
        special = self.build / 'custom.cue'
        special.touch()
        (self.build / 'settings.toml').write_text('[disc]\npath = "custom.cue"\n')
        self.assertEqual(link_local.default_disc(self.build, PP, 1),
                         self.build / 'games' / PP / 'disc 1.cue')
        (self.build / 'games' / MOA / 'settings.toml').write_text(
            '[disc]\npath = "custom.cue"\nselected = 2\n')
        self.assertEqual(link_local.default_disc(self.build, MOA, 2), special)
        self.assertEqual(link_local.default_disc(self.build, MOA, 1),
                         self.build / 'games' / MOA / 'disc 1.cue')

    def test_build_selection_and_incomplete_receipt(self):
        folder = self.root / 'role'
        for game, (base, name, _, _) in TITLES.items():
            alternate = self.build / ('private ' + game)
            alternate.mkdir()
            (alternate / base).write_text('alternate ' + game)
            override = alternate.name if game != PP else str(alternate)
            with self.subTest(game=game), patch.dict('os.environ', {name: override}):
                with self.assertRaises(RuntimeError):
                    stage(self.build, folder, self.root / 'disc', game)
                (alternate / (base + '.execution.json')).write_text('receipt')
                stage(self.build, folder, self.root / 'disc', game)
                self.assertEqual((folder / base).read_text(), 'alternate ' + game)

    def test_moa_boot_disc_is_refreshed_without_resetting_role(self):
        folder = self.build / 'link' / MOA / 'client'
        stage(self.build, folder, self.root / 'd1.cue', MOA)
        paths = [folder / 'settings.toml', folder / 'games' / MOA / 'settings.toml']
        for path in paths:
            path.write_text('[disc]\nselected = 1\npath = "d1"\nkeep = 1\n[video]\nwindow_width = 820\n')
        image = self.root / 'D2 "custom".cue'
        stage(self.build, folder, image, MOA, 2)
        for path in paths:
            settings = tomllib.loads(path.read_text())
            self.assertEqual(settings['disc'], {'selected': 2, 'path': str(image), 'keep': 1})
            self.assertEqual(settings['video']['window_width'], 820)
        stage(self.build, folder, self.root / 'd1.cue', MOA)
        self.assertEqual(tomllib.loads(paths[0].read_text())['disc']['selected'], 1)

    def check_child(self, call, game, folder, disc, index):
        binary = TITLES[game][0]
        config = folder / 'games' / game
        self.assertEqual(call.kwargs['cwd'], folder)
        self.assertEqual(call.args[0][:-1], [folder / binary, '--no-launcher', '--game',
                                             config / 'game.toml', '--disc', disc, '--memcard-dir'])
        for path in (folder, config):
            self.assertEqual((path / 'input.ini').read_text(), game)
            self.assertEqual((path / 'keybinds.ini').read_text(), game)
            data = tomllib.loads((path / 'settings.toml').read_text())
            self.assertEqual(data['disc'], {'path': str(disc), 'selected': index})
            self.assertEqual(data['memcard']['dir'], str(call.args[0][-1]))
        self.assertNotIn('APPIMAGE', call.kwargs['env'])

    @patch('link_network.report')
    @patch('link_network.bridge', return_value='OK')
    @patch('subprocess.Popen')
    @patch('link_network.connect')
    def test_network_role_commands(self, connection, popen, bridge_mock, report):
        popen.return_value.poll.return_value = 0
        for game, role, index in [(AC1, 'host', 1), (PP, 'client', 1),
                                  (MOA, 'host', 1), (MOA, 'client', 2)]:
            config = self.build / 'games' / game
            disc = config / f'disc {index}.cue'
            address = '-' if role == 'host' else '127.0.0.1'
            argv = ['helper', role, '2100', address, str(self.root), str(disc), '--controller', 'keyboard']
            if game != AC1:
                argv += ['--game', game, '--disc-index', str(index)]
            expected = self.root / 'saves'
            if game == MOA and index == 2:
                expected = self.root / 'CLI override'
                argv += ['--memcard-dir', str(expected)]
            with self.subTest(game=game, role=role), patch('sys.argv', argv), \
                 patch.dict('os.environ', {'APPIMAGE': 'old', 'PSX_SIO1_PAD': '2'}):
                main()
                folder = self.build / 'link' / (game if game != AC1 else '') / role
                self.check_child(popen.call_args, game, folder, disc, index)
                self.assertEqual(popen.call_args.args[0][-1], expected)
                env = popen.call_args.kwargs['env']
                self.assertNotIn('PSX_SIO1_PAD', env)
                self.assertEqual(env['PSX_SIO1_DEVICE'], 'keyboard')
                connection.assert_called_with(role, address, 2100, game)
        self.assertEqual(bridge_mock.call_count, 4)

    @patch('builtins.print')
    @patch('subprocess.Popen')
    def test_local_cable_controllers_and_shared_cards(self, popen, output):
        saves = self.root / 'saves'
        saves.mkdir()
        (saves / 'card1.mcd').write_bytes(b'main')
        popen.return_value.returncode = 0
        popen.return_value.poll.return_value = 0
        for game, index in [(AC1, 1), (PP, 1), (MOA, 2)]:
            argv = ['helper', '--trace']
            if game != AC1:
                argv += ['--game', game, '--disc-index', str(index)]
            with self.subTest(game=game), patch('sys.argv', argv), \
                 patch.dict('os.environ', {'APPIMAGE': 'old', 'PSX_SIO1_DEVICE': 'keyboard'}):
                popen.reset_mock()
                self.assertEqual(link_local.main(), 0)
                self.assertEqual(popen.call_count, 2)
                disc = self.build / 'games' / game / f'disc {index}.cue'
                for player, call in enumerate(popen.call_args_list, 1):
                    folder = self.build / '.cache/link' / (game if game != AC1 else '') / f'player{player}'
                    self.check_child(call, game, folder, disc, index)
                    env = call.kwargs['env']
                    self.assertEqual(env['PSX_SIO1_PAD'], str(player))
                    self.assertEqual(env['PSX_DEV_INPUT'], '0')
                    self.assertNotIn('PSX_SIO1_DEVICE', env)
                    self.assertEqual(call.kwargs['pass_fds'], (int(env['PSX_SIO1_FD']),))
                    self.assertEqual(env['PSX_SIO1_TRACE'], '1')
                    bound = call.args[0][-1]
                    self.assertEqual(bound == saves, player == 1)
                    self.assertEqual((bound / 'card1.mcd').read_bytes(), b'main')

    def test_invalid_title_and_slot_rejected_before_staging(self):
        for flags in [['--game', 'other'], ['--disc-index', '2'], ['--game', PP, '--disc-index', '2'],
                      ['--game', MOA, '--disc-index', '3']]:
            with self.subTest(flags=flags), patch('sys.argv', ['helper', *flags]), \
                 patch('sys.stderr', io.StringIO()), self.assertRaises(SystemExit) as exc:
                link_local.main()
            self.assertEqual(exc.exception.code, 2)
        self.assertFalse((self.build / '.cache').exists())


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
