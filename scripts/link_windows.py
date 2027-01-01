"""Windows-specific helpers for the Link VS bridge."""
import ctypes
from ctypes import wintypes
import secrets
import socket
import time


def game_job():
    """Kill the game on helper termination, including SDL's Windows Stop."""
    # Use the native layouts for both 32- and 64-bit Python.
    size = ctypes.c_size_t
    dword = wintypes.DWORD
    u64 = ctypes.c_uint64

    class Limits(ctypes.Structure):
        _fields_ = [('time', u64 * 2), ('flags', dword), ('working_set', size * 2),
                    ('processes', dword), ('affinity', size), ('priority', dword),
                    ('scheduling', dword)]

    class Extended(ctypes.Structure):
        _fields_ = [('basic', Limits), ('io', u64 * 6), ('memory', size * 4)]

    kernel = ctypes.WinDLL('kernel32', use_last_error=True)
    kernel.CreateJobObjectW.restype = wintypes.HANDLE
    handle = wintypes.HANDLE(kernel.CreateJobObjectW(None, None))
    limits = Extended()
    limits.basic.flags = 0x2000  # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
    if not handle or not kernel.SetInformationJobObject(
            handle, 9, ctypes.byref(limits), ctypes.sizeof(limits)):
        raise ctypes.WinError(ctypes.get_last_error())
    # The helper retains the only handle for its lifetime. Children join
    # automatically, including during the interval before Popen returns.
    kernel.GetCurrentProcess.restype = wintypes.HANDLE
    if not kernel.AssignProcessToJobObject(handle, wintypes.HANDLE(kernel.GetCurrentProcess())):
        raise ctypes.WinError(ctypes.get_last_error())


def listen_game(env):
    listener = socket.socket()
    listener.bind(('127.0.0.1', 0))
    listener.listen(1)
    env['PSX_SIO1_PORT'] = str(listener.getsockname()[1])
    env['PSX_SIO1_TOKEN'] = secrets.token_hex(16)
    return listener


def accept_game(listener, game, env):
    token = env['PSX_SIO1_TOKEN'].encode('ascii')
    deadline = time.monotonic() + 60
    listener.settimeout(.25)
    while time.monotonic() < deadline:
        if game.poll() is not None:
            raise RuntimeError('The game exited before attaching the cable. Check game.log.')
        try:
            conn, _ = listener.accept()
        except TimeoutError:
            continue
        try:
            conn.settimeout(2)
            hello = bytearray()
            while len(hello) < len(token):
                part = conn.recv(len(token) - len(hello))
                if not part:
                    break
                hello.extend(part)
            if secrets.compare_digest(hello, token):
                conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                return conn
        except OSError:
            pass
        conn.close()
    raise RuntimeError('The game did not attach the cable. Check game.log.')
