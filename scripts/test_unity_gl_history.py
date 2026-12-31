"""Check AC1 staged OpenGL coherency events and draw history on both APIs."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "unity"))
from prepare import patch

FIXTURE = r"""
#include <assert.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>

#define SOCK_INVALID (-1)
static int s_listen = SOCK_INVALID, s_rec_frame = -1, s_debug_write_interest_dirty = 1;
static int g_ls_mode, g_ls_replay_active, g_ds_recording;
static int g_ram_read_watch_active, g_psx_render_pass_active;
static int census_enabled = 1, census_calls;
static void gpu_ws_census_set(int on) { census_enabled = on; ++census_calls; }
static void debug_server_write_interest_rebuild(void) { s_debug_write_interest_dirty = 0; }

enum { GL_COH_FLUSH, GL_COH_FILL, GL_COH_COPY, GL_COH_DRAW, GL_COH_ENSURE };
typedef struct { uint32_t frame; uint8_t kind; int16_t x0,y0,x1,y1; } GlCohEvent;
#define GL_COH_RING_CAP 8
static GlCohEvent s_coh_ring[GL_COH_RING_CAP];
static uint64_t s_coh_seq, s_frame_count = 12;
static int marked;
static void present_dirty_rect(int x0,int y0,int x1,int y1,int set) {
    assert(x0 == 2 && y0 == 3 && x1 == 8 && y1 == 9 && set == 1);
    marked++;
}
"""

CHECK = r"""
static void check(int offline, int quiet) {
    const uint64_t before = s_coh_seq;
    marked = 0;
    assert(ac1_unity_history_mode(offline) == quiet);
    assert(ac1_unity_quiet_writes == quiet && !s_debug_write_interest_dirty);
    for (int kind = GL_COH_FLUSH; kind <= GL_COH_ENSURE; ++kind)
        coh_record(kind, 2, 3, 8, 9);
    assert(marked == 4);
#if defined(PSX_NO_DEBUG_TOOLS) && defined(PSX_QUIET_DISPLAY_HISTORY) && PSX_QUIET_DISPLAY_HISTORY
    if (quiet) { assert(s_coh_seq == before); return; }
#endif
    assert(s_coh_seq == before + 5);
    GlCohEvent e = s_coh_ring[(before + 3) % GL_COH_RING_CAP];
    assert(e.frame == 12 && e.kind == GL_COH_DRAW && e.x0 == 2 && e.y1 == 9);
}
int main(void) {
    int normal = getenv("PSX_WTRACE_BOOT_RANGES") == NULL;
    check(1, normal);
    s_listen = 7; check(1, 0);
    s_listen = SOCK_INVALID; check(1, normal);
    s_rec_frame = 0; check(1, 0);
    s_rec_frame = -1; check(0, 0);
    check(1, normal);
    int quiet_release = 0;
#if defined(PSX_NO_DEBUG_TOOLS) && defined(PSX_QUIET_DISPLAY_HISTORY) && PSX_QUIET_DISPLAY_HISTORY
    quiet_release = normal;
#endif
    assert(census_enabled == !quiet_release);
    const int old = census_calls;
    check(1, normal);
    assert(census_calls == old);
    int *owners[] = {&g_ls_mode, &g_ls_replay_active, &g_ds_recording,
                     &g_ram_read_watch_active, &g_psx_render_pass_active};
    for (unsigned i = 0; i < sizeof owners / sizeof *owners; ++i) {
        *owners[i] = 1;
        check(1, normal);
        assert(census_enabled);
        *owners[i] = 0;
        check(1, normal);
        assert(census_enabled == !quiet_release);
    }
    check(0, 0);
    assert(census_enabled);
    s_listen = 7; check(1, 0);
    ac1_census_command(0);
    check(1, 0);
    s_listen = SOCK_INVALID; check(1, normal);
    s_listen = 9; check(1, 0);
    assert(!census_enabled);
    ac1_census_command(1);
    s_listen = SOCK_INVALID; check(1, normal);
    assert(census_enabled);
    return 0;
}
"""


def extract(work, filename, start, end):
    path = work / filename
    shutil.copyfile(ROOT / "psxrecomp/runtime/src" / filename, path)
    patch(ROOT, path)
    code = path.read_text()
    i = code.index(start)
    return code[i:code.index(end, i)]


def main():
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        manual = extract(work, "debug_server.c", "/* Explicit AC1 draw history controls.",
                         "static void handle_ws_census(")
        handler = (work / "debug_server.c").read_text()
        for value in (0, 1):
            assert handler.count(f"ac1_census_command({value}); send_fmt") == 1
        guest = extract(work, "debug_server.c", "int ac1_unity_quiet_writes;",
                        "static void history_record_live_write(")
        renderer = extract(work, "gpu_gl_renderer.c", "static void coh_record(",
                           "uint64_t gl_renderer_coh_total(")
        for flags in ([], ["-DPSX_NO_DEBUG_TOOLS"], ["-DPSX_QUIET_DISPLAY_HISTORY=1"],
                      ["-DPSX_NO_DEBUG_TOOLS", "-DPSX_QUIET_DISPLAY_HISTORY=1"]):
            exe = work / "history"
            subprocess.run([os.getenv("CC", "cc"), "-std=c11", "-O2", "-Wall", "-Wextra",
                            *flags, "-x", "c", "-", "-o", exe], check=True,
                           input=FIXTURE + manual + guest + renderer + CHECK, text=True)
            subprocess.run([exe], env={}, check=True)
            subprocess.run([exe], env={"PSX_WTRACE_BOOT_RANGES": "1"}, check=True)
    print("GL dirty tracking, draw census and diagnostic opt-ins passed")


if __name__ == "__main__":
    main()
