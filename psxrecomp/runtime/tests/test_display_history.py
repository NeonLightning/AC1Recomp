"""Execute the actual shipping ring adapter with controlled GPU image callbacks."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--cc',default='gcc')
    args=parser.parse_args()
    runtime=Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory(prefix='psx-display-history-') as tmp:
        work=Path(tmp)
        # Native GPU history, compiler switches and PSX_DISPLAY_RING value.
        release='-DPSX_NO_DEBUG_TOOLS=1'
        quiet='-DPSX_QUIET_DISPLAY_HISTORY=1'
        off='-DEXPECT_RING_OFF'
        threaded='-DTEST_THREADED_RENDERER'
        listener='-DTEST_LISTENER'
        trace='-DTEST_FULL_TRACE'
        for native,defines,ring in (
                (0,[],None),(1,[],None),(0,[quiet],None),(0,[release],None),
                (1,[release,quiet],None),(0,[threaded,off],None),
                (0,[release,quiet,off],None),(0,[release,quiet,off],''),
                (0,[release,quiet],'1'),(0,[release,quiet,threaded],'1'),
                (0,[release,quiet,listener],None),(0,[release,quiet,listener,off],'0'),
                (0,[release,quiet,listener,threaded,off],None),
                (0,[release,quiet,off,'-DTEST_LISTENER_CHANGE'],None),
                (0,[release,quiet,trace],None),(0,[release,quiet,trace,off],'0'),
                (0,[off],'0'),(1,[release,quiet,off],'0')):
            for opt in ('-O0','-O2'):
                exe=work/('history.exe' if os.name=='nt' else 'history')
                subprocess.run([args.cc,'-std=c11',opt,'-Wall','-Wextra',*defines,
                    f'-DPSX_GPU_DISPLAY_HISTORY={native}','-I',str(work),
                    '-I',str(runtime/'include'),'-I',str(runtime/'src'),str(runtime/'tests/test_display_history.c'),
                    '-o',str(exe)],check=True)
                env={k:v for k,v in os.environ.items() if not k.upper().startswith('PSX_')}
                env.pop('AC1_FULL_TRACE',None)
                if trace in defines:env['AC1_FULL_TRACE']='1'
                if ring is not None:env['PSX_DISPLAY_RING']=ring
                subprocess.run([str(exe)],env=env,check=True,timeout=30)
    print('PASS: production display-history adapter reference/native O0/O2')


if __name__=='__main__': main()
