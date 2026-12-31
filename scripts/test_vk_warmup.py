"""Check Vulkan startup uses the existing cache and preserves first-use retries."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "unity"))
from prepare import patch


SETUP = r"""
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int unity, s_ready;
#if defined(AC1_FMV_WINDOW) && defined(PSX_NO_DEBUG_TOOLS)
static const int modes[][5] = {
    {1,0,0,0,0}, {1,0,0,0,1}, {0,0,0,0,0}, {1,0,1,0,0}, {1,0,2,0,0}
};
static uint64_t SDL_GetPerformanceCounter(void) {return 100;}
static uint64_t SDL_GetPerformanceFrequency(void) {return 1000000;}
static unsigned calls,created,fail,seen;
static int get_pipeline(int program,int topology,int blend,int stencil,int mask) {
    const int key[]={program,topology,blend,stencil,mask};
    assert(calls<5 && !memcmp(key,modes[calls],sizeof key));
    const unsigned bit=1u<<calls++;
    if (fail==calls) return 0;
    if (!(seen&bit)) {seen|=bit;++created;}
    return 1;
}
#endif
static void warmup(void) {
"""
CHECK = r"""
}
int main(void) {
    unsetenv("AC1_VK_WARMUP");
    unity=0;s_ready=1;warmup();
    unity=1;s_ready=0;warmup();
    s_ready=1;setenv("AC1_VK_WARMUP","0",1);warmup();
    assert(unity && s_ready);
#if defined(AC1_FMV_WINDOW) && defined(PSX_NO_DEBUG_TOOLS)
    assert(calls==0 && created==0);
    unsetenv("AC1_VK_WARMUP");
    fail=3;warmup();
    assert(calls==3 && created==2);
    fail=0;calls=0;warmup();
    assert(calls==5 && created==5);
    setenv("AC1_VK_WARMUP","1",1);
    calls=0;warmup();
    assert(calls==5 && created==5);
#endif
    return 0;
}
"""


def main():
    with tempfile.TemporaryDirectory() as work:
        path = Path(work)
        src = path / "gpu_vk_renderer.c"
        shutil.copyfile(ROOT / "psxrecomp/runtime/src" / src.name, src)
        patch(ROOT, src)
        code = src.read_text()
        anchor = "    if (!create_render_targets()) return 0;"
        assert code.count(anchor) == 1
        begin = code.index(anchor) + len(anchor)
        end = code.index("    s_ctx_ok = 1;", begin)
        body = code[begin:end]
        assert body.count("get_pipeline(") == 1 and "s_pipe_cache[" not in body
        check = path / "test.c"
        check.write_text(SETUP + body + CHECK)
        out = path / "test"
        for flags in ([], ["-DPSX_NO_DEBUG_TOOLS=1"], ["-DAC1_FMV_WINDOW=1"],
                      ["-DPSX_NO_DEBUG_TOOLS=1", "-DAC1_FMV_WINDOW=1"]):
            subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra",
                            "-Werror", *flags, check, "-o", out], check=True)
            subprocess.run([out], check=True)
        print("Vulkan startup, opt-out, partial failure and cache reuse passed")


if __name__ == "__main__":
    main()
