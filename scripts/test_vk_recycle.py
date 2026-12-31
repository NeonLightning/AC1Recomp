"""Exercise the staged Unity fence check alongside the work-pool lifecycle test."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_vk_work_buffers import MOCK, ROOT, patch

OBJECTS = r"""
#define VK_FRAMES 2
static uint32_t s_frame_idx;
static VkFence s_fence[VK_FRAMES];
static unsigned probes;
static int unity, s_ready;
static VkResult status;
static VkResult check_fence(VkDevice d, VkFence f) {
    assert(d == s_dev && f && f == s_fence[(s_frame_idx - 1) % VK_FRAMES]);
    ++probes;
    return status;
}
static PFN_vkGetFenceStatus p_vkGetFenceStatus=check_fence;
static void draw_boundary(void) {
"""

TEST = r"""
}
static void push(void) {
    VkCommandBuffer cb=begin_oneshot();
    assert(cb);
    end_oneshot(cb);
    submit_for_scanout();
}
int main(void) {
    s_fence[0]=(VkFence)(uintptr_t)11;
    s_fence[1]=(VkFence)(uintptr_t)12;
    unity=s_ready=1;
    status=VK_SUCCESS;
    for(unsigned i=0; i<23; i++) { push(); ++s_frame_idx; draw_boundary(); }
    assert(!probes && !resets && s_work_submissions==23);
    push();
    s_frame_idx=0;
    draw_boundary();
    ++s_frame_idx;
    setenv("AC1_VK_EARLY_RECYCLE","0",1);
    draw_boundary();
    assert(!probes && !resets && s_work_submissions==24);
    setenv("AC1_VK_EARLY_RECYCLE","1",1);
    ++s_frame_idx;
    s_ctx_ok=0; draw_boundary(); s_ctx_ok=1;
    unity=0; draw_boundary(); unity=1;
    s_ready=0; draw_boundary(); s_ready=1;
    ++s_vcount; draw_boundary(); --s_vcount;
    ++s_tcount; draw_boundary(); --s_tcount;
    assert(!probes && !resets && s_work_submissions==24);
    status=VK_NOT_READY; draw_boundary(); draw_boundary();
    assert(probes==1 && !resets && !idle);
    status=VK_ERROR_DEVICE_LOST; ++s_frame_idx; draw_boundary();
    assert(probes==2 && !resets);
    ++s_frame_idx; status=VK_SUCCESS; p_vkGetFenceStatus=NULL; draw_boundary();
    p_vkGetFenceStatus=check_fence; ++s_frame_idx; s_fence[0]=VK_NULL_HANDLE; draw_boundary();
    s_fence[0]=(VkFence)(uintptr_t)11;
    ++s_frame_idx;
    VkCommandBuffer cb=begin_oneshot();
    assert(cb);
    draw_boundary();
    assert(probes==2 && !resets && s_work_cb==cb);
    end_oneshot(cb);
    submit_for_scanout();
    draw_boundary();
    /* A ready fence is only a scheduling hint. The normal idle wait
       must complete before any work or descriptor handle is recycled. */
    assert(probes==3 && resets==1 && idle && !s_work_submissions);
    status=VK_NOT_READY;
    for(unsigned i=0;i<32;i++){push(); ++s_frame_idx; draw_boundary();}
    assert(resets==2 && !s_work_submissions && idle);
    status=VK_SUCCESS;
    for(unsigned i=0;i<24;i++){push(); ++s_frame_idx;}
    reject_wait=1;
    draw_boundary();
    assert(fallback_waits==1 && resets==3 && !s_work_submissions && idle);
    free(s_work_buffers);
}
"""

def main():
    src = ROOT / "psxrecomp/runtime/src/gpu_vk_renderer.c"
    with tempfile.TemporaryDirectory() as temp:
        tmp = Path(temp)
        staged = tmp / src.name
        shutil.copyfile(src, staged)
        patch(ROOT, staged)
        code = staged.read_text()
        work = code[code.index("static VkCommandBuffer s_work_cb;"):code.index("static void img_barrier(")]
        start = code.index("#if defined(PSX_NO_DEBUG_TOOLS)", code.index("static void vkb_set_draw_area("))
        trigger = code[start:code.index("#endif", start) + len("#endif")] + "\n"
        binary = tmp / "fence-check"
        subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-O2",
                        "-D_POSIX_C_SOURCE=200809L", "-DPSX_NO_DEBUG_TOOLS=1",
                        "-x", "c", "-", "-o", binary],
                       input=MOCK + work + OBJECTS + trigger + TEST, text=True, check=True)
        subprocess.run([binary], check=True)
        print("Early recycle, open work, unsignaled fence, fallback and 32-submit limit passed")

if __name__ == "__main__":
    main()
