"""Exercise the native and staged work pool without a driver, window or disc."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "unity"))
from prepare import patch

# Model the lifecycle that Vulkan promises. A pool reset leaves all existing
# handles allocated. A new recording cannot reuse a pending or completed handle.
MOCK = r"""
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>
static int s_work_pending, s_ctx_ok = 1;
static VkCommandPool s_work_pool;
static VkDevice s_dev;
static VkQueue s_queue;
static struct {unsigned oneshots, submits, syncs, wait_us;} s_perf_cur;
static unsigned count, resets, failures;
static int idle = 1, reject_alloc, reject_begin, reject_reset, reject_wait, lost;
static unsigned fallback_waits;
static struct VkCommandBuffer_T {int state;} slots[128];

static VkResult p_vkAllocateCommandBuffers(VkDevice dev, const VkCommandBufferAllocateInfo *ai, VkCommandBuffer *out) {
    assert(dev == s_dev && ai->commandPool == s_work_pool && ai->commandBufferCount);
    if (reject_alloc) return VK_ERROR_OUT_OF_HOST_MEMORY;
    assert(count + ai->commandBufferCount <= 128);
    for (unsigned i=0; i<ai->commandBufferCount; ++i) out[i] = &slots[count++];
    return VK_SUCCESS;
}
static VkResult p_vkBeginCommandBuffer(VkCommandBuffer cb, const VkCommandBufferBeginInfo *bi) {
    assert(cb && !cb->state && bi->flags == VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT);
    if (reject_begin) return VK_ERROR_OUT_OF_HOST_MEMORY;
    cb->state = 1;
    return VK_SUCCESS;
}
static VkResult p_vkEndCommandBuffer(VkCommandBuffer cb) {
    assert(cb->state == 1);
    cb->state = 2;
    return VK_SUCCESS;
}
static VkResult p_vkQueueSubmit(VkQueue q, unsigned n, const VkSubmitInfo *si, VkFence f) {
    assert(q == s_queue && n == 1 && si->commandBufferCount == 1);
    VkCommandBuffer cb = *si->pCommandBuffers;
    assert(cb->state == 2);
    cb->state = 3;
    idle = 0;
    return VK_SUCCESS;
}
static VkResult p_vkQueueWaitIdle(VkQueue q) {
    assert(q == s_queue);
    if (reject_wait) return VK_ERROR_OUT_OF_HOST_MEMORY;
    idle = 1;
    return VK_SUCCESS;
}
static VkResult p_vkDeviceWaitIdle(VkDevice d) {
    assert(reject_wait && d == s_dev);
    ++fallback_waits;
    if (lost) return VK_ERROR_DEVICE_LOST;
    idle = 1;
    return VK_SUCCESS;
}
static VkResult p_vkResetCommandPool(VkDevice d, VkCommandPool p, VkCommandPoolResetFlags f) {
    assert(idle && p == s_work_pool);
    if (reject_reset) return VK_ERROR_OUT_OF_HOST_MEMORY;
    for (unsigned i=0; i<count; ++i) slots[i].state = 0;
    ++resets;
    return VK_SUCCESS;
}
static void vk_die(const char *why) { ++failures; }
#define SDL_GetPerformanceCounter() 0
#define perf_elapsed_us(x) ((unsigned)(x))
#define STAGING_CACHE_MAX 48
#define PENDING_STAGING_MAX 256
static VkBuffer s_pending_buf[PENDING_STAGING_MAX];
static VkDeviceMemory s_pending_mem[PENDING_STAGING_MAX];
static int s_pending_n, s_ds_blit_idx;
static void staging_release(VkBuffer b, VkDeviceMemory m) {}
typedef int Vert, TexVert;
static Vert *s_vmap;
static TexVert *s_tmap;
static int s_vcount,s_vbase,s_tcount,s_tbase;
static void vk_gpu_sync_internal(void);
"""
TEST = r"""
int main(void) {
    reject_alloc=1;
    assert(!begin_oneshot() && !s_work_capacity && !s_work_submissions);
    reject_alloc=0;
    reject_begin=1;
    assert(!begin_oneshot() && !s_work_cb && !s_work_submissions);
    reject_begin=0;
    for (unsigned frame=0; frame<32000; ++frame) {
        VkCommandBuffer cb=begin_oneshot();
        assert(cb && cb==begin_oneshot());
        end_oneshot(cb);
        submit_for_scanout();
    }
    assert(count == LIMIT && resets == 32000/LIMIT);
    /* Interleaved geometry submissions can exceed the normal scanout limit. */
    for (int i=0; i<41; ++i) {
        end_oneshot(begin_oneshot());
        assert(submit_work(VK_NULL_HANDLE));
    }
    reject_reset=1;
    gpu_sync();
    assert(failures==1 && s_work_submissions==41);
    assert(begin_oneshot()==&slots[41]);
    end_oneshot(s_work_cb);
    reject_reset=0;
    gpu_sync();
    assert(!s_work_submissions && !s_work_pending && begin_oneshot()==&slots[0]);
    end_oneshot(s_work_cb);
    reject_wait=1;
    gpu_sync();
    assert(s_ctx_ok && fallback_waits==1 && idle && !s_work_submissions);
    assert(begin_oneshot()==&slots[0]);
    end_oneshot(s_work_cb);
    lost=1;
    gpu_sync();
    assert(!s_ctx_ok && fallback_waits==2 && !idle && failures==2);
    assert(s_work_submissions==1 && slots[0].state==3);
    free(s_work_buffers);
}
"""

def main():
    src = ROOT / "psxrecomp/runtime/src/gpu_vk_renderer.c"
    with tempfile.TemporaryDirectory() as temp:
        staged = Path(temp) / src.name
        shutil.copyfile(src, staged)
        patch(ROOT, staged)
        for file, limit in [(src, 8), (staged, 32)]:
            code = file.read_text()
            block = code[code.index("static VkCommandBuffer s_work_cb;"):
                         code.index("static void img_barrier(")]
            binary = Path(temp) / "work-test"
            subprocess.run([os.getenv("CC", "cc"), "-std=c11", "-O2", f"-DLIMIT={limit}",
                            "-x", "c", "-", "-o", binary], input=MOCK + block + TEST,
                           text=True, check=True)
            subprocess.run([binary], check=True)
            print(f"{limit} work handles for 32000 submissions, reuse and failure recovery passed")

if __name__ == "__main__":
    main()
