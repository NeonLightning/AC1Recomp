#include "host_overlay.h"
#include "psx_vk_menu.h"

static VkRenderPass menu_pass;
static VkImageView menu_views[8];
static VkFramebuffer menu_fbs[8];
static PsxVkMenuFrame menu_frame;
static uint32_t menu_idx;

static void menu_release(void) {
    for (int i = 0; i < 8; ++i) {
        if (menu_fbs[i])
            p_vkDestroyFramebuffer(s_dev, menu_fbs[i], NULL);
        if (menu_views[i])
            p_vkDestroyImageView(s_dev, menu_views[i], NULL);
        menu_fbs[i] = VK_NULL_HANDLE;
        menu_views[i] = VK_NULL_HANDLE;
    }
    if (menu_pass)
        p_vkDestroyRenderPass(s_dev, menu_pass, NULL);
    menu_pass = VK_NULL_HANDLE;
}

void psx_vk_menu_wait(void) {
    if (s_dev)
        p_vkDeviceWaitIdle(s_dev);
}

int psx_vk_menu_drawing(void) { return menu_frame.cmd != VK_NULL_HANDLE; }

// The swapchain image already contains the game and the OSD. Preserve both
// while blending the menu, then restore the layout finish_present expects.
const PsxVkMenuFrame *psx_vk_menu_begin(void) {
    uint32_t i = menu_idx;
    if (!menu_frame.cmd || i >= 8 || i >= s_sc_count || s_sc_count < 2)
        return NULL;
    if (!menu_pass) {
        VkAttachmentDescription color = {0};
        color.format = s_sc_format;
        color.samples = VK_SAMPLE_COUNT_1_BIT;
        color.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        color.initialLayout = color.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        VkAttachmentReference ref = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub = {0};
        sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount = 1;
        sub.pColorAttachments = &ref;
        VkRenderPassCreateInfo rp = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        rp.attachmentCount = rp.subpassCount = 1;
        rp.pAttachments = &color;
        rp.pSubpasses = &sub;
        if (p_vkCreateRenderPass(s_dev, &rp, NULL, &menu_pass) != VK_SUCCESS)
            return NULL;
    }
    if (!menu_views[i]) {
        VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = s_sc_images[i];
        vi.format = s_sc_format;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        vi.subresourceRange.levelCount = vi.subresourceRange.layerCount = 1;
        if (p_vkCreateImageView(s_dev, &vi, NULL, &menu_views[i]) != VK_SUCCESS)
            return NULL;
    }
    if (!menu_fbs[i]) {
        VkFramebufferCreateInfo fb = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fb.renderPass = menu_pass;
        fb.attachmentCount = 1;
        fb.pAttachments = &menu_views[i];
        fb.width = s_sc_extent.width;
        fb.height = s_sc_extent.height;
        fb.layers = 1;
        if (p_vkCreateFramebuffer(s_dev, &fb, NULL, &menu_fbs[i]) != VK_SUCCESS)
            return NULL;
    }
    menu_frame.pass = menu_pass;
    img_barrier(menu_frame.cmd, s_sc_images[i], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    VkRenderPassBeginInfo begin = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    begin.renderPass = menu_pass;
    begin.framebuffer = menu_fbs[i];
    begin.renderArea.extent = s_sc_extent;
    p_vkCmdBeginRenderPass(menu_frame.cmd, &begin, VK_SUBPASS_CONTENTS_INLINE);
    return &menu_frame;
}

void psx_vk_menu_end(void) {
    p_vkCmdEndRenderPass(menu_frame.cmd);
    img_barrier(menu_frame.cmd, s_sc_images[menu_idx], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT);
}

static void menu_draw(VkCommandBuffer cb, uint32_t idx) {
    if (!psx_host_overlay_has_draw())
        return;
    menu_idx = idx;
    menu_frame =
        (PsxVkMenuFrame){p_vkGetInstanceProcAddr, s_instance, s_phys,      s_dev,     s_qfam, s_queue,
                         VK_NULL_HANDLE,          cb,         s_sc_format, s_sc_count};
    psx_host_overlay_draw(s_sc_extent.width, s_sc_extent.height);
    menu_frame.cmd = VK_NULL_HANDLE;
}
