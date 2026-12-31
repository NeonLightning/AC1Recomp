"""Prove the PP manual-speed gate against the actual emitted expression.

Only synthetic booleans are used here. test_pp_wait.py covers the separate
instruction, timer and CPU guards. Test the ordinary and manual paths together.
"""
from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def check(text):
    start = text.index("    ac1_mission_wait = quiet && wait_allowed")
    clause = text[start:text.index(";", start) + 1]
    assert text.count(clause) == 1
    source = r"""
#include <cassert>
#include <cstdio>
struct AcAnalog { static constexpr int pp=12; };
static unsigned f;
static int called;
static bool psx_selfcheck_input_locked(){return f&8;}
static bool psx_start_consumer_enabled(){return f&16;}
#if defined(__linux__) && defined(PSX_HAVE_VULKAN) && defined(PSX_NO_DEBUG_TOOLS)
#define DETECTOR 1
static bool gpu_display_is_depth24(){return f&512;}
static bool ac_pp_draws_combat(){++called; return f&1024;}
#else
#define DETECTOR 0
#endif
int main() {
    for (f=0;f<2048;++f) {
        bool quiet=f&1,wait_allowed=f&2;
        const int *ac_analog_layout=(f&4)?&AcAnalog::pp:nullptr;
        bool manual_turbo_requested=f&32;
#if DETECTOR
        bool g_turbo_wait_sites=f&64;
        bool fmv_skip_active=f&128, turbo_loads_active=f&256;
        #endif
        int ac1_mission_wait=-1;
        called=0;
""" + clause + r"""
        // Bits 0..4 cover the existing PP prerequisites. During manual
        // speed we additionally require a verified, unobstructed fight.
        const bool allowed=(f&31u)==7u;
        const bool speed=(f&32u)!=0;
        const bool actualFight=DETECTOR && (f&1984u)==1024u;
        assert(ac1_mission_wait == int(allowed && (!speed || actualFight)));
        assert(called == int(DETECTOR && allowed && speed && !(f&960u)));
    }
    std::puts("PASS 2048 PP manual and normal speed combinations");
}"""
    with tempfile.TemporaryDirectory() as temp:
        src = Path(temp)/'pp-speed.cpp'
        target = src.with_suffix('')
        src.write_text(source)
        # Compile with and without the helper. A wrong guard must fail to build.
        for defines in ([], ['-DPSX_HAVE_VULKAN'], ['-DPSX_NO_DEBUG_TOOLS'],
                        ['-DPSX_HAVE_VULKAN', '-DPSX_NO_DEBUG_TOOLS']):
            subprocess.run([os.environ.get('CXX','c++'),'-std=c++17','-Wall','-Wextra',
                        '-Werror','-O2',*defines,str(src),'-o',str(target)], check=True)
            subprocess.run([str(target)], check=True)


if __name__ == '__main__':
    check((ROOT/'unity/prepare.py').read_text())
