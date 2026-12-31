"""Audit an extracted Linux setup package without executing its contents."""
import argparse
import hashlib
import json
from pathlib import Path

TITLES={'armored-core':'AC1','project-phantasma':'ArmoredCoreProjectPhantasma',
        'master-of-arena':'ArmoredCoreMasterOfArena'}

def require(condition,message):
    if not condition:
        raise ValueError(message)

def check(folder):
    root=folder.resolve()
    runtime=root/'runtime'
    launch=root/'ArmoredCoreLauncher'
    programs=[launch,*(root/name for name in TITLES.values())]
    folders={'saves','runtime','mods','replacements'}
    expected_root=folders | {p.name for p in programs} | {'recomplauncher.json'}
    require({p.name for p in root.iterdir()} == expected_root, 'Unexpected setup package layout')
    for name in folders:
        directory=root/name
        require(directory.is_dir() and not directory.is_symlink(), name)
        if name!='runtime':
            require(not any(directory.iterdir()), 'Unexpected user content in '+name)
            require(not (runtime/name).exists(), 'Duplicate data folder '+name)
    features=runtime/'features'/'bundled'
    require(any(features.glob('*/*/manifest.toml')), 'No built-in features in runtime')
    require(not (runtime/'features'/'state.toml').exists(), 'Packaged personal feature settings')
    profile=json.loads((root/'recomplauncher.json').read_text())
    require(profile['folders']['mods']==[{'path':'{data}/mods/installed'}],
            'Wrong local mod installation path')
    for operation in ('start','prepare'):
        require(launch.name in profile[operation]['program'],operation+' bypasses launcher')
    require(len(profile['games']) == len(TITLES), 'Expected three game entries')
    require({tuple(g['args']) for g in profile['games']}=={('--title='+s,) for s in TITLES},
            'Game arguments do not match the native adapter')
    for folder in (root,runtime):
        for file in folder.iterdir():
            if file.is_file() and file not in programs:
                require(not file.stat().st_mode & 0o111, 'Unexpected executable '+file.name)
                with file.open('rb') as f:
                    require(f.read(4)!=b'\x7fELF','Unexpected program '+file.name)
    for path in programs:
        require(not path.is_symlink() and path.stat().st_mode&0o111,str(path))
        raw=path.read_bytes()
        require(raw.startswith(b'\x7fELF'),str(path))
        if path!=launch:
            require(b'This executable is the first-run setup host' in raw,'Game in setup '+str(path))
    expected=json.loads((runtime/'setup-files.json').read_text())
    for name,digest in expected.items():
        path=runtime/name
        require(path.resolve().is_relative_to(runtime) and (path.resolve()==path or name.startswith("overlay_toolchain/python/")) and path.is_relative_to(runtime) and '..' not in Path(name).parts,name)
        require(hashlib.sha256(path.read_bytes()).hexdigest()==digest,name)
    unity=runtime/'unity-player'
    files={p.relative_to(runtime).as_posix() for p in unity.rglob('*') if p.is_file()}
    require(files=={p for p in expected if p.startswith('unity-player/')},'Unindexed Unity file')
    for item in ('UnityPlayer.so','libAC1Frontend.so','AC1Unity_Data/Managed/Assembly-CSharp.dll'):
        require('unity-player/'+item in files,item)
    manifest=json.loads((Path(__file__).resolve().parents[1]/'unity/player.json').read_text())
    require(files == {'unity-player/'+name for name in manifest} |
            {'unity-player/libAC1Frontend.so'}, 'Unexpected Unity payload')
    for name, digest in manifest.items():
        require(expected['unity-player/'+name] == digest, 'Changed Unity file '+name)
    for name in files:
        p=Path(name)
        require(not {'Plugins','StreamingAssets','Library','UserSettings'}&set(p.parts),name)
        require(p.suffix.lower() not in {'.x86_64','.exe','.cue','.bin','.chd','.pst','.mcd','.acu'},name)
    print('Launcher and three setup hosts verified,',len(expected),'SDK files,',len(files),'Unity files')

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory',type=Path)
    check(parser.parse_args().directory)
