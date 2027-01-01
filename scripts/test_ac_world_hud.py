"""Check AC draw classification and 16:9 anchors without loading a disc."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

GPU = (Path(__file__).resolve().parents[1] / 'psxrecomp/runtime/src/gpu.c').read_text()


def function(signature):
    start = GPU.index(signature + ' {')
    return GPU[start:GPU.index('\n}', start) + 2]


class WorldHud(unittest.TestCase):
    def test_combat_modes(self):
        root = Path(__file__).resolve().parents[1]
        source = r"""
#include "combat_view.hpp"
#include <cassert>
#include <vector>
using namespace AcHardLock;
using AcPresentation::combat_scene;

void verify(const Layout& scene, uint32_t alternate, uint32_t mode) {
    std::vector<uint8_t> ram(2 * 1024 * 1024);
    auto* m = ram.data();
    const auto ctrl = scene.actor_base + scene.off.actor_ctrl;
    const auto movement = scene.state + mode;
    assert(!combat_scene(scene, nullptr));
    assert(!combat_scene(scene, m));
    Session::put_u32(m, scene.tick_pc, scene.tick_insn);
    Session::put_u32(m, scene.cam3p_pc, scene.cam3p_insn);
    Session::put_u32(m, scene.actor_base, 1);
    Session::put_u32(m, ctrl, 0x80000000u | scene.controller_pc);
    m[movement] = 3;
    assert(combat_scene(scene, m));
    assert(Session::overlay_valid(scene, m));
    Session::put_u32(m, ctrl, 0x80000000u | alternate);
    assert(!combat_scene(scene, m));
    for (int id : {1, 2}) {
        m[movement] = id;
        assert(combat_scene(scene, m));
        assert(combat_scene(scene, m, id == 1 ? 17 : 25));
        assert(!combat_scene(scene, m, id == 1 ? 25 : 17));
        assert(!Session::overlay_valid(scene, m)); // Input and targeting are unchanged.
        for (auto pos : {scene.tick_pc, scene.cam3p_pc, scene.actor_base, ctrl}) {
            const auto orig = Session::u32(m, pos);
            Session::put_u32(m, pos, 0);
            assert(!combat_scene(scene, m));
            Session::put_u32(m, pos, orig);
        }
    }
    m[movement] = 0;
    assert(!combat_scene(scene, m));
}
int main() {
    verify(ac1_mission, 0x8238c, 0x27a);
    verify(pp_mission, 0x7fe0c, 0x280);
    verify(pp_arena, 0x804d0, 0x280);
    verify(moa_mission, 0x88364, 0x278);
    verify(moa_arena, 0x889f8, 0x278);
}
"""
        with tempfile.TemporaryDirectory() as temp:
            exe = Path(temp) / 'combat'
            subprocess.run([os.getenv('CXX', 'c++'), '-std=c++17', '-I', root / 'launcher',
                            '-x', 'c++', '-', '-o', exe], input=source, text=True, check=True)
            subprocess.run([exe], check=True)

    def test_ac1_wide_controllers(self):
        import tomllib
        root = Path(__file__).resolve().parents[1]
        game = tomllib.loads((root / 'games/armored-core/game.toml').read_text())
        wide = game['widescreen']
        self.assertEqual(int(wide['gameplay_state_addr'], 0), 0x801A270C)
        self.assertEqual({int(v, 0) for v in wide['gameplay_state_values']},
                         {0x8008080C, 0x8008238C})

    def test_live_grid_gate(self):
        # Exercise the production palette/page and line-strip tests together.
        # Shim only the draw backend, wide-mode flag and early size reject.
        quad = function('static void gp0_exec_textured_quad(void)')
        quad = quad[:quad.index('    /* Widescreen: tagged billboard')]
        start = GPU.index('        /* Lock box and radar lines')
        strip = GPU[start:GPU.index('        x += draw_offset_x;', start)]
        source = """
#include <stdint.h>
#include <assert.h>
static int ws_ac_hud, ws_xnum, ws_xden, active, polyline_has_prev;
static uint32_t gp0_cmd_buf[16], polyline_color;
static int32_t l, r;
#define native_wide_projective_draw() 0
#define ws_bg2d_host_packet() 0
#define g_bg2d_host_size 0
#define ws_native_wide_active() 0
#define ws_tagged_world_primitive() 0
#define set_tpage_from_poly(word) ((void)(word))
#define gpu_triangle_rejected(...) 0
static int ws_active(void) { return active; }
"""
        source += function('static int32_t sign_extend(uint32_t val, int bits)')
        source += function('static void parse_vertex(uint32_t word, int32_t* x, int32_t* y)')
        source += function('static int32_t ws_scale_about(int32_t x, int32_t ax)')
        source += function('static void ws_ac_hud_quad(int32_t vx[4], const int32_t vy[4])')
        source += function('static int ws_ac_radar_limit(uint32_t command, int32_t x0, int32_t y0, int32_t x1, int32_t y1)')
        mono = function('static void gp0_exec_mono_line(void)')
        source += """
static void limit(int32_t *a, int32_t y0, int32_t *b, int32_t y1) {
    int32_t x0 = *a, x1 = *b;
#define ws_nw_hud_shift_vertices(v, n) ((void)0)
""" + mono[mono.index('    int32_t vx[2]'):mono.index('    x0 = vx[0]')] + """
    *a = vx[0]; *b = vx[1];
}
"""
        # Send the actual GP0 flat quad through the common combat and aspect
        # gates, then observe the rectangle handed to the rendering backend.
        source += function('static uint16_t rgb888_to_rgb555(uint32_t color24)')
        source += function('static int ws_axis_aligned_quad(const int32_t vx[4], const int32_t vy[4])')
        flat = function('static void gp0_exec_mono_quad(void)')
        source += """
static int32_t box[4];
static void gr_draw_flat_rect(int x, int y, int w, int h, uint16_t color) {
    assert(color == 0x0842);
    box[0] = x; box[1] = y; box[2] = w; box[3] = h;
}
"""
        source += flat[:flat.index('    if (vx[0] == vx[2]')]
        source += flat[flat.index('    if (semi_trans && ws_axis_aligned_quad'):flat.index('    if (!rej_a)')]
        source += """
    assert(0); // Each test packet is an axis-aligned semitransparent rectangle.
}
static void hud_rect(int x, int top, int width, int bottom, int pivot) {
    gp0_cmd_buf[0] = 0x2a101010u;
    gp0_cmd_buf[1] = (top << 16) | x;
    gp0_cmd_buf[2] = (top << 16) | (x + width);
    gp0_cmd_buf[3] = (bottom << 16) | x;
    gp0_cmd_buf[4] = (bottom << 16) | (x + width);
    gp0_exec_mono_quad();
    int anchor = active && ws_ac_hud;
    assert(box[0] == (anchor ? ws_scale_about(x, pivot) : x));
    assert(box[0]+box[2] == (anchor ? ws_scale_about(x+width, pivot) : x+width));
    assert(box[1] == top && box[3] == bottom-top);
}
static void energy_check(void) {
    uint32_t saved[5];
    for (int i=0; i<5; ++i) saved[i] = gp0_cmd_buf[i];
    // PP field/arena and MoA arena on both discs. The partially depleted
    // meter starts at Y=37 and can extend to the last fill row.
    for (int end=38; end<=194; ++end) hud_rect(8,37,7,end,0);
    hud_rect(8,37,7,136,0);
    if (ws_xnum == 3 && ws_xden == 4) {
        // At 1280x720 the old center pivot drew x=184..203, y=111..407.
        assert(box[0] == 6 && box[2] == 5);
        assert(ws_scale_about(8,160)-box[0] == 40);
    }
    hud_rect(8,47,7,146,0); // AC1 1.0/1.1 and MoA missions.
    hud_rect(96,16,128,30,160); // Compass backing of the same color.
    hud_rect(9,37,7,136,160);
    hud_rect(8,37,8,136,160);
    hud_rect(8,37,7,195,160);
    hud_rect(8,39,7,136,160);
    int32_t skewX[] = {8,15,9,15}, skewY[] = {37,37,136,136};
    ws_ac_hud_quad(skewX,skewY);
    assert(skewX[0] == ws_scale_about(8,160)); // Mismatched lower-left corner.
    ws_ac_hud = 0; hud_rect(8,37,7,136,160);
    ws_ac_hud = 1; active = 0; hud_rect(8,37,7,136,160);
    active = 1;
    for (int i=0; i<5; ++i) gp0_cmd_buf[i] = saved[i];
}
"""
        source += quad + """
    l = vx[0]; r = vx[3];
    assert(vx[0] == vx[2] && vx[1] == vx[3]);
}
static int line(int32_t x, int32_t y, int prev) {
    polyline_has_prev = prev;
""" + strip + """
    return x;
}
int main(void) {
    gp0_cmd_buf[0] = 0x2e145a14u;
    gp0_cmd_buf[1] = (56u << 16) | 259; gp0_cmd_buf[2] = 0x7d1040d0u;
    gp0_cmd_buf[3] = (56u << 16) | 306; gp0_cmd_buf[4] = 0x003e40ffu;
    gp0_cmd_buf[5] = (104u << 16) | 259; gp0_cmd_buf[6] = 0x70d0u;
    gp0_cmd_buf[7] = (104u << 16) | 306; gp0_cmd_buf[8] = 0x70ffu;
    for (int width = 0; width != 3; ++width) {
        ws_xnum = width == 0 ? 1 : width == 1 ? 3 : 4;
        ws_xden = width == 0 ? 1 : width == 1 ? 4 : 7;
        active = ws_ac_hud = 1;
        gp0_exec_textured_quad();
        energy_check();
        polyline_color = 0x2108;
        assert(l == line(259, 56, 0));
        for (int red = 0; red <= 1; ++red) {
            gp0_cmd_buf[0] = red ? 0x400000c8u : 0x4000a0a0u;
            int32_t a = 259, b = 307;
            limit(&a, 56, &b, 104);
            assert(a == l && b == line(307, 104, 0));
            a = 296; b = 276;
            limit(&a, 81, &b, 94);
            assert(a == ws_scale_about(296, 320) && b == ws_scale_about(276, 320));
            // One rotating contour reached x=258 in the underground route.
            a = 278; b = 258;
            limit(&a, 103, &b, 81);
            assert(a == ws_scale_about(278, 320) && b == ws_scale_about(258, 320));
            a = 258; b = 278;
            limit(&a, 81, &b, 103);
            assert(a == ws_scale_about(258, 320) && b == ws_scale_about(278, 320));
            for (int reject = 0; reject < 7; ++reject) {
                ws_ac_hud = reject != 0; active = reject != 1;
                a = reject == 2 ? 257 : 273; b = reject == 6 ? 308 : 292;
                if (reject == 5) gp0_cmd_buf[0] ^= 1u;
                limit(&a, reject == 3 ? 55 : 70, &b, reject == 4 ? 105 : 88);
                assert(a == (reject == 2 ? 257 : 273) && b == (reject == 6 ? 308 : 292));
            }
        }
        active = ws_ac_hud = 1;
        gp0_cmd_buf[0] = 0x2e145a14u;
        int delta = 2 * line(283, 80, 1) - l - r;
        assert(delta >= -2 && delta <= 2);
        assert(line(308, 104, 1) == ws_scale_about(308, 320));
        polyline_color = 0x1954;
        assert(line(283, 80, 0) == ws_scale_about(283, 160));
        for (int i = 2; i <= 4; i += 2) {
            gp0_cmd_buf[i] ^= (1u << 16);
            gp0_exec_textured_quad();
            assert(l == 259 && r == 306);
            gp0_cmd_buf[i] ^= (1u << 16);
        }
        for (int hud = 0; hud < 2; ++hud) {
            ws_ac_hud = hud; active = !hud;
            gp0_exec_textured_quad();
            assert(l == 259 && r == 306 && line(273, 78, 0) == 273);
        }
    }
    return 0;
}
"""
        with tempfile.TemporaryDirectory() as temp:
            exe = Path(temp) / 'grid'
            subprocess.run([os.getenv('CC', 'cc'), '-std=c11', '-x', 'c', '-', '-o', exe],
                           input=source, text=True, check=True)
            subprocess.run([exe], check=True)

    def test_packets(self):
        source = """
#include <assert.h>
#include <stdint.h>
static int ws_ac_hud, ws_xnum=3, ws_xden=4;
static uint32_t gp0_cmd_buf[16];
"""
        source += function('static int32_t ws_scale_about(int32_t x, int32_t ax)')
        source += function('int gpu_ac_world_packet(void)')
        source += function('static void ws_ac_hud_quad(int32_t vx[4], const int32_t vy[4])')
        source += """
static void anchor(int x, int y, int w, int pivot) {
    int32_t xs[]={x,x+w,x,x+w}, ys[]={y,y,y+5,y+5};
    ws_ac_hud_quad(xs,ys);
    assert(xs[0]==ws_scale_about(x,pivot) && xs[3]==ws_scale_about(x+w,pivot));
}
int main(void) {
    gp0_cmd_buf[0]=0x24000000;
    assert(!gpu_ac_world_packet()); // Menu, including projected panels.
    ws_ac_hud=1;
    assert(gpu_ac_world_packet());
    gp0_cmd_buf[0]=0x26000000;
    assert(!gpu_ac_world_packet()); // Blended shadow.
    gp0_cmd_buf[0]=0x64000000;
    assert(!gpu_ac_world_packet()); // Text sprite.
    gp0_cmd_buf[0]=0x2c000000;
    gp0_cmd_buf[3]=16; gp0_cmd_buf[5]=16<<16; gp0_cmd_buf[7]=(16<<16)|16;
    assert(!gpu_ac_world_packet()); // Axis-aligned tile.
    gp0_cmd_buf[3]+=1<<16;
    assert(gpu_ac_world_packet());
    gp0_cmd_buf[2]=0x7d100000; gp0_cmd_buf[4]=0x003e0000;
    assert(!gpu_ac_world_packet()); // HUD atlas.
    anchor(8,47,7,0); anchor(80,22,15,0);
    anchor(259,56,48,320); anchor(224,24,15,320); anchor(238,130,3,320);
    anchor(96,16,128,160); anchor(230,73,3,160); anchor(50,73,3,160);
    // Overlay a 47x48 AC1 grid with the radar polyline center at x=283.
    // At 16:9 the center pivot used to leave them 160 pixels apart at 720p.
    for (int width=0; width<3; ++width) {
        ws_xnum=width==0 ? 1 : width==1 ? 3 : 4;
        ws_xden=width==0 ? 1 : width==1 ? 4 : 7;
        // Phantasma Arena uses logical Y=28/36/37, AC1 uses 38/46/47.
        // White-box command shapes exercise both textured and flat submissions.
        gp0_cmd_buf[0]=0x2c1e6e1e; gp0_cmd_buf[2]=0x7d104800;
        int32_t frameX[]={8,28,8,28}, frameY[]={36,36,204,204};
        ws_ac_hud_quad(frameX,frameY);
        assert(frameX[0]==ws_scale_about(8,0) && frameX[3]==ws_scale_about(28,0));
        for (int i=37; i<=151; ++i) {
            int32_t fillX[]={8,15,8,15}, fillY[]={i,i,151,151};
            gp0_cmd_buf[0]=0x283c9646; gp0_cmd_buf[2]=0;
            ws_ac_hud_quad(fillX,fillY);
            assert(fillX[0]==frameX[0] && fillX[3]==ws_scale_about(15,0));
        }
        gp0_cmd_buf[0]=0x283250a0; anchor(8,151,7,0);
        gp0_cmd_buf[0]=0x2c1e6e1e; gp0_cmd_buf[2]=0x7d101e10;
        anchor(8,28,3,0); anchor(28,28,3,0); anchor(40,50,3,0); anchor(80,50,3,0);
        anchor(36,50,3,160); anchor(84,50,3,160);
        gp0_cmd_buf[2]=0x7d100030;
        int32_t apX[]={72,77,72,77}, apY[]={56,56,63,63};
        ws_ac_hud_quad(apX,apY);
        assert(apX[0]==ws_scale_about(72,0));
        gp0_cmd_buf[2]=0x7d100830;
        int32_t lockX[]={72,77,72,77};
        ws_ac_hud_quad(lockX,apY);
        assert(lockX[0]==ws_scale_about(72,160));
        anchor(8,28,3,160); anchor(8,37,7,160);
        gp0_cmd_buf[0]=0x2e145a14;
        int32_t grid[]={259,306,259,306}, rows[]={56,56,104,104};
        ws_ac_hud_quad(grid,rows);
        assert(grid[0]==ws_scale_about(259,320) && grid[3]==ws_scale_about(306,320));
        assert(grid[0]==grid[2] && grid[1]==grid[3]);
        int delta=2*ws_scale_about(283,320)-grid[0]-grid[1];
        assert(delta >= -2 && delta <= 2);
        anchor(259,56,47,160); // Short moving glyph at the same origin.
        anchor(259,56,48,320);
    }
    ws_xnum=3; ws_xden=4;
    gp0_cmd_buf[0]=0x2c000000;
    int32_t xs[]={280,285,280,285}, ys[]={57,57,60,60};
    gp0_cmd_buf[2]=0x7d10e0a8;
    ws_ac_hud_quad(xs,ys);
    assert(xs[0]==ws_scale_about(280,320));
    int32_t dot[]={271,275,271,275}, dy[]={72,72,76,76};
    gp0_cmd_buf[2]=0x7d10e0b8;
    ws_ac_hud_quad(dot,dy);
    assert(dot[0]==ws_scale_about(271,320) && dot[3]==ws_scale_about(275,320));
    int32_t other[]={271,275,271,275};
    gp0_cmd_buf[2]=0x7d10e0a8;
    ws_ac_hud_quad(other,dy);
    assert(other[0]==ws_scale_about(271,160));
    gp0_cmd_buf[2]=0x7d100830;
    int32_t lock[]={280,285,280,285};
    ws_ac_hud_quad(lock,ys);
    assert(lock[0]==ws_scale_about(280,160));
    return 0;
}
"""
        with tempfile.TemporaryDirectory() as temp:
            exe = Path(temp) / "anchors"
            subprocess.run([os.getenv("CC", "cc"), "-std=c11", "-x", "c", "-", "-o", exe],
                           input=source, text=True, check=True)
            subprocess.run([exe], check=True)


if __name__ == "__main__":
    unittest.main()
