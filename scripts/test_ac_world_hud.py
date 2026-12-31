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
    int32_t xs[]={280,285,280,285}, ys[]={57,57,60,60};
    gp0_cmd_buf[2]=0x7d10e0a8;
    ws_ac_hud_quad(xs,ys);
    assert(xs[0]==ws_scale_about(280,320));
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
