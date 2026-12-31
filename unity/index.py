"""Run after a clean maintainer build and review both manifests before packaging."""
import hashlib,json
from pathlib import Path
here=Path(__file__).resolve().parent
def write(root,paths,name):
    files={}
    for f in sorted(paths):
        if f.is_symlink(): raise ValueError(f)
        if f.is_file(): files[f.relative_to(root).as_posix()]=hashlib.sha256(f.read_bytes()).hexdigest()
    (here/name).write_text(json.dumps(files,indent=2,sort_keys=True)+'\n')
build=here/'build'
data=build/'AC1Unity_Data'
files=[build/'UnityPlayer.so',*build.glob('libdecor*.so*')]
for p in data.rglob('*'):
    if p.is_dir() and not p.is_symlink(): continue
    if p.is_symlink() or p.suffix.lower() in {'.exe','.bin','.cue','.chd','.iso','.pst','.mcd','.acu','.log','.zip'} or set(p.parts)&{'Plugins','StreamingAssets'}:
        raise ValueError(p)
    files.append(p)
assert data/'Managed/Assembly-CSharp.dll' in files
write(build,files,'player.json')
win=here/'build-win'
if win.is_dir():
    files=[win/'UnityPlayer.dll']
    for folder in ['AC1Unity_Data','MonoBleedingEdge']:
        for p in (win/folder).rglob('*'):
            if p.is_dir() and not p.is_symlink(): continue
            if p.is_symlink() or p.suffix.lower() in {'.exe','.bin','.cue','.chd','.iso','.pst','.mcd','.acu','.log','.zip','.pdb'} or set(p.parts)&{'Plugins','StreamingAssets'}:
                raise ValueError(p)
            files.append(p)
    assert win/'AC1Unity_Data/Managed/Assembly-CSharp.dll' in files
    assert win/'MonoBleedingEdge/EmbedRuntime/mono-2.0-bdwgc.dll' in files
    write(win,files,'windows-player.json')
src=here/'Bridge/Unity'
paths=[f for group in ('Assets','ProjectSettings','Packages') for f in (src/group).rglob('*')]
paths.extend(p for p in (here/'Bridge').iterdir() if p.suffix in {'.cpp','.inc','.h'})
paths.extend(here/n for n in ['prepare.py','shader.py','entry.inc','stage.py','index.py','scripts/build-player.sh','scripts/build-windows-player.sh','windows-player.json','hd.h','player.json'])
write(here,paths,'sources.json')
