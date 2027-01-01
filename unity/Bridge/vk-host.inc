// Optional Vulkan readback directly to the two existing Unity pixel banks.
// This is host-visible system memory, never a device-only import. The CPU
// still owns the state word and the scene headers. No new transport or ABI.
#include "offscreen.h"
static int ac_host_enabled;
static VkDeviceSize ac_host_alignment;
static VkBuffer ac_host_buffer;
static VkDeviceMemory ac_host_memory;
// Extended windows have two independently imported, page-aligned regions.
// Only the active prefix is pinned, even on a small window on an 8K display.
typedef struct { VkBuffer buf; VkDeviceMemory mem; } AcHostRange;
static AcHostRange ac_window_range[2];
static void ac_free_ranges(AcHostRange ranges[2]) {
    for (int i=0;i<2;i++) {
        if (ranges[i].buf) p_vkDestroyBuffer(s_dev,ranges[i].buf,NULL);
        if (ranges[i].mem) p_vkFreeMemory(s_dev,ranges[i].mem,NULL);
        ranges[i]=(AcHostRange){0};
    }
}

static int ac_host_requested(void) {
    const char* mode=getenv("AC1_VK_HOST");
    const char* title=getenv("AC1_TITLE");
    const char* mesh=getenv("AC1_MESH");
    int allowed=title && !strcmp(title,"armored-core");
#if defined(__linux__) && !defined(__ANDROID__) && !defined(_WIN32)
    if (title && (!strcmp(title,"project-phantasma") || !strcmp(title,"master-of-arena"))) allowed=1;
#endif
    return allowed && getenv("AC1_FRAME_ID") &&
           (!mesh || strcmp(mesh,"1")) && (!mode || (strcmp(mode,"copy") && strcmp(mode,"0")));
}

static int ac_host_supported(void) {
    ac_host_alignment=0;
    if (!ac_host_requested()) return 0;
    VkPhysicalDeviceProperties props;
    p_vkGetPhysicalDeviceProperties(s_phys,&props);
    if (props.apiVersion<VK_API_VERSION_1_1) return 0;
    PFN_vkEnumerateDeviceExtensionProperties extensions=(PFN_vkEnumerateDeviceExtensionProperties)
        p_vkGetInstanceProcAddr(s_instance,"vkEnumerateDeviceExtensionProperties");
    PFN_vkGetPhysicalDeviceProperties2 properties=(PFN_vkGetPhysicalDeviceProperties2)
        p_vkGetInstanceProcAddr(s_instance,"vkGetPhysicalDeviceProperties2");
    PFN_vkGetPhysicalDeviceExternalBufferProperties external=(PFN_vkGetPhysicalDeviceExternalBufferProperties)
        p_vkGetInstanceProcAddr(s_instance,"vkGetPhysicalDeviceExternalBufferProperties");
    if (!extensions || !properties || !external) return 0;
    uint32_t n=0;
    if (extensions(s_phys,NULL,&n,NULL)!=VK_SUCCESS || !n || n>4096) return 0;
    VkExtensionProperties* list=calloc(n,sizeof(*list));
    if (!list) return 0;
    int found=0;
    if (extensions(s_phys,NULL,&n,list)==VK_SUCCESS)
        for (uint32_t i=0;i<n;i++)
            if (!strcmp(list[i].extensionName,VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME)) { found=1;break; }
    free(list);
    if (!found) return 0;

    VkPhysicalDeviceExternalBufferInfo info={VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_BUFFER_INFO};
    info.usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    info.handleType=VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT;
    VkExternalBufferProperties caps={VK_STRUCTURE_TYPE_EXTERNAL_BUFFER_PROPERTIES};
    external(s_phys,&info,&caps);
    const VkExternalMemoryFeatureFlags flags=caps.externalMemoryProperties.externalMemoryFeatures;
    if (!(flags & VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT) ||
         (flags & VK_EXTERNAL_MEMORY_FEATURE_DEDICATED_ONLY_BIT)) return 0;
    VkPhysicalDeviceExternalMemoryHostPropertiesEXT host={
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_MEMORY_HOST_PROPERTIES_EXT};
    VkPhysicalDeviceProperties2 device={VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    device.pNext=&host;
    properties(s_phys,&device);
    ac_host_alignment=host.minImportedHostPointerAlignment;
    return ac_host_alignment && !(ac_host_alignment & (ac_host_alignment-1));
}

static void ac_host_release(void) {
    // The importer never calls vkMapMemory, so it skips staging_destroy.
    ac_free_ranges(ac_window_range);
    if (ac_host_buffer) p_vkDestroyBuffer(s_dev,ac_host_buffer,NULL);
    if (ac_host_memory) p_vkFreeMemory(s_dev,ac_host_memory,NULL);
    ac_host_buffer=VK_NULL_HANDLE;
    ac_host_memory=VK_NULL_HANDLE;
}

static int ac_host_range(void *frames,VkDeviceSize bytes,VkDeviceSize capacity,
                         VkBuffer *buffer,VkDeviceMemory *memory) {
    if (!frames || !bytes || bytes>capacity || *buffer || *memory ||
        !ac_host_enabled || !ac_host_alignment ||
        ((uintptr_t)frames & (ac_host_alignment-1))) return 0;
    PFN_vkGetMemoryHostPointerPropertiesEXT query=(PFN_vkGetMemoryHostPointerPropertiesEXT)
        p_vkGetDeviceProcAddr(s_dev,"vkGetMemoryHostPointerPropertiesEXT");
    if (!query) return 0;
    VkMemoryHostPointerPropertiesEXT props={VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT};
    VkExternalMemoryHandleTypeFlagBits type=VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT;
    if (query(s_dev,type,frames,&props)!=VK_SUCCESS) return 0;

    VkExternalMemoryBufferCreateInfo external={VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO};
    external.handleTypes=type;
    VkBufferCreateInfo desc={VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    desc.pNext=&external;
    desc.usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    desc.size=bytes;
    desc.sharingMode=VK_SHARING_MODE_EXCLUSIVE;
    VkBuffer buf=VK_NULL_HANDLE;
    if (p_vkCreateBuffer(s_dev,&desc,NULL,&buf)!=VK_SUCCESS) return 0;
    VkMemoryRequirements req;
    p_vkGetBufferMemoryRequirements(s_dev,buf,&req);
    const uint32_t types=props.memoryTypeBits & req.memoryTypeBits;
    const VkMemoryPropertyFlags flags=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    uint32_t index=find_mem_type(types,flags|VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
    if (index==UINT32_MAX) index=find_mem_type(types,flags);
    const VkDeviceSize mask=ac_host_alignment-1;
    if (index==UINT32_MAX || req.size<desc.size || req.size>capacity ||
        ac_host_alignment>capacity || ((req.size+mask)&~mask)>capacity) {
        p_vkDestroyBuffer(s_dev,buf,NULL);
        return 0;
    }
    VkImportMemoryHostPointerInfoEXT host={VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT};
    host.handleType=type;
    host.pHostPointer=frames;
    VkMemoryAllocateInfo allocation={VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocation.pNext=&host;
    allocation.memoryTypeIndex=index;
    allocation.allocationSize=(req.size+mask)&~mask;
    VkDeviceMemory mem=VK_NULL_HANDLE;
    if (p_vkAllocateMemory(s_dev,&allocation,NULL,&mem)!=VK_SUCCESS) {
        p_vkDestroyBuffer(s_dev,buf,NULL);
        return 0;
    }
    if (p_vkBindBufferMemory(s_dev,buf,mem,0)!=VK_SUCCESS) {
        p_vkDestroyBuffer(s_dev,buf,NULL);
        p_vkFreeMemory(s_dev,mem,NULL);
        return 0;
    }
    *memory=mem;
    *buffer=buf;
    return 1;
}

// The original packed pair ends before the state word.
static int ac_host_import(AC1Frames* frames) {
    return ac_host_range(frames,sizeof(frames->pixels),sizeof(*frames),
                         &ac_host_buffer,&ac_host_memory);
}
