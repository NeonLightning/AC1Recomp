"""Allowlisted player payload. Never stage a Unity launcher executable."""
import os, hashlib, json, shutil, subprocess, sys
from pathlib import Path
from prepare import prepare
here=Path(__file__).resolve().parent

def copy_verified(root, dest, manifest):
    for name, expected in manifest.items():
        p=root/name
        if p.resolve()!=p or not p.is_relative_to(root) or '..' in Path(name).parts:
            raise ValueError(name)
        if hashlib.sha256(p.read_bytes()).hexdigest()!=expected:
            raise ValueError("Changed Unity input "+name)
        target=dest/name
        target.parent.mkdir(parents=True,exist_ok=True)
        shutil.copyfile(p,target)

if __name__=='__main__':
    mode, target=sys.argv[1:]
    dest=Path(target).resolve()
    windows=mode in ('windows-builder','windows-sdk')
    manifest=json.loads((here/('windows-player.json' if windows else 'player.json')).read_text())
    if windows:
        if mode=='windows-builder':
            copy_verified(here/'build-win',dest/'unity/build-win',manifest)
        else:
            prepare(dest,windows=True)
            out=dest/'unity-player'
            copy_verified(here/'build-win',out,manifest)
            cxx=os.environ.get('AC1_WIN_CXX','g++' if os.name=='nt' else 'x86_64-w64-mingw32-g++')
            subprocess.run([cxx,'-std=c++17','-O2','-shared','-static',here/'Bridge/windows.cpp',
                            '-o',out/'AC1Frontend.dll'],check=True)
        sys.exit(0)
    if mode=='builder':
        copy_verified(here/'build',dest/'unity/build',manifest)
    elif mode=='sdk':
        prepare(dest)
        out=dest/'unity-player'
        copy_verified(here/'build',out,manifest)
        subprocess.run(['g++','-std=c++17','-fPIC','-O2','-shared',here/'Bridge/host.cpp',
                        '-o',out/'libAC1Frontend.so','-ldl','-pthread'],check=True)
    else: raise ValueError(mode)
