"""Exercise the staged Linux Vulkan upload cache without a GPU or disc."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_vk_work_buffers import ROOT, patch

DRIVER = r"""
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <vulkan/vulkan.h>
static int unity=1, s_ready=1, s_ctx_ok=1;
static VkDevice s_dev;
static struct {unsigned allocs,alloc_kb;} s_perf_cur;
enum { GOOD, CREATE, TYPE, ALLOC, BIND, MAP };
static int fail;
static uintptr_t next;
struct record { int buf,mem,bound,map,busy; VkDeviceSize size; };
static struct record calls[4096];
static unsigned live, drops, destroyed;
#define CALL(x) calls[(uintptr_t)(x)]
static uint32_t find_mem_type(uint32_t bits,VkMemoryPropertyFlags flags) {
    assert(bits && (flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT));
    return (fail==TYPE || (flags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT)) ? UINT32_MAX:0;
}
static VkResult p_vkCreateBuffer(VkDevice dev, const VkBufferCreateInfo *info,
        const VkAllocationCallbacks *cb, VkBuffer *out) {
    assert(dev==s_dev && !cb && info->size && next<4095);
    if (fail==CREATE) return VK_ERROR_OUT_OF_HOST_MEMORY;
    *out=(VkBuffer)++next;
    CALL(*out).buf=1;
    CALL(*out).size=info->size;
    ++live;
    return VK_SUCCESS;
}
static void p_vkGetBufferMemoryRequirements(VkDevice dev,VkBuffer b,VkMemoryRequirements *r) {
    assert(dev==s_dev && CALL(b).buf);
    r->memoryTypeBits=1; r->size=CALL(b).size;
}
static VkResult p_vkAllocateMemory(VkDevice dev,const VkMemoryAllocateInfo *info,
        const VkAllocationCallbacks *cb,VkDeviceMemory *out) {
    assert(dev==s_dev && !cb && info->allocationSize==calls[next].size);
    if (fail==ALLOC) return VK_ERROR_OUT_OF_HOST_MEMORY;
    *out=(VkDeviceMemory)next;
    CALL(*out).mem=1;
    ++live;
    return VK_SUCCESS;
}
static VkResult p_vkBindBufferMemory(VkDevice dev,VkBuffer b,VkDeviceMemory m,VkDeviceSize off) {
    assert(dev==s_dev && CALL(b).buf && CALL(m).mem && !off && &CALL(b)==&CALL(m));
    if (fail==BIND) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    CALL(b).bound=1;
    return VK_SUCCESS;
}
static VkResult p_vkMapMemory(VkDevice dev,VkDeviceMemory m,VkDeviceSize off,
        VkDeviceSize bytes,VkMemoryMapFlags flags,void **map) {
    assert(dev==s_dev && CALL(m).bound && !off && bytes==CALL(m).size && !flags);
    if (fail==MAP) return VK_ERROR_MEMORY_MAP_FAILED;
    *map=&CALL(m); CALL(m).map=1;
    ++live;
    return VK_SUCCESS;
}
static void p_vkUnmapMemory(VkDevice dev,VkDeviceMemory m) {
    assert(dev==s_dev && CALL(m).map && !CALL(m).busy);
    CALL(m).map=0;
    --live;
}
static void p_vkDestroyBuffer(VkDevice dev,VkBuffer b,const VkAllocationCallbacks *cb) {
    assert(dev==s_dev && !cb && CALL(b).buf && !CALL(b).busy && !CALL(b).map);
    CALL(b).buf=0;
    --live; ++destroyed;
}
static void p_vkFreeMemory(VkDevice dev,VkDeviceMemory m,const VkAllocationCallbacks *cb) {
    assert(dev==s_dev && !cb && CALL(m).mem && !CALL(m).buf && !CALL(m).map);
    CALL(m).mem=0;
    --live; ++drops;
}
"""
CASES = r"""
static StagingCacheEntry get(VkDeviceSize bytes) {
    StagingCacheEntry b={0};
    assert(make_staging(bytes,&b.buf,&b.mem,&b.map));
    assert(CALL(b.buf).map && !CALL(b.buf).busy && CALL(b.buf).size>=bytes);
    assert(&CALL(b.buf)==b.map && &CALL(b.mem)==b.map);
    CALL(b.buf).busy=1;
    return b;
}
static void release(StagingCacheEntry b) {
    assert(CALL(b.buf).busy);
    CALL(b.buf).busy=0;
    free_staging(b.buf,b.mem);
}
static void transient(VkDeviceSize bytes) {
    StagingCacheEntry before[STAGING_CACHE_MAX];
    memcpy(before,s_staging_cache,sizeof before);
    unsigned refs=live;
    StagingCacheEntry x=get(bytes);
    release(x);
    assert(!CALL(x.buf).buf && live==refs);
    assert(!memcmp(before,s_staging_cache,sizeof before));
}
int main(void) {
    StagingCacheEntry x[STAGING_CACHE_MAX];
    assert(STAGING_CACHE_MAX==96);
    for(unsigned i=0;i<STAGING_CACHE_MAX;i++) x[i]=get(32+64*i);
    assert(live==STAGING_CACHE_MAX*3);
    transient(96);
    /* Hold an OSD buffer throughout. Late GPU ownership of slots 2–7 is
       tracked independently from the cache's own busy flags. */
    for(unsigned i=8;i<STAGING_CACHE_MAX;i++) release(x[i]);
    release(x[1]);
    for(fail=CREATE;fail<=MAP;++fail) {
        StagingCacheEntry out;
        StagingCacheEntry before[STAGING_CACHE_MAX];
        memcpy(before,s_staging_cache,sizeof before);
        assert(!make_staging(163840,&out.buf,&out.mem,&out.map));
        assert(!memcmp(before,s_staging_cache,sizeof before));
        assert(live==STAGING_CACHE_MAX*3);
    }
    fail=GOOD;
    unity=0; transient(163840); unity=1;
    s_ctx_ok=0; transient(163840); s_ctx_ok=1;
    s_ready=0; transient(163840); s_ready=1;
    transient(512u*1024+1);
    StagingCacheEntry nextbuf=get(512u*1024);
    assert(!CALL(x[1].buf).buf && s_staging_cache[1].buf==nextbuf.buf);
    release(nextbuf);
    for(unsigned i=2;i<8;++i) release(x[i]);
    StagingCacheEntry best=get(160);
    assert(best.buf==x[2].buf);
    release(best);
    /* A boot full of small images followed by 36 pairs per drain. */
    unsigned warm=0;
    for(unsigned run=0;run<100;++run) {
        for(unsigned i=0;i<72;i++) x[i+1]=get((i&1 ? 304u:152u)*1024);
        for(unsigned i=0;i<72;i++) release(x[i+1]);
        if(run==0) warm=s_perf_cur.allocs;
        assert(warm==s_perf_cur.allocs && live==STAGING_CACHE_MAX*3);
    }
    assert(CALL(x[0].buf).busy);
    CALL(x[0].buf).busy=0;
    staging_destroy(x[0].buf,x[0].mem);
    assert(!s_staging_cache[0].buf);
    StagingCacheEntry empty=get(800000);
    assert(s_staging_cache[0].buf==empty.buf);
    release(empty);
    for(int i=0;i<STAGING_CACHE_MAX;i++) {
        const StagingCacheEntry e=s_staging_cache[i];
        assert(!e.busy);
        staging_destroy(e.buf,e.mem);
    }
    assert(!live && drops && destroyed==next);
}
"""


def main():
    src = ROOT / 'psxrecomp/runtime/src/gpu_vk_renderer.c'
    with tempfile.TemporaryDirectory() as temp:
        staged = Path(temp) / src.name
        shutil.copyfile(src, staged)
        patch(ROOT, staged)
        c = staged.read_text()
        decl = c[c.index('#define STAGING_CACHE_MAX'):c.index('static VkSwapchainKHR   s_swapchain;')]
        start = c.index('static int ac_staging_slot(')
        body = c[start:c.index('\n}', c.index('static void free_staging(', start)) + 2]
        target = Path(temp) / 'staging'
        subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-O2', '-Wall', '-Wextra',
                        '-Werror', '-Wno-missing-field-initializers', '-x', 'c', '-', '-o', target],
                       input=DRIVER + decl + body + '\n' + CASES, text=True, check=True)
        subprocess.run([target], check=True)
        print('Staging ownership, rollback, growth limit, 100 batches and cleanup passed')


if __name__ == '__main__':
    main()
