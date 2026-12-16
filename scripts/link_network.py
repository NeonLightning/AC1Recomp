"""One local AC1 instance and a TCP bridge for its SIO1 socket."""
import argparse
import ipaddress
import json
import os
from pathlib import Path
import select
import shutil
import signal
import socket
import subprocess
import sys
import time

WINDOWS = os.name == 'nt'
EXE = 'AC1.exe' if WINDOWS else 'AC1'
if WINDOWS:
    # The embeddable Windows interpreter runs in isolated mode.
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import msvcrt
    import link_windows
else:
    import fcntl

from link_local import bind_cards, card_session, stage

HELLO = b'AC1/SIO1/1\n'


def report(kind, value):
    print(kind, value, flush=True)


def addresses():
    lan = []
    try:
        if WINDOWS:
            lan = [ip for ip in socket.gethostbyname_ex(socket.gethostname())[2]
                   if not ipaddress.IPv4Address(ip).is_loopback]
        else:
            rows = json.loads(subprocess.check_output(
                ['ip', '-j', '-4', 'address', 'show', 'up', 'scope', 'global'], timeout=2))
            lan = [str(ipaddress.IPv4Address(item['local'])) for row in rows
                   for item in row['addr_info'] if item['family'] == 'inet']
    except (OSError, ValueError, KeyError, subprocess.SubprocessError):
        pass
    try:
        # Route lookup only. connect() on a UDP socket sends no datagram.
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as route:
            route.connect(('192.0.2.1', 9))
            lan.insert(0, route.getsockname()[0])
    except OSError:
        pass
    report('LAN', ', '.join(dict.fromkeys(lan)) or 'Unavailable')
    try:
        if WINDOWS:
            import urllib.request
            with urllib.request.urlopen('https://api.ipify.org', timeout=5) as response:
                raw = response.read(64)
        else:
            raw = subprocess.check_output(['curl', '-q', '-4fsS', '--max-time', '4',
                                       '--max-filesize', '64', 'https://api.ipify.org'],
                                      stderr=subprocess.DEVNULL, timeout=5)
        wan = ipaddress.IPv4Address(raw.decode().strip())
        if not wan.is_global:
            raise ValueError()
        report('WAN', wan)
    except (OSError, ValueError, subprocess.SubprocessError):
        report('WAN', 'Unavailable')


def handshake(peer):
    peer.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    peer.settimeout(5)
    peer.sendall(HELLO)
    data = bytearray()
    while len(data) < len(HELLO):
        chunk = peer.recv(len(HELLO) - len(data))
        if not chunk:
            raise ConnectionError('Peer closed during handshake')
        data.extend(chunk)
        if not HELLO.startswith(data):
            raise ConnectionError('Incompatible Link VS peer')


def connect(role, address, port):
    if role == 'client':
        peer = socket.create_connection((address, port), timeout=8)
        try:
            handshake(peer)
            return peer
        except BaseException:
            peer.close()
            raise
    with socket.socket() as server:
        server.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE if WINDOWS else socket.SO_REUSEADDR, 1)
        server.bind((os.environ.get('AC1_LINK_BIND', '0.0.0.0'), port))
        server.listen(1)
        report('STATUS', f'Listening on TCP {port}. Waiting for a client.')
        while True:
            peer, _ = server.accept()
            try:
                handshake(peer)
                return peer
            except OSError:
                peer.close()


def bridge(peer, local, game):
    # Every SIO1 packet is two bytes. TCP can split or combine them.
    local.settimeout(3)
    incoming = bytearray()
    outgoing = bytearray()
    ready_to_receive = False
    blocked_since = None
    while game.poll() is None:
        # AC1 pulses RTS during discovery, then resets its receive FIFO.
        # A delayed peer can start its first block during that reset. Hold
        # early data until local RTS returns, keeping later edges in order.
        blocked = len(incoming) >= 2 and incoming[0] == 2 and not ready_to_receive
        if blocked:
            if blocked_since is None:
                blocked_since = time.monotonic()
            if time.monotonic() - blocked_since > 5:
                raise TimeoutError('Receiver did not assert RTS')
        else:
            blocked_since = None
        ready, _, _ = select.select([local] if blocked else [local, peer], [], [], .25)
        if local in ready:
            packet = local.recv(2 - len(outgoing))
            if not packet:
                return 'Game closed.'
            outgoing.extend(packet)
            if len(outgoing) < 2:
                continue
            packet = bytes(outgoing)
            outgoing.clear()
            if packet[0] == 1:
                ready_to_receive = bool(packet[1] & 0x20)
            peer.sendall(packet)
        if peer in ready:
            chunk = peer.recv(2048)
            if not chunk:
                return 'Peer disconnected.'
            incoming.extend(chunk)
        used = 0
        while used + 2 <= len(incoming):
            kind, value = incoming[used:used+2]
            if kind not in (1, 2) or (kind == 1 and value & ~0x22):
                raise ValueError('Invalid serial packet')
            if kind == 2 and not ready_to_receive:
                break
            local.sendall(incoming[used:used+2])
            used += 2
        del incoming[:used]
    if game.returncode:
        raise RuntimeError('Game exited. Check the Link VS game.log.')
    return 'Game closed.'


def play(peer, folder, disc, controller, cards):
    saves = bind_cards(folder, cards)
    host = peer.getpeername()[0]
    env = dict(os.environ, PSX_OVERLAY_AUTOCOMPILE_OFF='1')
    env.pop('PSX_SIO1_PAD', None)
    if controller:
        env.update(PSX_SIO1_DEVICE=controller, PSX_DEV_INPUT='0')
    options = {}
    if WINDOWS:
        link_windows.game_job()
        endpoint = link_windows.listen_game(env)
    else:
        local, endpoint = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        options['pass_fds'] = (endpoint.fileno(),)
        env['PSX_SIO1_FD'] = str(endpoint.fileno())
    with endpoint, (folder/'game.log').open('w') as log:
        cmd = [folder/EXE, '--no-launcher', '--game', folder/'games/armored-core/game.toml',
               '--disc', disc, '--memcard-dir', saves]
        game = subprocess.Popen(cmd, cwd=folder, env=env, stdin=subprocess.DEVNULL,
                                stdout=log, stderr=log, **options)
        try:
            if WINDOWS:
                local = link_windows.accept_game(endpoint, game, env)
            endpoint.close()
            with local:
                source = 'Main saves' if cards[3] else 'Local copy of main saves'
                report('CONNECTED', f'Connected to {host}. {source}. Select VS Mode (Link), then VS Start.')
                return bridge(peer, local, game)
        finally:
            if game.poll() is None:
                game.terminate()
                try:
                    game.wait(4)
                except subprocess.TimeoutExpired:
                    game.kill()
                    game.wait()


def main():
    if sys.argv[1:] == ['addresses']:
        return addresses()
    parser = argparse.ArgumentParser()
    parser.add_argument('role', choices=['host', 'client'])
    parser.add_argument('port', type=int)
    parser.add_argument('address')
    parser.add_argument('build', type=Path)
    parser.add_argument('disc', type=Path)
    parser.add_argument('--controller')
    args = parser.parse_args()
    if not 1 <= args.port <= 65535:
        raise ValueError('Enter a port from 1 to 65535.')
    if args.role == 'client':
        args.address = str(ipaddress.IPv4Address(args.address.strip()))
    build, disc = args.build.resolve(), args.disc.resolve()
    if not disc.is_file():
        raise ValueError('Select your Armored Core disc in the Game tab.')
    if not (build/'AC1.execution.json').is_file() or not (build/EXE).is_file():
        raise ValueError('Build the private AC1 target first.')
    folder = build/'link'/args.role
    folder.mkdir(parents=True, exist_ok=True)
    with (folder/'.lock').open('a+b') as lock:
        try:
            if WINDOWS:
                lock.seek(0)
                msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except (BlockingIOError, PermissionError):
            raise RuntimeError('This Link VS role is already running.')
        stage(build, folder, disc)
        for name in ('input.ini', 'keybinds.ini'):
            source = build/'games/armored-core'/name
            if source.is_file():
                shutil.copy2(source, folder/name)
                shutil.copy2(source, folder/'games/armored-core'/name)
        with card_session(build) as cards, connect(args.role, args.address, args.port) as peer:
            report('STATUS', play(peer, folder, disc, args.controller, cards))


if __name__ == '__main__':
    signal.signal(signal.SIGTERM, signal.default_int_handler)
    try:
        main()
    except KeyboardInterrupt:
        sys.exit(0)
    except ConnectionRefusedError:
        report('ERROR', 'Connection refused. Check that the host is serving on this port.')
        sys.exit(1)
    except TimeoutError:
        report('ERROR', 'Connection timed out. Check the host IP and TCP port.')
        sys.exit(1)
    except (OSError, ValueError, RuntimeError) as exc:
        report('ERROR', str(exc))
        sys.exit(1)
