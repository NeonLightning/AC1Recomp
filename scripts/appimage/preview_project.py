"""One writable slot for local standalone Linux previews.

AppRun invokes this with the packaged Python after handling RecompLauncher.
Only the marked slot is replaceable. The process holding the shared file
lock becomes the launcher and then the game.
"""
import errno
import fcntl
import os
from pathlib import Path
import re
import shutil
import stat
import sys

OWNER = 'AC1Recomp standalone preview v1\n'
MARKER = '.ac1-preview-id'
GAMES = ('armored-core', 'project-phantasma', 'master-of-arena')
PERSONAL = ('saves', 'runtime/undub', 'mods', 'replacements')
DISC_MEDIA = {'.cue', '.bin', '.chd', '.iso', '.img', '.ccd', '.sub', '.wav', '.flac'}
IDENTITY = re.compile(r'[A-Za-z0-9._+-]+-[0-9a-f]{16}-[0-9a-f]{16}')


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def directory(path, create=False):
    if create:
        path.mkdir(mode=0o700, exist_ok=True)
    info = path.lstat()
    require(stat.S_ISDIR(info.st_mode) and info.st_uid == os.getuid(),
            f'Expected an owned directory at {path}')


def stamp(path):
    info = path.lstat()
    require(stat.S_ISREG(info.st_mode) and info.st_uid == os.getuid() and info.st_size <= 256,
            f'Unrecognized preview marker at {path}')
    return path.read_text(encoding='ascii')


def identity(tree):
    directory(tree)
    value = stamp(tree / MARKER).strip()
    require(IDENTITY.fullmatch(value), f'Unrecognized preview at {tree}')
    return value


def owned_slot(root):
    slot = root / 'project-preview'
    try:
        slot.mkdir(mode=0o700)
    except FileExistsError:
        directory(slot)
        require(stamp(slot / '.owner') == OWNER, f'Unmarked preview slot at {slot}')
    else:
        (slot / '.owner').write_text(OWNER, encoding='ascii')
    return slot


def protect(tree, data, *, create):
    # These directories hold originals and must never go into the retired
    # tree. A user replacing one of the links with a local folder is a stop.
    directory(data, create=create)
    for label in PERSONAL:
        rel = Path(label)
        location, storage = tree, data
        for part in rel.parts[:-1]:
            location /= part
            storage /= part
            directory(location, create=create)
            directory(storage, create=create)
        dest = data / rel
        directory(dest, create=create)
        link = tree / rel
        if create:
            # Empty placeholder directories may be present in a future SDK.
            # Never replace a file, a link or a nonempty directory.
            if not link.is_symlink() and link.is_dir():
                link.rmdir()
            link.symlink_to(dest, target_is_directory=True)
        require(link.is_symlink() and Path(os.readlink(link)) == dest,
                f'Preserve the local data at {link} before replacing this preview')


def carry_media(current, fresh):
    # The disc folder mixes user files with locally extracted boot code.
    # Carry only disc inputs, keeping paths used by multi-track cue sheets.
    directory(current / 'runtime/games')
    for title in GAMES:
        old = current / 'runtime/games' / title
        directory(old)
        old /= 'disc'
        if not os.path.lexists(old):
            continue
        directory(old)
        for parent, dirs, files in os.walk(old, onerror=fail_walk):
            here = Path(parent)
            for name in dirs:
                directory(here / name)
            target = fresh / 'runtime/games' / title / 'disc' / here.relative_to(old)
            for name in files:
                src = here / name
                if src.suffix.lower() not in DISC_MEDIA:
                    continue
                target.mkdir(mode=0o700, parents=True, exist_ok=True)
                if src.is_symlink():
                    (target / name).symlink_to(os.readlink(src))
                else:
                    require(stat.S_ISREG(src.lstat().st_mode), f'Unrecognized disc input at {src}')
                    try:
                        os.link(src, target / name, follow_symlinks=False)
                    except OSError as error:
                        if error.errno not in (errno.EXDEV, errno.EOPNOTSUPP, errno.EPERM, errno.EMLINK):
                            raise
                        shutil.copy2(src, target / name, follow_symlinks=False)


def fail_walk(error):
    raise error


def check_mounts(tree):
    # rmtree ignores symlinks, but a nested bind mount is a real directory.
    # The Linux mount table escapes spaces, tabs, newlines and backslashes.
    require(not tree.is_mount(), f'Preview slot is mounted at {tree}')
    root = os.fsencode(tree)
    with open('/proc/self/mountinfo', 'rb') as mounts:
        for row in mounts:
            mount = re.sub(rb'\\([0-7]{3})', lambda m: bytes([int(m[1], 8)]), row.split()[4])
            require(not (mount == root or mount.startswith(root + b'/')),
                    f'Unmount {os.fsdecode(mount)} before switching preview builds')


def discard(tree):
    # No globbing, traversal through symlinks, or deletion by paths read
    # from a previous build. Never remove an active or unmarked source.
    require(tree.name in ('incoming', 'retired'), 'Unexpected preview cleanup target')
    identity(tree)
    require(shutil.rmtree.avoids_symlink_attacks, 'Safe directory cleanup is unavailable')
    check_mounts(tree)
    # Removing the marker last lets a later launch finish an interrupted
    # cleanup without treating the remaining files as a new project.
    with os.scandir(tree) as entries:
        for entry in entries:
            if entry.name == MARKER:
                continue
            if entry.is_dir(follow_symlinks=False):
                shutil.rmtree(entry.path)
            else:
                os.unlink(entry.path)
    (tree / MARKER).unlink()
    tree.rmdir()


def install(slot, payload, data, version):
    live, stage, previous = (slot / n for n in ('source', 'incoming', 'retired'))
    if os.path.lexists(previous):
        identity(previous)
        if not os.path.lexists(live):
            previous.rename(live)
        else:
            identity(live)
            discard(previous)
    if os.path.lexists(stage):
        discard(stage)
    if os.path.lexists(live):
        identity(live)
        check_mounts(live)
        protect(live, data, create=False)
    require((payload / 'runtime/CMakeLists.txt').is_file() and
            (payload / 'runtime/setup-files.json').is_file() and
            os.access(payload / 'ArmoredCoreLauncher', os.X_OK),
            'Preview setup payload is incomplete')
    require(not os.path.lexists(payload / MARKER), 'Preview payload contains private state')
    stage.mkdir(mode=0o700)
    (stage / MARKER).write_text(version + '\n', encoding='ascii')
    try:
        shutil.copytree(payload, stage, symlinks=True, dirs_exist_ok=True)
        stage.chmod(0o700)
        directory(stage / 'runtime/games')
        protect(stage, data, create=True)
        for title in GAMES:
            directory(stage / 'runtime/games' / title)
            directory(stage / 'runtime/games' / title / 'disc', create=True)
        directory(stage / 'runtime/cache', create=True)
        if os.path.lexists(live):
            carry_media(live, stage)
            live.rename(previous)
        stage.rename(live)
    except BaseException:
        if os.path.lexists(previous) and not os.path.lexists(live):
            previous.rename(live)
        if os.path.lexists(stage):
            discard(stage)
        raise
    if os.path.lexists(previous):
        discard(previous)


def acquire(root, payload, version):
    require(IDENTITY.fullmatch(version), 'Invalid preview build identity')
    root.mkdir(mode=0o700, parents=True, exist_ok=True)
    root = root.resolve(strict=True)
    directory(root)
    fd = os.open(root / '.preview.lock', os.O_RDWR | os.O_CREAT | os.O_NOFOLLOW, 0o600)
    try:
        st = os.fstat(fd)
        require(stat.S_ISREG(st.st_mode) and st.st_uid == os.getuid() and st.st_nlink == 1,
                'Invalid preview lock')
        # Existing launches can coexist on one build. Only a complete absence
        # of readers allows us to replace or repair the writable tree.
        try:
            fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            exclusive = True
        except BlockingIOError:
            fcntl.flock(fd, fcntl.LOCK_SH | fcntl.LOCK_NB)
            exclusive = False
        slot = owned_slot(root)
        source = slot / 'source'
        data = root / 'preview-data'
        if (not os.path.lexists(source) or identity(source) != version or
                not (source / 'runtime/CMakeLists.txt').is_file() or
                not (source / 'ArmoredCoreLauncher').is_file() or
                any(os.path.lexists(slot / k) for k in ('incoming', 'retired'))):
            require(exclusive, 'Close the running preview before switching builds')
            install(slot, payload, data, version)
        if exclusive:
            fcntl.flock(fd, fcntl.LOCK_SH | fcntl.LOCK_NB)
        require(identity(source) == version, 'Preview changed during launch. Please retry')
        protect(source, data, create=False)
        return source, fd
    except BaseException:
        os.close(fd)
        raise


def main(argv):
    require(not os.environ.get('RECOMPLAUNCHER_DATA'), 'Expected standalone AppImage mode')
    config, payload, version, libs, *args = argv
    source, lock = acquire(Path(config), Path(payload), version)
    try:
        os.chdir(source / 'runtime')
        for name in ('AC1_PROJECT_ROOT', 'ACPP_PROJECT_ROOT', 'ACMOA_PROJECT_ROOT'):
            os.environ[name] = str(source / 'runtime')
        os.environ.pop('APPIMAGE', None)
        os.environ['LD_LIBRARY_PATH'] = os.pathsep.join(
            entry for entry in (libs, os.environ.get('LD_LIBRARY_PATH')) if entry)
        exe = str(source / 'ArmoredCoreLauncher')
        os.set_inheritable(lock, True)
        os.execv(exe, [exe, *args])
    finally:
        os.close(lock)


if __name__ == '__main__':
    try:
        main(sys.argv[1:])
    except BlockingIOError:
        sys.exit('Another preview is changing the project folder. Retry after it opens.')
    except (OSError, RuntimeError, ValueError) as error:
        sys.exit(f'AC1Recomp preview could not open the project. {error}')
