"""Compile the replacement texture shader on the packaging host."""
from pathlib import Path
import subprocess
import tempfile
project=Path(__file__).resolve().parent
source=project.parent
with tempfile.TemporaryDirectory() as temp:
    out=Path(temp)
    shader=(source/'psxrecomp/runtime/shaders/geo_tex.frag').read_text()
    shader=shader.replace('} pc;', '''    ivec4 region;
    int mode;
} pc;
layout(set=1,binding=0) uniform sampler2D replacement;''')
    shader=shader.replace('    if (pc.u_filter == 0) {',(project/'Bridge/hd.frag.inc').read_text()+'    if (pc.u_filter == 0) {')
    shader=shader.replace('if (pc.u_lod_taps > 0)', 'if (pc.mode==0 && pc.u_lod_taps > 0)')
    shader=shader.replace('void main() {',(project/'Bridge/world-mip.inc').read_text()+'void main() {')
    (out/'hd.frag').write_text(shader)
    words=subprocess.check_output(['glslc','-O','-mfmt=num',str(out/'hd.frag'),'-o','-'],text=True)
    (project/'hd.h').write_text('static const uint32_t unity_spv[]={\n'+words+'\n};\n')
