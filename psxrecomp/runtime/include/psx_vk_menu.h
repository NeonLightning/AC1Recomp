#pragma once
#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    PFN_vkGetInstanceProcAddr load;
    VkInstance instance;
    VkPhysicalDevice physical;
    VkDevice device;
    uint32_t family;
    VkQueue queue;
    VkRenderPass pass;
    VkCommandBuffer cmd;
    VkFormat format;
    uint32_t images;
} PsxVkMenuFrame;
// Valid only inside the host draw callback. The caller owns no GPU handles.
int psx_vk_menu_drawing(void);
const PsxVkMenuFrame *psx_vk_menu_begin(void);
void psx_vk_menu_end(void);
void psx_vk_menu_wait(void);
#ifdef __cplusplus
}
#endif
