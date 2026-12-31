// Keep the ceiling allocation. Only the upper-left scale*1024 by scale*512
// region is active. Rebuild mask stencil via the ordinary upload blitter.
static int unity_ceiling, unity_floor, unity_auto, unity_slow, unity_fast;
static uint64_t unity_last;
int ac1_vk_ceiling(void) { return unity_ceiling; }
void ac1_vk_resolution(int active,int minimum) {
    unity_auto=active;
    unity_floor=minimum<1 ? 1 : minimum>unity_ceiling ? unity_ceiling : minimum;
}
static void unity_scale_frame(void) {
    if (!unity || s_wide_w || unity_ceiling<2) return;
    int next=s_scale;
    const uint64_t now=SDL_GetPerformanceCounter();
    double ms=unity_last ? (now-unity_last)*1000.0/SDL_GetPerformanceFrequency() : 0;
    unity_last=now;
    if (!unity_auto) next=unity_ceiling;
    else if (s_scale<unity_floor) next=unity_floor;
    else if (psx_host_ui_capture_active() || psx_host_pause_depth() || ms>80 || ms<1) {
        unity_fast=unity_slow=0;
        return;
    } else {
        // Ignore isolated stalls and 30 Hz games. Use sustained GPU waits
        // to downshift and a much longer stable interval to recover.
        if (unity_wait_ms>1.2 && ms>16.9) {
            unity_slow++; unity_fast=0;
        } else if (unity_wait_ms<0.2 && ms<17.2) {
            unity_fast++; if(unity_slow>0) unity_slow--;
        } else { unity_fast=0; if(unity_slow>0) unity_slow--; }
        if (unity_slow>=12 && s_scale>unity_floor) next--;
        if (unity_fast>=240 && s_scale<unity_ceiling) next++;
    }
    if (unity_auto && unity_forced>=unity_floor && unity_forced<=unity_ceiling) next=unity_forced;
    if (next==s_scale) return;
    unity_slow=unity_fast=0;
    pack_flush();
    VkCommandBuffer cb=begin_oneshot();
    vram_to(cb,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    img_to(cb,s_scratch_img,&s_scratch_layout,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageBlit r={0};
    r.srcSubresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
    r.srcSubresource.layerCount=1;
    r.dstSubresource=r.srcSubresource;
    r.srcOffsets[1]=(VkOffset3D){VRAM_W*s_scale,VRAM_H*s_scale,1};
    r.dstOffsets[1]=(VkOffset3D){VRAM_W*next,VRAM_H*next,1};
    p_vkCmdBlitImage(cb,s_vram_img,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        s_scratch_img,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&r,VK_FILTER_NEAREST);
    end_oneshot(cb);
    fprintf(stdout,"AC1Unity: Vulkan scale %dx -> %dx (floor %d, ceiling %d)\n",s_scale,next,unity_floor,unity_ceiling);
    s_scale=next;
    blit_region(0,0,VRAM_W,VRAM_H,s_scratch_view,s_scratch_img,&s_scratch_layout,1,0,0,1,0);
    submit_for_scanout();
}
