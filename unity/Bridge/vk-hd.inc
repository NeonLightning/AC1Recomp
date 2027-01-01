// The pack decoder owns CPU images. The renderer owns immutable GPU copies.
// Slot zero is a valid descriptor for batches using only the native VRAM.
#include "gpu_hd_textures.h"
#define UNITY_HD_MAX 512
typedef struct {
    uint64_t generation,key,last_use;
    uint32_t width,height,levels;
    size_t bytes;
    VkImage img;
    VkDeviceMemory mem;
    VkImageView view;
    VkDescriptorSet set;
} UnityHD;
static UnityHD hd[UNITY_HD_MAX+1];
static unsigned hd_count, hd_batch, hd_last;
static uint64_t hd_clock;
static int hd_rect[4],hd_mode;
static size_t hd_bytes;

static void hd_clear(void) {
    for(unsigned i=1;i<=hd_count;i++)
        release_image(&hd[i].img,&hd[i].mem,&hd[i].view);
    hd_count=hd_batch=hd_bytes=hd_mode=hd_last=0;
    hd_clock=0;
}
static int hd_descriptor(unsigned i,VkImageView view) {
    if (!hd[i].set) {
        VkDescriptorSetAllocateInfo ai={VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool=s_dpool;
        ai.descriptorSetCount=1;
        ai.pSetLayouts=&s_dsl_blit;
        if (p_vkAllocateDescriptorSets(s_dev,&ai,&hd[i].set)!=VK_SUCCESS) return 0;
    }
    VkDescriptorImageInfo info={s_samp,view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet wr={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    wr.dstSet=hd[i].set; wr.descriptorCount=1;
    wr.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; wr.pImageInfo=&info;
    p_vkUpdateDescriptorSets(s_dev,1,&wr,0,NULL);
    return 1;
}
// Cache lookup and upload are consecutive on the render thread. Check the
// most recent match first, including when switching between native and HD.
static unsigned hd_find(uint64_t key,uint64_t generation) {
    if (hd_last && hd[hd_last].key==key && hd[hd_last].generation==generation)
        return hd_last;
    for (unsigned i=1;i<=hd_count;i++)
        if (hd[i].key==key && hd[i].generation==generation) return hd_last=i;
    return 0;
}
static int hd_cached(uint64_t key,uint64_t generation,uint32_t *width,uint32_t *height) {
    unsigned i=hd_find(key,generation);
    if (!i) return 0;
    *width=hd[i].width;
    *height=hd[i].height;
    return 1;
}
static void hd_make_room(size_t bytes,uint64_t generation) {
    const size_t budget=256u*1024*1024;
    if (hd_count<UNITY_HD_MAX && hd_bytes+bytes<=budget) return;

    // Finish commands referencing these descriptors before reusing any slot.
    // Leave headroom for a few more uploads to amortize the fence.
    flush_tex_batch();
    gpu_sync();
    hd_batch=hd_last=hd_mode=0;
    const unsigned slots=hd_count==UNITY_HD_MAX ? UNITY_HD_MAX-UNITY_HD_MAX/16 : hd_count;
    const size_t target=hd_bytes+bytes>budget ? budget-budget/16 : budget;
    while (hd_count && (hd_count>slots || hd_bytes+bytes>target)) {
        unsigned oldest=1;
        for (unsigned j=2;j<=hd_count;j++) {
            // Model IDs have their own generation. Alternating a model and
            // a pack must not make the other family look like a stale pack.
            if (generation!=UINT64_MAX && hd[j].generation!=UINT64_MAX &&
                hd[j].generation!=generation) { oldest=j; break; }
            if (hd[j].last_use<hd[oldest].last_use) oldest=j;
        }
        UnityHD *victim=&hd[oldest];
        hd_bytes-=victim->bytes;
        release_image(&victim->img,&victim->mem,&victim->view);
        // Move the tail with its descriptor. Recycle the released descriptor
        // on the next upload instead of allocating another set from the pool.
        VkDescriptorSet reusable=victim->set;
        if (oldest!=hd_count) *victim=hd[hd_count];
        memset(&hd[hd_count],0,sizeof hd[hd_count]);
        hd[hd_count--].set=reusable;
    }
}
static void hd_transition(VkCommandBuffer cb, VkImage image, unsigned level,
                          VkImageLayout from, VkImageLayout to) {
    VkImageMemoryBarrier b={VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    VkPipelineStageFlags src,dst;
    layout_access(from,&b.srcAccessMask,&src);
    layout_access(to,&b.dstAccessMask,&dst);
    b.image=image; b.oldLayout=from; b.newLayout=to;
    b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
    b.subresourceRange=(VkImageSubresourceRange){VK_IMAGE_ASPECT_COLOR_BIT,level,1,0,1};
    p_vkCmdPipelineBarrier(cb,src,dst,0,0,NULL,0,NULL,1,&b);
}
static void hd_finish_upload(VkCommandBuffer cb,VkImage image,unsigned levels,int w,int h) {
    for (unsigned level=1;level<levels;++level) {
        hd_transition(cb,image,level-1,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        hd_transition(cb,image,level,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkImageBlit blit={0};
        blit.srcSubresource=(VkImageSubresourceLayers){VK_IMAGE_ASPECT_COLOR_BIT,level-1,0,1};
        blit.dstSubresource=(VkImageSubresourceLayers){VK_IMAGE_ASPECT_COLOR_BIT,level,0,1};
        blit.srcOffsets[1]=(VkOffset3D){w,h,1};
        w/=2; h/=2;
        blit.dstOffsets[1]=(VkOffset3D){w,h,1};
        p_vkCmdBlitImage(cb,image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,image,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&blit,VK_FILTER_LINEAR);
        hd_transition(cb,image,level-1,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    hd_transition(cb,image,levels-1,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}
static unsigned hd_upload(const GpuHdTextureImage *a) {
    unsigned hit=hd_find(a->cache_key,a->generation);
    if (hit) {
        hd[hit].last_use=++hd_clock;
        return hit;
    }
    size_t bytes=(size_t)a->width*a->height*4;
    if (!a->rgba || !bytes || bytes>128u*1024*1024 || !a->source_width || !a->source_height) return 0;
    unsigned levels=1;
    VkFormatProperties fp;
    p_vkGetPhysicalDeviceFormatProperties(s_phys,VK_FORMAT_R8G8B8A8_UNORM,&fp);
    VkFormatFeatureFlags need=VK_FORMAT_FEATURE_BLIT_SRC_BIT|VK_FORMAT_FEATURE_BLIT_DST_BIT|
                              VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    if (a->generation!=UINT64_MAX && a->alpha_mode!=5 && (fp.optimalTilingFeatures&need)==need) {
        for (unsigned w=a->width,h=a->height;levels<4 && !((w|h)&1);++levels) {
            w/=2; h/=2; bytes+=(size_t)w*h*4;
        }
    }
    hd_make_room(bytes,a->generation);
    unsigned i=hd_count+1;
    UnityHD *t=hd+i;
    if (!make_image_levels(levels,VK_FORMAT_R8G8B8A8_UNORM,a->width,a->height,
        VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT|(levels>1?VK_IMAGE_USAGE_TRANSFER_SRC_BIT:0),VK_IMAGE_ASPECT_COLOR_BIT,
        &t->img,&t->mem,&t->view)) return 0;
    VkBuffer b; VkDeviceMemory m; void* map;
    if (!hd_descriptor(i,t->view) || !make_staging((size_t)a->width*a->height*4,&b,&m,&map)) {
        release_image(&t->img,&t->mem,&t->view);
        return 0;
    }
    for(unsigned y=0;y<a->height;y++)
        memcpy((uint8_t*)map+(size_t)y*a->width*4,a->rgba+(size_t)y*a->stride,a->width*4);
    VkCommandBuffer cb=begin_oneshot();
    if (!cb) {
        free_staging(b,m);
        release_image(&t->img,&t->mem,&t->view);
        return 0;
    }
    VkImageLayout layout=VK_IMAGE_LAYOUT_UNDEFINED;
    img_to(cb,t->img,&layout,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy region={0};
    region.imageSubresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount=1;
    region.imageExtent=(VkExtent3D){a->width,a->height,1};
    p_vkCmdCopyBufferToImage(cb,b,t->img,layout,1,&region);
    hd_finish_upload(cb,t->img,levels,a->width,a->height);
    t->levels=levels;
    end_oneshot(cb);
    defer_staging(b,m);
    t->generation=a->generation; t->key=a->cache_key;
    t->width=a->width; t->height=a->height; t->bytes=bytes;
    t->last_use=++hd_clock;
    hd_last=i;
    hd_bytes+=bytes;
    if (!hd_count) fprintf(stdout,"AC1Unity: Vulkan HD replacement uploaded %ux%u\n",a->width,a->height);
    return ++hd_count;
}
#if defined(__linux__) && defined(PSX_COMBAT_WAIT) && defined(PSX_HAVE_VULKAN) && defined(PSX_NO_DEBUG_TOOLS)
#define AC1_VK_FRAME_GUARD 1
// A full readback establishes a common starting image. Only defer
// subsequent reads while GPU drawing is confined to the two 320x240
// buffers. CLUTs and texture pages are allowed to alias those buffers.
static int ac_vk_frame_known, ac_vk_frame_deferred;
static int ac_vk_frame_bounds(int x1,int y1,int x2,int y2) {
    return x1>=0 && y1>=0 && x1<=x2 && y1<=y2 && x2<320 && y2<480;
}
// A clip change by itself never changes a pixel. Use the same clipped
// primitive and blit bounds as the pack pass. Never wait inside a flush.
static void ac_vk_frame_write(int x1,int y1,int x2,int y2) {
    if (ac_vk_frame_known && x1<=x2 && y1<=y2 && !ac_vk_frame_bounds(x1,y1,x2,y2))
        ac_vk_frame_known=0;
}
static int ac_vk_frame_query(uint16_t page,uint16_t cx,uint16_t cy) {
    const unsigned depth=(page>>7)&3u;
    const unsigned x=(page&15u)*64u;
    // Wrapped pages cannot read wrapped CPU texels. Duck rejects such
    // pages before lookup, Beetle matches upload metadata, and composition
    // rejects an out-of-range last word. A wrapping palette still matters.
    if (depth>2 || x<320) return 1;
    return depth<2 && cy<480 && (cx<320 || cx+(depth ? 256u : 16u)>1024);
}
#endif
static void hd_bind(unsigned i, const GpuHdTextureImage *a) {
    int rect[]={a->origin_u,a->origin_v,(int)a->source_width,(int)a->source_height};
    if (hd_batch!=i || (i && (hd_mode!=a->alpha_mode || memcmp(rect,hd_rect,sizeof rect)))) {
        flush_tex_batch();
        hd_batch=i; hd_mode=i?a->alpha_mode:0;
        memcpy(hd_rect,rect,sizeof rect);
    }
}

#define PSX_VK_MODEL_ALBEDO 1
static int hd_select_model(uint64_t image, float *du, float *dv) {
    // The optional Unity mesh mirror cannot carry a host image binding.
    if (!image || mesh_enabled) return 0;
    // Model keys are never reused. A resident GPU copy can finish the
    // queued draw without locking the CPU registry for each triangle.
    GpuHdTextureImage a={0};
    unsigned i=hd_find(image,UINT64_MAX);
    if (i) {
        hd[i].last_use=++hd_clock;
        a.width=hd[i].width;
        a.height=hd[i].height;
        a.source_width=a.source_height=256;
        a.alpha_mode=2;
    } else {
        if (!gr_acquire_model_image(image,&a)) return 0;
        if (a.cache_key==image && a.generation==UINT64_MAX && a.alpha_mode==2 &&
            !a.origin_u && !a.origin_v && a.source_width==256 && a.source_height==256 &&
            a.width && a.height && a.stride/4>=a.width)
            i=hd_upload(&a);
    }
    if (i) {
        *du=128.0f/a.width;
        *dv=128.0f/a.height;
        hd_bind(i,&a);
    }
    if (a.lease) gr_release_model_image(&a);
    return i!=0;
}

static void hd_select(uint16_t page,uint16_t cx,uint16_t cy,const int *limits,int semi) {
#ifdef AC1_VK_FRAME_GUARD
    if (ac_vk_frame_deferred && (!ac_vk_frame_known || ac_vk_frame_query(page,cx,cy)))
        ensure_cpu();
#endif
    GpuHdTextureImage a={0};
    unsigned i=0;
    if (gpu_hd_textures_replacements_enabled() &&
        gpu_hd_textures_acquire_cached_draw(page,cx,cy,limits,
            s_tw_mask_x|(s_tw_mask_y<<5)|(s_tw_off_x<<10)|(s_tw_off_y<<15),semi>=0,&a,hd_cached)) {
        i=hd_upload(&a);
        if (i) gpu_hd_textures_note_applied();
    }
    hd_bind(i,&a);
    if(a.lease) gpu_hd_textures_release_image(&a);
}
