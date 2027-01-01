#include "offscreen.h"
#include "frame-skip.h"
static int make_image(VkFormat,int,int,VkImageUsageFlags,VkImageAspectFlags,
                      VkImage*,VkDeviceMemory*,VkImageView*);
static AC1Frames *unity;
static AC1WindowChannel *ac_vk_window;
static unsigned ac_window_bytes, ac_last_request;
static unsigned ac_import_capacity;
static Uint64 ac_retry_window_at;
static VkBuffer ac_bank_buffer(int bank) {
    return ac_window_bytes ? ac_window_range[bank].buf : ac_host_buffer;
}
static VkDeviceMemory unity_mem[VK_FRAMES], read_mem;
static VkBuffer read_buf;
static void *read_map;

#include "triangles.inc"
// All view and dirty state belongs to the submitting thread. Completion
// is published by the worker before it releases the single transfer slot.
static AcSkipHistory ac_history;
static int ac_copy_ok, ac_overlay, ac_generated;
static void ac_visible_write(int lo,int hi) {
    ac_skip_write(&ac_history,lo,hi,VRAM_H);
}
#if defined(__linux__) && defined(__x86_64__)
extern void ac_wake_channel(AC1Frames *frames);
#else
static inline void ac_wake_channel(AC1Frames *frames) { (void)frames; }
#endif
#include "readback.inc"
static void unity_release(void) {
    if (!unity) return;
    transfer_shutdown();
    ac_host_release();
    ac_history=(AcSkipHistory){0};
    ac_copy_ok=ac_overlay=ac_generated=0;
    __atomic_store_n(&unity->state, AC1_DISPLAY, __ATOMIC_RELEASE);
#ifdef _WIN32
    UnmapViewOfFile(unity);
#else
    shmdt(unity);
#endif
    unity = NULL;
    ac_vk_window=NULL;
    ac_window_bytes=ac_last_request=ac_import_capacity=0;
    ac_retry_window_at=0;
    for (int i=0; i<VK_FRAMES; i++) {
        if (s_sc_images[i]) p_vkDestroyImage(s_dev,s_sc_images[i],NULL);
        if (unity_mem[i]) p_vkFreeMemory(s_dev,unity_mem[i],NULL);
        s_sc_images[i]=VK_NULL_HANDLE;
        unity_mem[i]=VK_NULL_HANDLE;
    }
    if (read_map) staging_destroy(read_buf,read_mem);
    read_map=NULL;
}

static int unity_create(void) {
    const char *id=getenv("AC1_FRAME_ID");
    if (!id || (s_sc_format!=VK_FORMAT_B8G8R8A8_UNORM &&
                s_sc_format!=VK_FORMAT_B8G8R8A8_SRGB)) return 0;
    void *address=ac_map_channel(id);
    if (!address) return 0;
    unity=address;
    ac_vk_window=ac_window_enabled() ? address : NULL;
    memset(s_sc_images,0,sizeof s_sc_images);
    mesh_enabled=getenv("AC1_MESH") && !strcmp(getenv("AC1_MESH"),"1");
    const int imported=!mesh_enabled && ac_host_import(unity);
    fprintf(stdout,"AC1 Vulkan pixel transfer: %s\n",imported ? "shared" : "staging");
    if (!imported && !make_staging(AC1_BYTES,&read_buf,&read_mem,&read_map)) {
        unity_release();
        return 0;
    }
    for (int i=0; i<VK_FRAMES; i++) {
        if (!make_image(s_sc_format,AC1_WIDTH,AC1_HEIGHT,
                VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,VK_IMAGE_ASPECT_COLOR_BIT,
                &s_sc_images[i],&unity_mem[i],NULL)) {
            unity_release();
            return 0;
        }
    }
    s_sc_extent=(VkExtent2D){AC1_WIDTH,AC1_HEIGHT};
    s_sc_count=VK_FRAMES;
    transfer_async=!getenv("AC1_SYNC_READBACK") && !pthread_create(&transfer_thread,NULL,transfer_loop,NULL);
    fprintf(stdout,"AC1Unity: async readback %d\n",transfer_async);
    __atomic_store_n(&unity->state,AC1_IDLE,__ATOMIC_RELEASE);
    fprintf(stdout,"AC1Unity: offscreen Vulkan %ux%u, bypassing window presentation\n",
            s_sc_extent.width,s_sc_extent.height);
    return 1;
}

// Called by acquire_present before taking a fence or binding any old view.
// Keep the active target alive until a complete replacement can be used.
// Never unmap the channel or reset a pending Unity input/frame request here.
static void destroy_swapchain(void);
static void unity_window_size(void) {
    const unsigned request=ac_window_request(ac_vk_window);
    if (!request || (request==ac_last_request &&
                     (!ac_retry_window_at || SDL_GetTicks()<ac_retry_window_at))) return;
    ac_last_request=request;
    ac_retry_window_at=0;
    const unsigned w=request>>16,h=request&65535;
    if (!ac_window_valid(w,h) || (s_sc_extent.width==w && s_sc_extent.height==h)) return;
    VkPhysicalDeviceProperties props;
    p_vkGetPhysicalDeviceProperties(s_phys,&props);
    const VkPhysicalDeviceLimits *l=&props.limits;
    if (w>l->maxImageDimension2D || h>l->maxImageDimension2D ||
        w>l->maxFramebufferWidth || h>l->maxFramebufferHeight ||
        w>l->maxViewportDimensions[0] || h>l->maxViewportDimensions[1]) {
        fprintf(stderr,"AC1Unity: unsupported Vulkan output %ux%u\n",w,h);
        return;
    }
    VkImage images[VK_FRAMES]={0};
    VkDeviceMemory memory[VK_FRAMES]={0};
    AcHostRange ranges[2]={0};
    VkBuffer buffer=VK_NULL_HANDLE;
    VkDeviceMemory staging=VK_NULL_HANDLE;
    void *mapped=NULL;
    const VkDeviceSize bytes=(VkDeviceSize)w*h*4;
    const int reuse=ac_import_capacity>=bytes && ac_window_range[0].buf && ac_window_range[1].buf;
    if (!reuse && !ac_window_commit(ac_vk_window,w,h)) goto fail;
    for (int i=0;i<VK_FRAMES;i++) {
        if (!make_image(s_sc_format,w,h,
                VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,VK_IMAGE_ASPECT_COLOR_BIT,
                &images[i],&memory[i],NULL)) goto fail;
    }
    const int slot=__atomic_load_n(&transfer_slot,__ATOMIC_ACQUIRE);
    if (slot) transfer_drain(slot-1);
    if (p_vkDeviceWaitIdle(s_dev)!=VK_SUCCESS) goto fail;
    if (!mesh_enabled && !reuse) {
        for (int i=0;i<2;i++) {
            if (!ac_host_range(ac_vk_window->pixels[i],bytes,ac_window_capacity((unsigned)bytes),
                               &ranges[i].buf,&ranges[i].mem)) {
                ac_free_ranges(ranges);
                break;
            }
        }
    }
    // The optional geometry path reads a full VRAM sheet even in a tiny window.
    VkDeviceSize needed=mesh_enabled && bytes<AC1_VRAM_BYTES ? AC1_VRAM_BYTES : bytes;
    if (!reuse && !ranges[0].buf && !make_staging(needed,&buffer,&staging,&mapped)) goto fail;
    destroy_swapchain();
    if (!reuse) {
        ac_host_release();
        if (read_map) staging_destroy(read_buf,read_mem);
        read_buf=buffer; read_mem=staging; read_map=mapped;
        memcpy(ac_window_range,ranges,sizeof ranges);
        ac_import_capacity=mapped ? 0 : (unsigned)bytes;
    }
    for (int i=0;i<VK_FRAMES;i++) {
        p_vkDestroyImage(s_dev,s_sc_images[i],NULL);
        p_vkFreeMemory(s_dev,unity_mem[i],NULL);
        s_sc_images[i]=images[i];
        unity_mem[i]=memory[i];
    }
    s_sc_extent=(VkExtent2D){w,h};
    ac_window_bytes=(unsigned)bytes;
    ac_history.valid=ac_copy_ok=0;
    fprintf(stdout,"AC1Unity: window Vulkan %ux%u, transfer %s\n",
            w,h,mapped ? "staging" : "shared");
    return;
fail:
    // Keep the current frame and rate-limit retries under memory pressure.
    ac_retry_window_at=SDL_GetTicks()+2000;
    ac_free_ranges(ranges);
    for (int i=0;i<VK_FRAMES;i++) {
        if (images[i]) p_vkDestroyImage(s_dev,images[i],NULL);
        if (memory[i]) p_vkFreeMemory(s_dev,memory[i],NULL);
    }
    fprintf(stderr,"AC1Unity: cannot allocate %ux%u, keeping %ux%u\n",
            w,h,s_sc_extent.width,s_sc_extent.height);
}

// Only populated for the duration of a 24-bit original movie present.
static AC1Movie ac_vk_movie;
extern int ac_unity_movie_filter(void);
static int last_scene_sent;
static unsigned image_count, scene_count, repeat_count, movie_count;
static void unity_publish_movie(int bank) {
    ac_copy_movie(unity,bank,&ac_vk_movie);
    movie_count++;
    last_scene_sent=0;
    __atomic_store_n(&unity->state,AC1_READY,__ATOMIC_RELEASE);
}
static void unity_transfer_count(void) {
    // Count movie banks too. Otherwise starting a movie on a multiple
    // of 240 makes every subsequent movie frame write the same line.
    if ((image_count+scene_count+repeat_count+movie_count)%240==0)
        fprintf(stdout,"AC1 transfer: images=%u scenes=%u reused=%u movies=%u\n",
                image_count,scene_count,repeat_count,movie_count);
}
#ifdef AC1_FMV_WINDOW
#include "host_overlay.h"
extern int ac_unity_film_direct(void);
// The guest scanout is already the exact packed bank that Unity consumes.
// No swap image or fence has been acquired at this point. Keep the normal
// presentation path for overlays, screenshots and outstanding transfers.
static int unity_direct_movie(void) {
    if (!unity || !ac_movie_valid(&ac_vk_movie) || mesh_enabled ||
        !ac_unity_film_direct() || psx_host_ui_capture_active() ||
        psx_host_pause_depth() || host_osd_needs_present() ||
        __atomic_load_n(&transfer_slot,__ATOMIC_ACQUIRE)) return 0;
    int state=__atomic_load_n(&unity->state,__ATOMIC_ACQUIRE);
    int mesh=state==AC1_MESH0 || state==AC1_MESH1;
    if (!mesh && state!=AC1_WRITE0 && state!=AC1_WRITE1) return 0;
    ac_history.valid=ac_overlay=mesh_visible=0;
    unity_publish_movie(state-(mesh ? AC1_MESH0 : AC1_WRITE0));
    ac_wake_channel(unity);
    unity_transfer_count();
    psx_video_telemetry_compose(PSX_VIDEO_VULKAN,s_scale,0,0,s_sc_extent.width,s_sc_extent.height,0,0);
    psx_video_telemetry_present(1);
    host_osd_present_done();
    static unsigned direct_count;
    if (!(direct_count++%480) && getenv("AC1_PRECACHE_STATS"))
        fprintf(stdout,"AC1 direct Vulkan opening banks=%u\n",direct_count);
    return 1;
}
#endif
static void unity_submit(VkCommandBuffer cb,VkImage sc,uint32_t fr,AcSkipView view) {
    int state=__atomic_load_n(&transfer_slot,__ATOMIC_ACQUIRE) ? AC1_IDLE :
        __atomic_load_n(&unity->state,__ATOMIC_ACQUIRE);
    int wants_mesh=state==AC1_MESH0 || state==AC1_MESH1;
    int requested=wants_mesh || state==AC1_WRITE0 || state==AC1_WRITE1;
    int bank=state-(wants_mesh ? AC1_MESH0 : AC1_WRITE0);
    int movie=ac_movie_valid(&ac_vk_movie);
    int scene=!movie && wants_mesh && mesh_enabled && mesh_visible && mesh_last.count;
    int repeat=scene && last_scene_sent==mesh_last.serial;
    const AcSkipTiming timing=ac_skip_timing();
    const int blocked=ac_overlay || (view.mode==1 && ac_generated) || wants_mesh || movie;
    if (!timing.period || blocked) ac_history.valid=0;
    else if (requested && ac_skip_unchanged(&ac_history,view,timing,
             SDL_GetPerformanceCounter(),VRAM_H,bank,ac_copy_ok,0)) {
        ac_skip_event(AC_SKIP_VULKAN,timing.turbo);
        repeat=1;
    }
    if (requested && !repeat && !movie) {
        VkBufferImageCopy copy={0};
        copy.imageSubresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        copy.imageSubresource.layerCount=1;
        if (scene) {
            img_to(cb,s_raw_img,&s_raw_layout,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            copy.imageExtent=(VkExtent3D){VRAM_W,VRAM_H,1};
            p_vkCmdCopyImageToBuffer(cb,s_raw_img,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,read_buf,1,&copy);
            img_to(cb,s_raw_img,&s_raw_layout,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        } else {
            img_barrier(cb,sc,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                        VK_ACCESS_MEMORY_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT,
                        VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT);
            copy.imageExtent=(VkExtent3D){s_sc_extent.width,s_sc_extent.height,1};
            // One outstanding fence protects the requested bank. The other
            // bank stays available for Unity to upload without a new lock.
            if (ac_host_buffer) copy.bufferOffset=(VkDeviceSize)bank*AC1_BYTES;
            const VkBuffer target=ac_bank_buffer(bank);
            p_vkCmdCopyImageToBuffer(cb,sc,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                     target ? target : read_buf,1,&copy);
        }
        VkMemoryBarrier b={VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        b.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
        b.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        p_vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                               0,1,&b,0,NULL,0,NULL);
    }
    p_vkEndCommandBuffer(cb);
    VkSubmitInfo si={VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount=1;
    si.pCommandBuffers=&cb;
    VkResult result=p_vkQueueSubmit(s_queue,1,&si,s_fence[fr]);
    if (result!=VK_SUCCESS) ac_history.valid=0;
    if (requested && result==VK_SUCCESS) {
        if (movie) {
            unity_publish_movie(bank);
        } else if (repeat) {
            repeat_count++;
            __atomic_store_n(&unity->state,AC1_REPEAT,__ATOMIC_RELEASE);
        } else {
            AC1Scene *dst=&unity->scene[bank];
            dst->count=0;
            if (!scene && ac_window_bytes) ac_window_format(dst,s_sc_extent.width,s_sc_extent.height);
            if (scene) {
                // Copy batch data while the GPU is finishing the texture read.
                memcpy(dst,&mesh_last,6*sizeof(int));
                memcpy(dst->vertex,mesh_last.vertex,dst->count*sizeof(dst->vertex[0]));
            }
            last_scene_sent=scene ? mesh_last.serial : 0;
            if (scene) scene_count++; else image_count++;
            if (transfer_async) {
                pthread_mutex_lock(&transfer_lock);
                transfer_bank=bank;
                transfer_scene=scene;
                __atomic_store_n(&transfer_slot,(int)fr+1,__ATOMIC_RELEASE);
                pthread_cond_signal(&transfer_change);
                pthread_mutex_unlock(&transfer_lock);
            } else {
                result=transfer_copy(fr,bank,scene);
                __atomic_store_n(&unity->state,result==VK_SUCCESS ? AC1_READY : AC1_REPEAT,__ATOMIC_RELEASE);
            }
        }
        if (movie || repeat || !transfer_async) ac_wake_channel(unity);
        unity_transfer_count();
    }
    psx_video_telemetry_compose(PSX_VIDEO_VULKAN,s_scale,0,0,s_sc_extent.width,s_sc_extent.height,0,0);
    psx_video_telemetry_present(result==VK_SUCCESS);
    mesh_visible=0;
    s_frame_idx++;
}
