"""Check the staged Phantasma and Master of Arena VRAM self-copy path without a disc or GPU."""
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
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <cstdint>
enum { GR_BACKEND_VULKAN=1, GR_BACKEND_OPENGL=2, GR_HD_NOTE_BEGIN_COPY=3, GR_HD_NOTE_END_COPY=4 };
static int g_effective=GR_BACKEND_VULKAN;
static bool active=true, netplay, depth24, unity=true;
static bool s_ready=true, s_ctx_ok=true, s_vram=true, native_vram=true;
static int s_mask_set=0, s_mask_check=0, s_da_x1=0, s_da_x2=319, s_da_y1=0, s_da_y2=239;
static char effects[10];
static int next_op;
static int gpu_hd_textures_active(){return active;}
static bool combat=true;
int ac_pp_draws_combat(){return combat && !netplay;}
static bool manual_turbo=false;
int ac_moa_draws_combat(){return manual_turbo && combat && !netplay;}

static bool gpu_display_is_depth24(){return depth24;}
struct DuckTextureConfig { int convert_copies_to_writes; };
struct State { bool duck=true, dump=false, replacements=true, copy_pending=false; };
static State pack, *session=&pack;
static bool converts;
static void duck_texture_pack_get_config(bool duck, DuckTextureConfig *cfg) {
    assert(duck); cfg->convert_copies_to_writes=converts;
}
static void note(int op,int,int,int,int,int,int) {
    effects[next_op++]=op==GR_HD_NOTE_BEGIN_COPY?'B':'E';
}
static void copy(int,int,int,int,int,int){effects[next_op++]='c';}
static void read(int,int){effects[next_op++]='r';}
struct Backend {
    decltype(note)* hd_texture_note=nullptr;
    decltype(copy)* copy_rect=copy;
    decltype(read)* vram_read=read;
};
static Backend renderer,*g_b=&renderer;
static void gpu_hd_textures_begin_copy(int,int,int,int,int,int){effects[next_op++]='b';}
static void gpu_hd_textures_end_copy(){effects[next_op++]='e';}
"""

CASES = r"""
static void check(const char *expected,int sx=0,int sy=0,int dx=0,int dy=0,int w=2,int h=1) {
    next_op=0;
    gr_copy_rect(sx,sy,dx,dy,w,h);
    effects[next_op]=0;
    assert(!strcmp(expected,effects));
}
int main() {
    setenv("AC1_VK_HD_COPY","1",1);
    constexpr const char *slow="rbcre";
#ifdef PSX_COMBAT_WAIT
    check(slow);
    ac_vk_frame_known=1;
#ifdef PSX_MASTER_WAIT
    unsetenv("AC1_MOA_VK_COPY");
    check(slow);
    manual_turbo=true;
    check("bce");
    setenv("AC1_MOA_VK_COPY","0",1);
    check(slow);
    setenv("AC1_MOA_VK_COPY","1",1);
#endif
    check("bce");
    assert(ac_vk_frame_deferred);
    ac_vk_frame_write(0,0,319,479);
    ac_vk_frame_write(640,100,319,200);
    assert(ac_vk_frame_known && ac_vk_frame_deferred);
    ac_vk_frame_write(319,0,320,479);
    assert(!ac_vk_frame_known && ac_vk_frame_deferred);
    check(slow);
    assert(ac_vk_frame_bounds(0,0,319,479));
    assert(!ac_vk_frame_bounds(0,0,320,479) && !ac_vk_frame_bounds(0,0,319,480));
    assert(!ac_vk_frame_bounds(-1,0,319,479) && !ac_vk_frame_bounds(1,5,0,4));
    assert(ac_vk_frame_query(4,320,0) && ac_vk_frame_query(5,319,479));
    assert(!ac_vk_frame_query(5,0,480) && !ac_vk_frame_query(5,320,479));
    assert(ac_vk_frame_query(5,1010,479) && !ac_vk_frame_query(5,1008,479));
    assert(ac_vk_frame_query(5|128,769,20) && !ac_vk_frame_query(5|128,768,20));
    assert(!ac_vk_frame_query(12|256,0,0) && !ac_vk_frame_query(13|256,0,0));
    ac_vk_frame_known=1;
    s_da_y1=240;s_da_y2=479;check("bce");s_da_y1=0;s_da_y2=239;
    for(int i=0;i<6;i++) {
        int v[]={0,0,0,0,2,1};
        ++v[i];
        check(slow,v[0],v[1],v[2],v[3],v[4],v[5]);
    }
    for(int *v : {&s_mask_set,&s_mask_check,&s_da_x1,&s_da_x2,&s_da_y1,&s_da_y2}) {
        ++*v;check(slow);--*v;
    }
    for(bool *v : {&combat,&unity,&netplay,&s_ready,&s_ctx_ok,&s_vram,&native_vram,&depth24,
                   &pack.duck,&pack.dump,&pack.replacements,&pack.copy_pending,&converts}) {
        *v=!*v;check(slow);*v=!*v;
    }
    session=nullptr;check(slow);session=&pack;
    setenv("AC1_VK_HD_COPY","0",1);
#ifdef PSX_MASTER_WAIT
    manual_turbo=false;
#endif
    ac_vk_frame_deferred=0;
#endif
    check(slow);
    assert(!ac_vk_frame_deferred);
    g_effective=GR_BACKEND_OPENGL;check("bce");
    renderer.hd_texture_note=note;check("BcE");
    active=false;check("c");
}
"""


def excerpt(source, prefix):
    start = source.index(prefix)
    return source[start:source.index("\n}", start) + 2] + "\n"


def main():
    with tempfile.TemporaryDirectory() as work:
        tmp = Path(work)
        hd=(ROOT/"unity/Bridge/vk-hd.inc").read_text()
        start=hd.index("static int ac_vk_frame_known")
        decl, body = hd[start:hd.index("#endif",start)].split("\n", 1)
        snippets = [decl+"\n#ifdef PSX_COMBAT_WAIT\n"+body+"#endif\n"]
        for name, prefix in (("gpu_hd_textures.cpp", 'extern "C" int ac_hd_copy_metadata_only('),
                             ("gpu_vk_renderer.c", "int ac_vk_plain_frame_copy("),
                             ("gpu_render.c", "void gr_copy_rect(")):
            staged = tmp / name
            shutil.copyfile(ROOT / "psxrecomp/runtime/src" / name, staged)
            patch(ROOT, staged)
            rendered = staged.read_text()
            if name == "gpu_vk_renderer.c":
                # Preserve set layout, fallback, and command ordering on both players.
                for windows in (False, True):
                    if windows:
                        shutil.copyfile(ROOT / "psxrecomp/runtime/src" / name, staged)
                        patch(ROOT, staged, windows=True)
                    variant = staged.read_text()
                    commands = [
                        "p_vkCmdBindVertexBuffers(cb, 0, 1, &s_tbuf, &off);",
                        "const VkDescriptorSet sets[] = {s_ds_tex, hd[hd_batch].set};",
                        "p_vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_pl_tex, 0, 2, sets, 0, NULL);",
                        "TexPush tp = {0};",
                    ]
                    assert "VkDescriptorSetLayout textures[]={s_dsl_tex,s_dsl_blit};" in variant
                    assert "if (!hd_descriptor(0,s_up_view))" in variant
                    assert variant.count("\n    ".join(commands)) == 1
                    assert "s_pl_tex, 0, 1, &s_ds_tex" not in variant
                for coords in ("x0, y0, x1, y1", "bx0, by0, bx1, by1"):
                    expected = (f"rect_add(&s_pack_dirty, {coords});\n#ifdef AC1_VK_FRAME_GUARD\n"
                                f"    ac_vk_frame_write({coords});\n#endif")
                    assert rendered.count(expected) == 1
                assert "\\n#ifdef" not in rendered
            snippets.append(excerpt(rendered, prefix))
        src = tmp / "test.cpp"
        src.write_text("#include <initializer_list>\n" + SETUP + "".join(snippets) + CASES)
        binary = tmp / "check"
        flags_pp = ["-DPSX_COMBAT_WAIT=1", "-DPSX_HAVE_VULKAN=1", "-DPSX_NO_DEBUG_TOOLS=1"]
        for flags in ([], flags_pp, flags_pp + ["-DPSX_MASTER_WAIT=1"]):
            subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-Wall", "-Wextra",
                            "-Werror", *flags, src, "-o", binary], check=True)
            subprocess.run([binary], check=True)
        print("Vulkan copy guards and texture callback order passed")


if __name__ == "__main__":
    main()
