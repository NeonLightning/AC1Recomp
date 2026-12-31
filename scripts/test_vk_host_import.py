"""Safety checks for the AC1 Vulkan host import. No driver or game files required."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

MOCK = r"""
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <stddef.h>
#include <string.h>
#include <vulkan/vulkan.h>
#include "offscreen.h"

static VkPhysicalDevice s_phys;
static VkInstance s_instance;
static VkDevice s_dev;
static int buffers, allocations, calls;
enum { SUCCESS, OLD_VERSION, NO_FUNCTION, NONE, LIST_OVERFLOW, NO_IMPORT, DEDICATED,
       BAD_ALIGN, NO_QUERY, REJECT_POINTER, NO_TYPES, NO_COHERENT, UNCACHED, BAD_SIZE,
       TOO_LARGE, REJECT_BUFFER, REJECT_ALLOC, REJECT_BIND };
static int scenario;
static VkDeviceSize span;
static AC1Frames *mapped;
static void p_vkGetPhysicalDeviceProperties(VkPhysicalDevice p, VkPhysicalDeviceProperties *o) {
    ++calls;
    o->apiVersion=scenario==OLD_VERSION? VK_API_VERSION_1_0:VK_API_VERSION_1_1;
}
static VKAPI_ATTR VkResult VKAPI_CALL extensions(VkPhysicalDevice p,const char *layer,
                                                  uint32_t *n,VkExtensionProperties *list) {
    if (!list) *n=scenario==LIST_OVERFLOW?4097:1;
    else strcpy(list->extensionName,scenario==NONE?"unrelated":VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME);
    return VK_SUCCESS;
}
static VKAPI_ATTR void VKAPI_CALL properties(VkPhysicalDevice p,VkPhysicalDeviceProperties2 *o) {
    VkPhysicalDeviceExternalMemoryHostPropertiesEXT *h=o->pNext;
    assert(h && h->sType==VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_MEMORY_HOST_PROPERTIES_EXT);
    h->minImportedHostPointerAlignment=scenario==BAD_ALIGN?3:4096;
}
static VKAPI_ATTR void VKAPI_CALL caps(VkPhysicalDevice p,const VkPhysicalDeviceExternalBufferInfo *in,
                                        VkExternalBufferProperties *o) {
    assert(in->usage==VK_BUFFER_USAGE_TRANSFER_DST_BIT &&
           in->handleType==VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT);
    VkExternalMemoryProperties *m=&o->externalMemoryProperties;
    m->compatibleHandleTypes=in->handleType;
    m->externalMemoryFeatures=scenario==NO_IMPORT?0:VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT;
    if(scenario==DEDICATED) m->externalMemoryFeatures|=VK_EXTERNAL_MEMORY_FEATURE_DEDICATED_ONLY_BIT;
}
static PFN_vkVoidFunction p_vkGetInstanceProcAddr(VkInstance i, const char *name) {
    if(scenario==NO_FUNCTION) return NULL;
    if(!strcmp(name,"vkEnumerateDeviceExtensionProperties"))return (PFN_vkVoidFunction)extensions;
    if(!strcmp(name,"vkGetPhysicalDeviceProperties2"))return (PFN_vkVoidFunction)properties;
    assert(!strcmp(name,"vkGetPhysicalDeviceExternalBufferProperties"));
    return (PFN_vkVoidFunction)caps;
}
static VKAPI_ATTR VkResult VKAPI_CALL query(VkDevice d,VkExternalMemoryHandleTypeFlagBits t,
        const void *host,VkMemoryHostPointerPropertiesEXT *o) {
    assert(host==mapped && t==VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT);
    o->memoryTypeBits=scenario==NO_TYPES?1:6;
    return scenario==REJECT_POINTER?VK_ERROR_INVALID_EXTERNAL_HANDLE:VK_SUCCESS;
}
static PFN_vkVoidFunction p_vkGetDeviceProcAddr(VkDevice d,const char *name) {
    assert(!strcmp(name,"vkGetMemoryHostPointerPropertiesEXT"));
    return scenario==NO_QUERY ? NULL:(PFN_vkVoidFunction)query;
}
static uint32_t find_mem_type(uint32_t mask,VkMemoryPropertyFlags flags) {
    assert(mask==(scenario==NO_TYPES?0:6));
    VkMemoryPropertyFlags required=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    assert((flags&required)==required);
    if(!mask||scenario==NO_COHERENT)return UINT32_MAX;
    if(flags&VK_MEMORY_PROPERTY_HOST_CACHED_BIT)return scenario==UNCACHED?UINT32_MAX:2;
    assert(scenario==UNCACHED);
    return 1;
}
static VkResult p_vkCreateBuffer(VkDevice d,const VkBufferCreateInfo *i,void *a,VkBuffer *out) {
    const VkExternalMemoryBufferCreateInfo *h=i->pNext;
    assert(h && h->handleTypes==VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT);
    assert(!buffers && i->size==sizeof(mapped->pixels) && i->size==offsetof(AC1Frames,state));
    assert(i->usage==VK_BUFFER_USAGE_TRANSFER_DST_BIT && i->sharingMode==VK_SHARING_MODE_EXCLUSIVE);
    if(scenario==REJECT_BUFFER)return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    span=i->size;
    ++buffers;*out=(VkBuffer)(uintptr_t)7;
    return VK_SUCCESS;
}
static void p_vkGetBufferMemoryRequirements(VkDevice d,VkBuffer b,VkMemoryRequirements *r) {
    r->size=scenario==BAD_SIZE?span-1:scenario==TOO_LARGE?sizeof(*mapped)+1:span;
    r->alignment=16;r->memoryTypeBits=6;
}
static VkResult p_vkAllocateMemory(VkDevice d,const VkMemoryAllocateInfo *i,void *a,VkDeviceMemory *out) {
    const VkImportMemoryHostPointerInfoEXT *h=i->pNext;
    assert(h && h->handleType==VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT);
    assert(h->pHostPointer==mapped && i->memoryTypeIndex==(scenario==UNCACHED?1u:2u));
    assert(i->allocationSize>=span && i->allocationSize<=sizeof(*mapped) && !(i->allocationSize&4095));
    if(scenario==REJECT_ALLOC)return VK_ERROR_OUT_OF_HOST_MEMORY;
    assert(!allocations);++allocations;*out=(VkDeviceMemory)(uintptr_t)8;
    return VK_SUCCESS;
}
static VkResult p_vkBindBufferMemory(VkDevice d,VkBuffer b,VkDeviceMemory m,VkDeviceSize offset) {
    assert(offset==0 && buffers==1 && allocations==1);
    return scenario==REJECT_BIND?VK_ERROR_OUT_OF_DEVICE_MEMORY:VK_SUCCESS;
}
static void p_vkDestroyBuffer(VkDevice d,VkBuffer b,void *a) {
    assert(b==(VkBuffer)(uintptr_t)7 && buffers==1);--buffers;
}
static void p_vkFreeMemory(VkDevice d,VkDeviceMemory m,void *a) {
    assert(!buffers && allocations==1 && m==(VkDeviceMemory)(uintptr_t)8);--allocations;
}

#ifdef TEST_NON_LINUX
#undef __linux__
#endif
#include "vk-host.inc"
int main(int argc, char **argv) {
    assert(argc==2);
    const char *title=argv[1];
    void *p=NULL;
    assert(!posix_memalign(&p,4096,sizeof(*mapped)));
    mapped=p;
    mapped->state=AC1_WRITE1;
    setenv("AC1_TITLE",title,1);
    assert(!ac_host_supported());
    setenv("AC1_FRAME_ID","1",1);
    setenv("AC1_TITLE","other",1);
    assert(!ac_host_supported());
    setenv("AC1_TITLE",title,1);
    setenv("AC1_MESH","1",1);
    assert(!ac_host_supported());
    unsetenv("AC1_MESH");
    setenv("AC1_VK_HOST","copy",1);
    assert(!ac_host_supported());
    setenv("AC1_VK_HOST","0",1);
    assert(!ac_host_supported() && calls==0);
    unsetenv("AC1_VK_HOST");
#if !defined(__linux__) || defined(__ANDROID__) || defined(_WIN32)
    if (!strcmp(title,"project-phantasma") || !strcmp(title,"master-of-arena")) {
        assert(!ac_host_supported() && calls==0);
        free(p);
        return 0;
    }
#endif
    for(scenario=SUCCESS;scenario<=REJECT_BIND;++scenario) {
        ac_host_enabled=ac_host_supported();
        assert(ac_host_enabled==(scenario==SUCCESS || scenario>=NO_QUERY));
        assert(!ac_host_import(NULL));
        assert(!ac_host_import((AC1Frames*)((unsigned char*)p+8)));
        int ok=ac_host_import(mapped);
        assert(ok==(scenario==SUCCESS||scenario==UNCACHED));
        if (ok) assert(!ac_host_import(mapped));
        assert(buffers==ok && allocations==ok);
        assert((ac_host_buffer!=VK_NULL_HANDLE)==ok && (ac_host_memory!=VK_NULL_HANDLE)==ok);
        ac_host_release();ac_host_release();
        assert(!buffers && !allocations && !ac_host_memory && !ac_host_buffer);
        assert(mapped->state==AC1_WRITE1);
    }
    free(p);
    return 0;
}
"""

def main():
    with tempfile.TemporaryDirectory() as work:
        exe = Path(work) / "host-import"
        for flags in ([], ["-DTEST_NON_LINUX"]):
            subprocess.run([os.getenv("CC", "cc"), "-std=c11", "-O2", *flags, "-I",
                            ROOT / "unity/Bridge", "-x", "c", "-", "-o", exe],
                           input=MOCK, text=True, check=True)
            for title in ("armored-core", "project-phantasma", "master-of-arena"):
                subprocess.run([exe, title], env={}, check=True)
        print("Vulkan host import, staging fallback and resource ownership passed")

if __name__ == "__main__":
    main()
