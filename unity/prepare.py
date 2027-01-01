"""Apply the Unity changes to a clean, staged SDK before user compilation."""
from pathlib import Path
import shutil
import sys

project=Path(__file__).resolve().parent

def patch(source,src,windows=False):
    out=src.parent
    code = src.read_text()
    def change(old, new):
        nonlocal code
        if old not in code: raise ValueError(f"Check {src}: missing {old}")
        code = code.replace(old, new)
    if src.name == 'debug_server.c':
        # Keep a requested census setting through detach and reconnect.
        # Only the passive AC1 release recorder follows the quiet flag.
        for value in (0, 1):
            call = f'gpu_ws_census_set({value}); send_fmt'
            if code.count(call) != 1:
                raise ValueError(f'Check draw census control in {src}')
            change(call, f'ac1_census_command({value}); send_fmt')
        marker = 'static void handle_ws_census(int id, const char *json)'
        change(marker, '''/* Explicit AC1 draw history controls. */
#if defined(PSX_NO_DEBUG_TOOLS) && defined(PSX_QUIET_DISPLAY_HISTORY) && PSX_QUIET_DISPLAY_HISTORY
static int ac1_census_manual;
static void ac1_census_command(int on) {
    ac1_census_manual = 1;
    gpu_ws_census_set(on);
}
#else
#define ac1_census_command gpu_ws_census_set
#endif
''' + marker)
        # Omit the passive write ring and fingerprint during offline
        # play without a debugger, tracing ranges, or a recorder.
        change('static void history_record_live_write(', '''int ac1_unity_quiet_writes;
#if defined(PSX_NO_DEBUG_TOOLS) && defined(PSX_QUIET_DISPLAY_HISTORY) && PSX_QUIET_DISPLAY_HISTORY
_Atomic int ac1_quiet_gl_history;
#endif
int ac1_unity_history_mode(int offline) {
    if (s_debug_write_interest_dirty) debug_server_write_interest_rebuild();
    ac1_unity_quiet_writes = offline && s_listen == SOCK_INVALID && !getenv("PSX_WTRACE_BOOT_RANGES") &&
                         s_rec_frame < 0;
#if defined(PSX_NO_DEBUG_TOOLS) && defined(PSX_QUIET_DISPLAY_HISTORY) && PSX_QUIET_DISPLAY_HISTORY
    atomic_store_explicit(&ac1_quiet_gl_history, ac1_unity_quiet_writes, memory_order_relaxed);
    /* Pause the optional primitive history only. Leave scene classification
     * and any active diagnostic session (including manual switches) alone. */
    static int census_paused;
    const int pause_census = ac1_unity_quiet_writes && !g_ls_mode && !g_ls_replay_active &&
        !g_ds_recording && !g_ram_read_watch_active && !g_psx_render_pass_active;
    if (!ac1_census_manual && pause_census != census_paused) {
        gpu_ws_census_set(!pause_census);
        census_paused = pause_census;
    }
#endif
    return ac1_unity_quiet_writes;
}
static void history_record_live_write(''')
        change('    fp_record_write(phys, new_val, g_debug_last_store_pc);',
               """    if (ac1_unity_quiet_writes && !s_debug_write_interest_dirty && s_rec_frame < 0) {
        psx_fp_note_quiet(&s_fp);
    } else {
    fp_record_write(phys, new_val, g_debug_last_store_pc);""")
        change("    wtrace_all_record(phys, new_val, width);",
               "    wtrace_all_record(phys, new_val, width);\n    }")
    if src.name == 'mod_runtime.cpp':
        # Use the main runtime's existing offline dependency decision for
        # synchronous commits too. Preserve required disc policy, netplay,
        # disc-targeted mods and any resource that needs media preparation.
        change('    const bool need_hash = !save_selection || disc_path != s.disc_path;',
               """    inputs.disc_independent = save_selection && !psx_mod_netplay_is_active() &&
        session_plan_fp().empty() && offline_disc_independent(s);
    const bool need_hash = !inputs.disc_independent &&
        (!save_selection || disc_path != s.disc_path || s.disc_sha256.empty());
    if (inputs.disc_independent)
        fprintf(stdout,"AC1Unity: offline mods independent of disc content\\n");""")
    if src.name == 'main.cpp':
        if not windows:
            change('#if defined(PSX_TURBO_WAIT_HEADER) && !defined(PSX_COSIM) && !defined(PSX_OBSERVATION_TIME)',
                   '#if (defined(PSX_TURBO_WAIT_HEADER) || defined(PSX_COMBAT_WAIT)) && !defined(PSX_COSIM) && !defined(PSX_OBSERVATION_TIME)')
        change('#include "fast_forward.h"', '''#include "fast_forward.h"
extern "C" int ac1_unity_history_mode(int);
extern "C" { int ac1_mission_wait = 0; }''')
        change('    if (g_turbo_wait_sites)\n        psx_idle_turbo_wait(manual_turbo_requested &&', '''    static const bool full_history = std::getenv("AC1_FULL_TRACE") != nullptr;
    const bool quiet = ac1_unity_history_mode(!sio1_link_active && !full_history &&
        !psx_netplay_active() && !psx_selfcheck_resim_active());
#ifdef PSX_MASTER_WAIT
    static const bool master_wait_allowed=!std::getenv("PSX_IDLE_SKIP") && !std::getenv("PSX_IDLE_SKIP_EXT");
    ac1_mission_wait = quiet && master_wait_allowed && ac_analog_layout == &AcAnalog::moa &&
        !psx_selfcheck_input_locked() && !psx_start_consumer_enabled() &&
        !g_turbo_wait_sites && !fmv_skip_active && !turbo_loads_active &&
        !gpu_display_is_depth24() && !AcPreload::loadingStatus() &&
        AcPreload::Combat::master(ac_preload_revision) &&
        AcPreload::mountedRevision()==ac_preload_revision ? int(ac_preload_revision) : 0;
#if defined(__linux__) && defined(PSX_COMBAT_WAIT) && defined(PSX_HAVE_VULKAN) && defined(PSX_NO_DEBUG_TOOLS)
    // A manual hold or toggle may defer the redundant mirror read. Keep
    // normal cadence, automatic loader acceleration and FMVs unchanged.
    ac_moa_copy_turbo = manual_turbo_requested && ac1_mission_wait == int(AcPreload::Combat::moa1);
#endif
#elif defined(PSX_COMBAT_WAIT)
    // A verified serial and the measured loop signatures are both required.
    // PP has no generic turbo sites. Retain its verified timer waits during
    // manual fast-forward only while the player is in a live fight. The timer
    // hook still checks interrupts and deadlines on each candidate loop.
    static const bool wait_allowed=!std::getenv("PSX_IDLE_SKIP") && !std::getenv("PSX_IDLE_SKIP_EXT");
    ac1_mission_wait = quiet && wait_allowed && ac_analog_layout == &AcAnalog::pp &&
        !psx_selfcheck_input_locked() && !psx_start_consumer_enabled() &&
        (!manual_turbo_requested
#if defined(__linux__) && defined(PSX_HAVE_VULKAN) && defined(PSX_NO_DEBUG_TOOLS)
         || (!g_turbo_wait_sites && !fmv_skip_active && !turbo_loads_active &&
             !gpu_display_is_depth24() && ac_pp_draws_combat())
#endif
        );
#else
    ac1_mission_wait = quiet && g_turbo_wait_sites && !manual_turbo_requested;
#endif
    if (g_turbo_wait_sites)
        // Reuse AC1's audited read-only movie queue poll at normal speed.
        // The detector advances whole iterations before the device deadline.
        // Leave the wall pacer, disc timing and audio sink at normal speed.
        psx_idle_turbo_wait((manual_turbo_requested ||
                            (quiet && gpu_display_is_depth24() && mdec_recently_active(8))) &&''')
        # Keep the native Select+L3 shortcut. Also respect the hub's Menu binding.
        change('static int runtime_menu_chord_down(void) {', '''static int runtime_menu_chord_down(void) {
    static const int binding = []() {
        const char* value = std::getenv("AC1_UNITY_MENU_PAD");
        return value ? normalize_hotkey_pad_binding(std::atoi(value), 0) : 0;
    }();
    if (binding && p1_host_present() && psx_hotkey_pad_down(binding, 0,
        SDL_CONTROLLER_BUTTON_BACK, p1_host_button_down, p1_host_axis_value, nullptr))
        return 1;''')
    if src.name == 'gpu_hd_textures.cpp' and not windows:
        # Pixel-identical expansion and aligned replacement assembly.
        anchor='std::shared_ptr<Composition> compose('
        change(anchor,'#ifdef AC1_FMV_WINDOW\n'+(project/'Bridge/ac_composite.inc').read_text()+'#endif\n'+anchor)
        change('    for (uint32_t y = 0; y < height; ++y) for (uint32_t x = 0; x < width; ++x)\n        native_pixel(query, palette, query.u_first + (static_cast<uint64_t>(x) * 2 + 1) * native_width / (width * 2u),\n            query.v_first + (static_cast<uint64_t>(y) * 2 + 1) * native_height / (height * 2u),\n            result->rgba.data() + (static_cast<size_t>(y) * width + x) * 4);\n','#ifdef AC1_FMV_WINDOW\n    ac_expand_native(query, palette, width, height, result->rgba.data());\n#else\n    for (uint32_t y = 0; y < height; ++y) for (uint32_t x = 0; x < width; ++x)\n        native_pixel(query, palette, query.u_first + (static_cast<uint64_t>(x) * 2 + 1) * native_width / (width * 2u),\n            query.v_first + (static_cast<uint64_t>(y) * 2 + 1) * native_height / (height * 2u),\n            result->rgba.data() + (static_cast<size_t>(y) * width + x) * 4);\n#endif\n')
        aligned='        const int x0 = std::clamp(static_cast<int>(std::floor((match.clip_u - query.u_first)'
        change(aligned,'#ifdef AC1_FMV_WINDOW\n        if (ac_place_aligned(query, match, image, width, height, result->rgba.data())) continue;\n#endif\n'+aligned)
        site='extern "C" void gpu_hd_textures_begin_copy('
        change(site,"""// An exact self-copy invalidates metadata, but has no new pixel data.
#if defined(PSX_COMBAT_WAIT) && defined(PSX_HAVE_VULKAN) && defined(PSX_NO_DEBUG_TOOLS)
extern "C" int ac_hd_copy_metadata_only(void) {
    if (!session || !session->duck || !native_vram || session->dump ||
        !session->replacements || session->copy_pending) return 0;
    DuckTextureConfig cfg{};
    duck_texture_pack_get_config(session->duck, &cfg);
    return !cfg.convert_copies_to_writes;
}
#endif
"""+site)
    if src.name == 'gpu_render.c' and not windows:
        # PP issues an unmasked two-word copy onto itself on each alternating
        # framebuffer. Keep the GP0 operation, both metadata callbacks, mask
        # checks and normal GPU ordering. Only pixel consumers need a mirror.
        first="""    if (g_effective == GR_BACKEND_VULKAN) g_b->vram_read(0,0);
    gpu_hd_textures_begin_copy(sx,sy,dx,dy,w,h);
    g_b->copy_rect(sx, sy, dx, dy, w, h);
    if (g_effective == GR_BACKEND_VULKAN) g_b->vram_read(0,0);"""
        change(first,"""    int sync_copy=g_effective==GR_BACKEND_VULKAN;
#if defined(__linux__) && defined(PSX_COMBAT_WAIT) && defined(PSX_HAVE_VULKAN) && defined(PSX_NO_DEBUG_TOOLS)
    if (sync_copy && sx==0 && sy==0 && dx==0 && dy==0 && w==2 && h==1) {
        extern int ac_vk_plain_frame_copy(void);
        extern int ac_hd_copy_metadata_only(void);
        if (ac_hd_copy_metadata_only() && ac_vk_plain_frame_copy()) sync_copy=0;
    }
#endif
    if (sync_copy) g_b->vram_read(0,0);
    gpu_hd_textures_begin_copy(sx,sy,dx,dy,w,h);
    g_b->copy_rect(sx, sy, dx, dy, w, h);
    if (sync_copy) g_b->vram_read(0,0);""")
    if src.name == 'gpu_vk_renderer.c' and not windows:
        # The normal cache owns these pipelines. Prepare only the opening
        # draw states we measured, before the animation and audio clocks.
        # On a failed prime, let normal first use retry with its usual checks.
        target='    if (!create_render_targets()) return 0;'
        change(target,target+r"""
#if defined(__linux__) && defined(AC1_FMV_WINDOW) && defined(PSX_NO_DEBUG_TOOLS)
    const char *warm=getenv("AC1_VK_WARMUP");
    if (unity && s_ready && (!warm || strcmp(warm,"0"))) {
        // Plain and alpha-masked texture draws, plain triangles, and the
        // two texture blend modes at the handoff from movie to title.
        static const int keys[][5] = {
            {1,0,0,0,0}, {1,0,0,0,1}, {0,0,0,0,0}, {1,0,1,0,0}, {1,0,2,0,0}
        };
        const uint64_t began=SDL_GetPerformanceCounter();
        unsigned prepared=0;
        for (unsigned i=0; i<sizeof(keys)/sizeof(keys[0]); ++i) {
            const int *k=keys[i];
            if (!get_pipeline(k[0],k[1],k[2],k[3],k[4])) break;
            ++prepared;
        }
        fprintf(stderr,"[Vulkan] Unity pipelines ready %u/%u in %.2f ms\n",prepared,
                (unsigned)(sizeof(keys)/sizeof(keys[0])),
                (SDL_GetPerformanceCounter()-began)*1000.0/SDL_GetPerformanceFrequency());
    }
#endif""")
        area='static void vkb_set_draw_area(int x1, int y1, int x2, int y2) {'
        # Only move the existing queue-idle recycle when a previous frame
        # fence has completed. Pool ownership, reset and the hard cap stay
        # with gpu_sync and submit_for_scanout. Never reset mid-recording.
        change(area,area+"""
#if defined(PSX_NO_DEBUG_TOOLS)
    if (s_work_submissions >= 24 && s_work_submissions < 32 && !s_work_cb &&
        !s_tcount && !s_vcount && unity && s_ready && s_ctx_ok && s_frame_idx) {
        static uint32_t checked;
        if (checked != s_frame_idx) {
            checked = s_frame_idx;
            const char *mode=getenv("AC1_VK_EARLY_RECYCLE");
            VkFence fence = s_fence[(s_frame_idx-1)%VK_FRAMES];
            if (mode && !strcmp(mode,"1") && fence && p_vkGetFenceStatus &&
                p_vkGetFenceStatus(s_dev,fence)==VK_SUCCESS)
                gpu_sync();
        }
    }
#endif""")
        site='static void vkb_set_mask_bits(int s, int c) {'
        change(site,"""#ifdef AC1_VK_FRAME_GUARD
int ac_vk_plain_frame_copy(void) {
#if defined(PSX_MASTER_WAIT)
    extern int ac_moa_draws_combat(void);
    const char *mode=getenv("AC1_MOA_VK_COPY");
    if (!mode) mode="1";
#else
    extern int ac_pp_draws_combat(void);
    const char *mode=getenv("AC1_VK_HD_COPY");
#endif
    if (ac_vk_frame_known && mode && !strcmp(mode,"1") && unity && s_ready && s_ctx_ok && s_vram &&
           !s_mask_set && !s_mask_check && s_da_x1==0 && s_da_x2==319 &&
           (s_da_y1==0 || s_da_y1==240) && s_da_y2==s_da_y1+239 &&
           !gpu_display_is_depth24() &&
#if defined(PSX_MASTER_WAIT)
           ac_moa_draws_combat()
#else
           ac_pp_draws_combat()
#endif
    ) {
        ac_vk_frame_deferred=1;
        return 1;
    }
    return 0;
}
#endif
"""+site)
        key='    free_staging(buf, mem);\n    s_gpu_dirty = 0;'
        change(key,key+"""
#ifdef AC1_VK_FRAME_GUARD
    ac_vk_frame_deferred=0;
    ac_vk_frame_known=1;
#endif""")
        for coords in ('x0, y0, x1, y1','bx0, by0, bx1, by1'):
            key='rect_add(&s_pack_dirty, '+coords+');'
            change(key,key+'\n#ifdef AC1_VK_FRAME_GUARD\n    ac_vk_frame_write('+coords+');\n#endif')
        key='    if (mark_pack) rect_add(&s_pack_dirty, x, y, x + w - 1, y + h - 1);'
        change(key,key+"""
#ifdef AC1_VK_FRAME_GUARD
    if (mark_pack) ac_vk_frame_write(x,y,x+w-1,y+h-1);
#endif""")
        key='static void vkb_init(uint16_t *vram) {'
        change(key,key+"""
#ifdef AC1_VK_FRAME_GUARD
    ac_vk_frame_known=ac_vk_frame_deferred=0;
#endif
   """)
        for key in ('    up_add_transfer(0, 0, VRAM_W, VRAM_H);',
                    '    if (psx_netplay_active()) {\n        s_gpu_dirty = 0;'):
            change(key,key+"""
#ifdef AC1_VK_FRAME_GUARD
    ac_vk_frame_known=ac_vk_frame_deferred=0;
#endif""")
    if src.name == 'gpu_vk_renderer.c':
        # Enable host import only for a compatible direct AC1 surface. The
        # extension is optional, even when enumeration reports it available.
        change('static int create_device(void) {', '#include "vk-host.inc"\nstatic int create_device(void) {')
        change('const char *dev_exts[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };',
               '''const char *dev_exts[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME, VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME };
    ac_host_enabled=ac_host_supported();''')
        change('ci.enabledExtensionCount = 1; ci.ppEnabledExtensionNames = dev_exts;',
               'ci.enabledExtensionCount = 1+ac_host_enabled; ci.ppEnabledExtensionNames = dev_exts;')
        change('''    if (p_vkCreateDevice(s_phys, &ci, NULL, &s_dev) != VK_SUCCESS)
        return vk_die("vkCreateDevice failed");''',
               '''    if (p_vkCreateDevice(s_phys, &ci, NULL, &s_dev) != VK_SUCCESS) {
        if (!ac_host_enabled) return vk_die("vkCreateDevice failed");
        ac_host_enabled=0;
        ci.enabledExtensionCount=1;
        if (p_vkCreateDevice(s_phys, &ci, NULL, &s_dev) != VK_SUCCESS)
            return vk_die("vkCreateDevice failed");
    }''')
        # Give Vulkan room for several accelerated guest frames before
        # recycling descriptors and vertex storage on the single queue.
        change('#define BLIT_DESC_RING 64','#define BLIT_DESC_RING 256')
        change('#define VK_VBUF_VERTS 65536','#define VK_VBUF_VERTS 131072')
        change('#define VK_TBUF_VERTS 98304','#define VK_TBUF_VERTS 393216')
        change('s_work_submissions >= 8','s_work_submissions >= 32')
        change('#define STAGING_CACHE_MAX 48','#define STAGING_CACHE_MAX 96')
        # Keep the same queue retirement rule. An idle undersized slot is
        # replaceable only after its successor was mapped successfully.
        staging = '/* Host-visible staging buffer (TRANSFER_SRC). */'
        change(staging, '''/* Menu uploads can fill every slot with tiny buffers. When the next
 * transfer outgrows them, adopt the successful allocation in the smallest
 * retired slot. A busy entry belongs to a live draw, readback or persistent
 * image and is never a victim. Larger one-off transfers remain transient. */
static int ac_staging_slot(const StagingCacheEntry *entries, int count,
                           VkDeviceSize bytes, int can_grow) {
    int victim = -1;
    for (int i = 0; i < count; ++i) {
        const StagingCacheEntry *e = &entries[i];
        if (e->busy) continue;
        if (!e->buf) return i;
        if (can_grow && bytes <= 512u * 1024u && e->size < bytes &&
            (victim < 0 || e->size < entries[victim].size))
            victim = i;
    }
    return victim;
}

''' + staging)
        change('    p_vkBindBufferMemory(s_dev, *buf, *mem, 0);',
               '''    if (p_vkBindBufferMemory(s_dev, *buf, *mem, 0) != VK_SUCCESS) {
        p_vkDestroyBuffer(s_dev, *buf, NULL);
        p_vkFreeMemory(s_dev, *mem, NULL);
        return 0;
    }''')
        change('''    for (int i = 0; i < STAGING_CACHE_MAX; ++i) {
        if (!s_staging_cache[i].buf) {
            s_staging_cache[i].buf = *buf;
            s_staging_cache[i].mem = *mem;
            s_staging_cache[i].size = bytes;
            s_staging_cache[i].map = *map;
            s_staging_cache[i].busy = 1;
            break;
        }
    }
''', '''    /* Allocate, bind and map before retiring anything. A failed allocation
     * leaves the original cache and all in-flight handles unchanged. */
    const int slot = ac_staging_slot(s_staging_cache, STAGING_CACHE_MAX, bytes,
                                     unity && s_ready && s_ctx_ok);
    if (slot >= 0) {
        StagingCacheEntry *entry = &s_staging_cache[slot];
        if (entry->buf) staging_destroy(entry->buf, entry->mem);
        entry->buf = *buf;
        entry->mem = *mem;
        entry->size = bytes;
        entry->map = *map;
        entry->busy = 1;
    }
''')
        # Unity reads both staging and vertex buffers on the CPU. Prefer
        # cached coherent memory over the first (often write-combined) heap.
        change("mi.memoryTypeIndex = find_mem_type(req.memoryTypeBits,\n        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);",
               """VkMemoryPropertyFlags host_flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    mi.memoryTypeIndex = find_mem_type(req.memoryTypeBits,host_flags | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
    if (mi.memoryTypeIndex==UINT32_MAX)
        mi.memoryTypeIndex = find_mem_type(req.memoryTypeBits,host_flags);""")
        change('    /* Only BGRA swapchains match ARGB8888 LE packing used by host_osd. */',
               '    mesh_visible=0; /* include native OSD when active */\n    /* Only BGRA swapchains match ARGB8888 LE packing used by host_osd. */')
        change('static int create_swapchain(void) {', '#include "offscreen.inc"\nstatic int create_swapchain(void) {')
        cpres='    if (s_cpres_w != src_w || s_cpres_h != src_h || s_cpres_rgba != rgba) {'
        change(cpres,'''#ifdef AC1_FMV_WINDOW
    if (!rgba && unity_direct_movie()) {
        perf_snapshot_present();
        return 1;
    }
#endif
'''+cpres)
        change('s_sc_format = chosen.format;', 's_sc_format = chosen.format;\n    if (unity_create()) return 1;')
        change('    osd_staging_free();       /* host toast', '    if (unity) { destroy_swapchain(); unity_release(); }\n    osd_staging_free();       /* host toast')
        change('VkResult r = p_vkAcquireNextImageKHR', 'if (unity) img_idx = fr; else {\n    VkResult r = p_vkAcquireNextImageKHR')
        change('    p_vkResetFences(s_dev, 1, &s_fence[fr]);', '    }\n    if (unity && __atomic_load_n(&transfer_slot,__ATOMIC_ACQUIRE)==(int)fr+1) transfer_drain(fr);\n    p_vkResetFences(s_dev, 1, &s_fence[fr]);')
        change('    s_perf_cur.geo_flushes++;','    mesh_push(s_vbase,s_vcount,0,s_geo_semi);\n    s_perf_cur.geo_flushes++;')
        change('    s_perf_cur.tex_flushes++;','    mesh_push(s_tbase,s_tcount,1,s_tb_semi);\n    s_perf_cur.tex_flushes++;')
        change('    mesh_visible=0; /* include native OSD when active */',
               '    ac_vk_movie.pixels=NULL; /* use the composited frame for native overlays */\n    mesh_visible=0;')
        change('    if (!present_pixels(pixels, src_w, src_h, linear, force_4_3, 0))',
               """    if (unity && !psx_host_ui_capture_active() && !psx_host_pause_depth())
        ac_vk_movie=(AC1Movie){pixels,src_w,src_h,ac_unity_movie_filter()};
    if (!present_pixels(pixels, src_w, src_h, linear, force_4_3, 0))""")
        change('        vk_renderer_present_blank();\n}\n\nint vk_renderer_present_movie',
               '        vk_renderer_present_blank();\n    ac_vk_movie.pixels=NULL;\n}\n\nint vk_renderer_present_movie')
        change('    vk_osd_blit(cb, sc);','    mesh_finish(held.x,held.y,held.w,held.h,held.mode==1 && !held.force && !psx_host_ui_capture_active() && !psx_host_pause_depth());\n    vk_osd_blit(cb, sc);')
        # Only actual menu render passes alter the image. The callback is
        # installed for the entire session, including ordinary gameplay.
        change('    vk_osd_blit(cb, sc);', """    ac_overlay=psx_host_ui_capture_active() || psx_host_pause_depth();
    vk_osd_blit(cb, sc);""")
        change('    ac_vk_movie.pixels=NULL; /* use the composited frame', '    ac_overlay=1;\n    ac_vk_movie.pixels=NULL; /* use the composited frame')
        change('    menu_draw(cb, img_idx);', """    menu_draw(cb, img_idx);
    if (unity) {
        AcSkipView view={held.mode,held.x,held.y,held.mode==2?s_wide_w:held.w,held.h,
            held.linear,held.mode==2?0:held.force,s_scale,s_aspect_num,s_aspect_den,s_wide_offset};
        unity_submit(cb,sc,fr,view);
        return;
    }""")
        change('    flush_cpu_upload();   /* displayed VRAM', '    ac_generated=generated;\n    flush_cpu_upload();   /* displayed VRAM')
        # Mark both upload paths, canonical and wide drawing, surface
        # replacement and clears. Writes to the other page can stay clean.
        change('    s_perf_cur.blits++;', '    ac_visible_write(y,y+h-1);\n    s_perf_cur.blits++;')
        change('        ac_visible_write(y,y+h-1);\n    s_perf_cur.blits++;',
               '        ac_visible_write(y,y+h-1);\n        s_perf_cur.blits++;')
        change('        s_wide_base[i] = base_x;', '        ac_history.valid=0;\n        s_wide_base[i] = base_x;')
        change('static void clear_vram_image(void) {', 'static void clear_vram_image(void) {\n    ac_history.valid=0;')
        for counter in ('geo_flushes','tex_flushes','wide_passes','wide_clears'):
            marker='    s_perf_cur.'+counter+'++;'
            args='y,y+h-1' if counter=='wide_clears' else 's_da_y1,s_da_y2'
            change(marker, '    ac_visible_write('+args+');\n'+marker)
    if src.name == 'vk_menu.inc':
        change('    menu_frame.pass = menu_pass;', '    ac_overlay=1;\n    menu_frame.pass = menu_pass;')
    if src.name == 'psx_menu_provider.cpp':
        change('#include <cstdio>', '#include <cstdio>\n#include <cstdlib>\n#include <string>')
        change('namespace rui_psx {', '''extern "C" int ac_menu_display(int*,int*);
extern "C" void ac_menu_fullscreen(int);
namespace rui_psx {''')
        change('            g_output.update(aspect);', '''            int w=0,h=0;
            ac_menu_display(&w,&h);
            if (int step=g_output.update(aspect,w,h)) {
                *out=step;
                return 1;
            }''')
        change('if (is(item, RECOMP_RUNTIME_UI_KEY_FULLSCREEN)) *out = g_video.fullscreen;',
               '''if (is(item, RECOMP_RUNTIME_UI_KEY_FULLSCREEN)) {
        const int live=ac_menu_display(nullptr,nullptr);
        *out=live>=0 ? live : g_video.fullscreen;
    }''')
        change('if (is(item, RECOMP_RUNTIME_UI_KEY_FULLSCREEN)) g_video.fullscreen = v;',
               '''if (is(item, RECOMP_RUNTIME_UI_KEY_FULLSCREEN)) {
        g_video.fullscreen=v;
        ac_menu_fullscreen(v);
    }''')
        change('Choose how OpenGL scales original movies.',
               'Choose how Unity scales original movies with Smooth scaling enabled.')
        change('g_host->request_exit(PSX_MENU_EXIT_TO_FRONTEND);', """
        // The visible hub belongs on Unity's display, outside Xvfb.
        const char* signal = std::getenv("AC1_RETURN_FILE");
        if (signal && !netplay()) {
            if (auto* f = std::fopen(signal,"w")) {
                std::fclose(f);
                g_host->request_exit(PSX_MENU_EXIT_QUIT);
            } else status("Could not request launcher.");
        } else g_host->request_exit(PSX_MENU_EXIT_TO_FRONTEND);""")
    if src.name == 'runtime_ui_imgui.cpp':
        # Fit every section and the ten cheat controls at 960x540.
        change('const float margin = touch_friendly', """
    if (!touch_friendly) {
        theme.row_height=33.f;
        theme.spacing_sm=3.f;
        theme.spacing_lg=12.f;
    }
    const float margin = touch_friendly""")
        change('780.0f;', '896.0f;')
        change('if (pad_overlay) {', 'if (pad_overlay || ui->status_frames) {')
        start=code.index('        if (!pad_overlay && ui->status_frames) {')
        code=code[:start]+code[code.index('        const char *close_label',start):]
        change('const char *close_label', 'ImGui::SameLine();\n        const char *close_label')
        change('D-pad / Stick  Navigate    Cross  Select    Circle  Back','Arrows, WASD or Stick   Move     Enter or Cross   Open / Select     Backspace   Back     Esc   Resume')
        change('ui->status);', 'std::strcmp(ui->status,"Saved")==0 ? "Applied" : ui->status);')
    if src.name == 'psx_menu_provider_imgui.cpp':
        change('int sdl_event(const void *p) {', (project/'Bridge/menu.inc').read_text()+'\nint sdl_event(const void *p) {')
        change('if (!open) nav = {};', 'if (!open) { nav = {}; unity_pointer = {}; } else unity_pointer.event(e);')
        change('io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);','unity_pointer.frame(io);')
    # Applied to private sources with the same compiler options as the main build.
    if src.name=='savestate.c':
        # Keep AC's exact offline v11 checks. Include the local enhanced build
        # and the main release as known source profiles, never arbitrary cookies.
        header=(source/'psxrecomp/runtime/include/ac_state_compat.h').read_text()
        # 0.3.1 changes the timed wait sites in psx_cycles.c and interrupts.c.
        # The execution manifest changes, but neither the v11 wire format
        # nor the shared machine contract changes. Only admit reviewed pairs.
        assert header.count('execution != 0xbb2d7effu') == 1
        assert header.count('h[8] == 0xb5399905u') == 1
        # Newest last. The mission poll adds a dispatch site in interrupts.c
        # (4c697d72), with the same machine contract and offline slot layout.
        # The local audio build changes only SPU timing internals (1bb0b69c).
        # Project Phantasma and Master of Arena use the same runtime changes
        # with their existing native call profile (21b8b3ec).
        profiles=('0xbb2d7effu','0x03007f1du','0x593bacc2u','0x4c697d72u','0x1bb0b69cu','0x21b8b3ecu')
        # GPU submission changed for edge HUD anchors and world texture tags.
        # The shared machine contract and slot layout are identical. These
        # are sibling destinations, not predecessors of each other.
        prior=profiles
        profiles+=('0x0853d203u','0xd0cb6da5u')
        # Directional radar glyphs change GPU submission only.
        contact_prior=profiles
        profiles+=('0x53e540a1u','0x20e1e9b5u')
        destinations=' && '.join('execution != '+p for p in profiles)
        # 86e8c3989 gates release PGXP diagnostics. AC1 retains the same
        # v11 machine layout, codegen and ABI. Only the two AC1 revisions
        # have this entry and destination. Never accept a reverse migration.
        quiet_ac1=('(entry == 0x80011e6cu && codegen == 0x6fd56f02u && '
                   '(execution == 0x92e28484u || execution == 0xc2905d0bu))')
        # The quiet PGXP history is also staged for generated Linux Project
        # Phantasma players. Never extend the earlier AC1-only trial (92e28484).
        quiet_pp=('(entry == 0x80011e94u && codegen == 0x6fd56f02u && '
                  '(execution == 0xc2905d0bu || execution == 0xc867b7a9u))')
        # Opening mode changes only host GPU submission and PGXP history.
        # State layout, emitter and CPU clocks stay identical. The optional
        # host state is never serialized and is invalidated on every load.
        # Each generated receiver admits its own reviewed predecessors only.
        film_ac1=('(entry == 0x80011e6cu && codegen == 0x6fd56f02u && '
                  'execution == 0xceb7a4dau)')
        film_pp=('(entry == 0x80011e94u && codegen == 0x6fd56f02u && '
                 'execution == 0xb79a1726u)')
        # Master adds a guarded timer wait to the previous Linux host.
        # Only block-audio and machine-time source fingerprints changed.
        # The v11 state, machine contracts and emitter are unchanged.
        film_moa=('(entry == 0x80011d84u && codegen == 0x6fd56f02u && '
                  'execution == 0x81739d13u)')
        # The post-GTE projection observer and GP0 substitution changed the
        # runtime digests. Neither adds a v11 section. Limit peer imports
        # to these release players, even when two titles share a digest.
        # Per entry point, ordered pairs of (Linux, Windows) for the legacy,
        # model, radar, Arena meter, both boundary updates and depleted
        # energy anchor, then the combined textured-triangle setup.
        # Only GPU submission changed on this last step.
        # The shared machine contract and v11 layout are unchanged.
        model_profiles = (
            ('80011e6c', ('ceb7a4da', 'c2905d0b'), ('01fd9acd', '41c1fd7b'), ('9680ea78', 'c07b7434'), ('67d74aca', '581bbfe1'), ('2eed113f', '83eaaab9'), ('c2248196', 'b746ad35'), ('c4232d49', 'a9d4eb6f'), ('cc1bb563', 'a7701953')),
            ('80011e94', ('b79a1726', '53e540a1'), ('9e7fbbca', 'b6b393b8'), ('ac71c09f', '9c766b22'), ('46eae1fc', 'eb48e17a'), ('8ffbea9d', 'e500a549'), ('e7a0ca91', '0a2a1c64'), ('bc8c1ea7', 'c2f8033c'), ('23055889', 'dd0c27f4')),
            ('80011d84', ('81739d13', '53e540a1'), ('a887647a', 'b6b393b8'), ('30a9da72', '9c766b22'), ('ea18db79', 'eb48e17a'), ('210dba0d', 'e500a549'), ('f5bee3df', '0a2a1c64'), ('f832164a', 'c2f8033c'), ('c11df0da', 'dd0c27f4')),
        )
        # Parallel Windows prebuilds and strict Full setup change the compiler
        # fingerprint only. Never share DLLs across those compiler namespaces.
        # A 0.4.2 PGXP slot retains the v11 guest layout on both platforms.
        old_emitter, preload_emitter = '0x6fd56f02u', '0xb6d419d7u'
        model_readers, model_imports, preload_imports = [], [], []
        for game, legacy, *readers in model_profiles:
            models = readers[0]
            previous = ' || '.join(f'h[8] == 0x{p}u' for p in legacy + models)
            sources = legacy
            for pair in readers:
                dest, peer = pair[int(windows)], pair[int(not windows)]
                compiler = f'codegen == {preload_emitter}'
                if pair == models:
                    compiler = f'(codegen == {old_emitter} || {compiler})'
                reader = f'(entry == 0x{game}u && {compiler} && execution == 0x{dest}u)'
                model_readers.append(reader)
                allowed = ' || '.join(f'h[8] == 0x{p}u' for p in sources + (peer,))
                model_imports.append(f'({reader} && ({allowed}))')
                sources += pair
                # The previous compiler predates the HUD updates.
                preload_imports.append(f'({reader} && ({previous}))')
        model_player = '(' + ' || '.join(model_readers) + ')'
        quiet_player='('+' || '.join((quiet_ac1,quiet_pp,film_ac1,film_pp,film_moa))+')'
        destinations+=' && !'+quiet_player+' && !'+model_player
        pairs=['h[8] == 0xb5399905u']
        for i,current in enumerate(profiles[1:],1):
            older=' || '.join('h[8] == '+p for p in (prior if i < len(contact_prior) else contact_prior)[:i])
            pairs.append(f'(execution == {current} && ({older}))')
        header=header.replace('execution != 0xbb2d7effu','('+destinations+')')
        header=header.replace('h[8] == 0xb5399905u','('+' || '.join(pairs)+')')
        # The preload compiler changed only the offline root selection and
        # publication policy. Cache folders must stay separate. The reviewed
        # v11 slots still describe the same guest machine. Qualify BOTH the
        # producing and receiving codegen and execution identities.
        guard='codegen != 0xb493b3fau'
        match='const int previous = h[4] == codegen && '
        assert header.count(guard)==1 and header.count(match)==1
        # These offline compilers share the same v11 machine layout. The final
        # version selects primary images after the donor scan. Its canonical
        # cache ID changes even though it writes the same save format.
        mission_ids=('0xed069a3eu','0xd88a7120u','0x6fd56f02u')
        mission_build='('+' || '.join('codegen == '+p for p in mission_ids)+')'
        # Only earlier, explicitly reviewed mission builds migrate forward.
        mission_upgrade=' || '.join(
            f'(codegen == {dest} && h[4] == {src})'
            for i,dest in enumerate(mission_ids) for src in mission_ids[:i])
        receiving=('((codegen == 0x7f88aa51u && (execution == 0x53e540a1u || execution == 0x20e1e9b5u))'
                   ' || ('+mission_build+' && execution == 0x53e540a1u))')
        receiving='('+receiving+' || '+quiet_player+' || '+model_player+')'
        header=header.replace(guard,'('+guard+' && !'+receiving+')')
        old=' || '.join('h[8] == '+p for p in ('0xb5399905u',)+profiles)
        # Upgrade the first preview's portable-call profile to the enhanced
        # profile only. Do not teach the old build a reverse migration.
        # The movie and mission selection changes only offline scheduling.
        # Both first-preview producers used the same v11 machine layout.
        upgrade=('(h[4] == 0x7f88aa51u && execution == 0x53e540a1u && '
                 '(h[8] == 0x20e1e9b5u || ('+mission_build+' && h[8] == 0x53e540a1u)))'
                 ' || (('+mission_upgrade+') && '
                 'execution == 0x53e540a1u && h[8] == 0x53e540a1u)')
        old_mission=' || '.join('h[4] == '+s for s in mission_ids)
        # Keep the reviewed older compiler/ABI imports. Current-emitter
        # slots for model players must take the strict release path below.
        legacy_player='('+quiet_player+' || ('+model_player+' && h[4] != codegen && h[4] != '+old_emitter+'))'
        upgrade+=(' || ('+legacy_player+' && ((h[4] == 0x7f88aa51u && '
                  '(h[8] == 0x20e1e9b5u || h[8] == 0x53e540a1u)) || '
                  '(('+old_mission+') && h[8] == 0x53e540a1u)))')
        # The PP timer implementation changes the block-audio and machine-time
        # source IDs together. Its earlier Linux slots keep the same v11 state.
        upgrade+=(' || ('+quiet_pp+' && execution == 0xc867b7a9u && '
                  'h[4] == codegen && h[8] == 0xc2905d0bu)')
        # The first AC1-only trial omitted all receipts in release mode.
        # The revised path keeps them for an active listener or full trace.
        upgrade+=(' || ('+quiet_ac1+' && execution == 0xc2905d0bu && '
                  'h[4] == codegen && h[8] == 0x92e28484u)')
        upgrade+=(' || ('+film_ac1+' && h[4] == codegen && '
                  '(h[8] == 0xc2905d0bu || h[8] == 0x92e28484u))')
        upgrade+=(' || ('+film_pp+' && h[4] == codegen && '
                  '(h[8] == 0xc2905d0bu || h[8] == 0xc867b7a9u))')
        # That host shared a source digest with AC1. Require Master's entry.
        upgrade+=(' || ('+film_moa+' && h[4] == codegen && h[8] == 0xceb7a4dau)')
        if windows:
            # Current x64 Windows and Linux builds are peers. The Linux
            # opening and timer implementations have no extra v11 sections.
            # Accept only their reviewed PGXP release headers in this Windows
            # reader. Keep the Linux, older, debug and provider paths unchanged.
            peers = (
                ('80011e6c', 'c2905d0b', 'ceb7a4da'),  # AC1 US 1.0 and 1.1
                ('80011e94', '53e540a1', 'b79a1726'),  # Project Phantasma
                ('80011d84', '53e540a1', '81739d13'),  # Master of Arena
            )
            matched = ' || '.join(
                f'(entry == 0x{game}u && execution == 0x{dest}u && h[8] == 0x{src_id}u)'
                for game, dest, src_id in peers)
            upgrade += (' || (codegen == 0x6fd56f02u && h[4] == codegen && '
                        'h[2] == 0xc4daeb88u && h[5] == 0x20027u && (' + matched + '))')

        upgrade += (' || (h[4] == codegen && h[2] == 0xc4daeb88u && '
                    'h[5] == 0x20027u && (' + ' || '.join(model_imports) + '))')
        upgrade += (f' || (codegen == {preload_emitter} && h[4] == {old_emitter} && '
                    'h[2] == 0xc4daeb88u && h[5] == 0x20027u && ('
                    + ' || '.join(preload_imports) + '))')
        header=header.replace(match,'const int previous = '+receiving+
                              ' ? ((h[4] == 0xb493b3fau && ('+old+')) || '+upgrade+
                              ') : h[4] == codegen && ')
        (out/'unity_compat.h').write_text(header)
        change('#include "ac_state_compat.h"','#include "unity_compat.h"')
    if src.name=='main.cpp':
        if windows:
            # The Unity child writes to a file. Windows treats line buffering
            # as full buffering and can lose short save and mod diagnostics.
            change('std::setvbuf(stderr, nullptr, _IOLBF, BUFSIZ);',
                   '''if (std::getenv("AC1_UNITY_RENDER_CHILD"))
        std::setvbuf(stderr, nullptr, _IONBF, 0);
    else
        std::setvbuf(stderr, nullptr, _IOLBF, BUFSIZ);''')
        live=(src.parent/'ac_live_menu.inc').read_text()
        live='''extern "C" int ac1_vk_ceiling(void);
extern "C" void ac1_vk_resolution(int,int);
static void unity_resolution() {
    ac1_vk_resolution(dynres_requested(),psx_dynres_floor_scale(dynres_min_value(),
        effective_internal_resolution(),g_video_ref_lines,match_display_px_h(nullptr),ac1_vk_ceiling()));
}
'''+live.replace('    if (g_gl_active) {','''    if (g_vk_active && ac1_vk_ceiling()>=2) {
        unity_resolution();
        if (g_video_dynres_env<0) {
            live_setting(Dynamic).value=dynres_requested();
            if (g_video_dynres_min_env==PSX_IR_UNSET)
                for (int i=0;i<=maximum(Floor);i++)
                    if (dynres_min_value()==floor_lines[i]) live_setting(Floor).value=i;
        }
    }
    if (g_gl_active) {''',1).replace('case Dynamic:', '''case Dynamic:
            if (g_vk_active && live_enabled(id)) {
                if (id==Floor) ac_floor_override=floor_lines[v];
                g_video_dynres=live_setting(Dynamic).value;
                unity_resolution();
                break;
            }''')
        live=live.replace('        live_setting(MovieFilter).value = g_video_fmv_filter;', '')
        live=live.replace('    if (g_gl_active || g_vk_active) {',
                          '    if (g_gl_active || (g_vk_active && ac_io)) live_setting(MovieFilter).value = g_video_fmv_filter;\n    if (g_gl_active || g_vk_active) {',1)
        live=live.replace('            gl_renderer_set_fmv_filter(v);',
                          '            if (g_gl_active) gl_renderer_set_fmv_filter(v);')
        change('static int           g_video_fmv_filter = PSXRecompV4::VIDEO_FMV_FILTER_DEFAULT;',
               """static int           g_video_fmv_filter = PSXRecompV4::VIDEO_FMV_FILTER_DEFAULT;
extern "C" int ac_unity_movie_filter() { return g_video_aa ? g_video_fmv_filter : 0; }""")
        (out/'unity_live.inc').write_text(live)
        change('#include "ac_live_menu.inc"','#include "unity_live.inc"')
    if src.name=='gpu_vk_renderer.c':
        change('static int        s_scale = 1;', '''static int s_scale=1, unity_ceiling, unity_forced;
static double unity_wait_ms;
static unsigned unity_wait_peak_us;
unsigned ac1_take_fence_peak_us(void) {
    return __atomic_exchange_n(&unity_wait_peak_us,0,__ATOMIC_RELAXED);
}
static void unity_scale_frame(void);''')
        change('            s_scale = scale;', '''            s_scale=unity_ceiling=scale;
            unity_forced=getenv("PSX_DYNRES_FORCE")?atoi(getenv("PSX_DYNRES_FORCE")):0;''')
        change('    uint32_t fr = s_frame_idx % VK_FRAMES;', '''    uint64_t started=SDL_GetPerformanceCounter();
    uint32_t fr = s_frame_idx % VK_FRAMES;''')
        change('    uint32_t img_idx = 0;', '''    unity_wait_ms=(SDL_GetPerformanceCounter()-started)*1000.0/SDL_GetPerformanceFrequency();
    const unsigned us=(unsigned)(unity_wait_ms*1000.0);
    if (us>__atomic_load_n(&unity_wait_peak_us,__ATOMIC_RELAXED))
        __atomic_store_n(&unity_wait_peak_us,us,__ATOMIC_RELAXED);
    uint32_t img_idx = 0;''')
        pos=code.index('    VkImage sc;',code.index('const int generated = vk_geometry_source'))
        code=code[:pos]+'    if (!generated && !force_4_3) unity_scale_frame();\n'+code[pos:]
        change('crop[0] / (float)VRAM_W, crop[1] / (float)VRAM_H,','crop[0]*S / (float)(VRAM_W*unity_ceiling), crop[1]*S / (float)(VRAM_H*unity_ceiling),')
        change('(crop[0] + w) / (float)VRAM_W, (crop[1] + h) / (float)VRAM_H','(crop[0]+w)*S / (float)(VRAM_W*unity_ceiling), (crop[1]+h)*S / (float)(VRAM_H*unity_ceiling)')
        change('static void vkb_init(uint16_t *vram)', '#include "vk-scale.inc"\nstatic void vkb_init(uint16_t *vram)')
    if src.name=='gpu_vk_renderer.c':
        change('static int create_render_targets(void) {','''#include "hd.h"
#include "vk-hd.inc"
extern void ac_preload_hd_pump(int (*)(const GpuHdTextureImage*));
static int warm_vk_page(const GpuHdTextureImage* image) {
    return hd_upload(image)!=0;
}
static int create_render_targets(void) {''')
        change('uint32_t *out_idx, uint32_t *out_frame) {',
               'uint32_t *out_idx, uint32_t *out_frame) {\n    if (unity) unity_window_size();\n    ac_preload_hd_pump(warm_vk_page);')
        change('spv_geo_tex_frag, spv_geo_tex_frag_size','unity_spv, sizeof unity_spv')
        change('} TexPush;', '    int region[4], mode;\n} TexPush;')
        change('BLIT_DESC_RING + 2','BLIT_DESC_RING + 3 + UNITY_HD_MAX')
        change('li.setLayoutCount = 1; li.pSetLayouts = &s_dsl_tex;', '''VkDescriptorSetLayout textures[]={s_dsl_tex,s_dsl_blit};
        li.setLayoutCount=2; li.pSetLayouts=textures;''')
        change('pr.size = sizeof(BlitPush);', 'li.setLayoutCount=1; pr.size = sizeof(BlitPush);')
        change('    gpu_sync();   /* complete the init clears', '''    if (!hd_descriptor(0,s_up_view)) return vk_die("HD descriptor");
    gpu_sync();   /* complete the init clears''')
        change('    if (s_dpool)    p_vkDestroyDescriptorPool','    hd_clear(); memset(hd,0,sizeof hd);\n    if (s_dpool)    p_vkDestroyDescriptorPool')
        pos=code.index('    vram_to(cb,',code.index('    mesh_push(s_tbase'))
        code=code[:pos]+'''    if (!hd_batch) img_to(cb,s_up_img,&s_up_layout,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
'''+code[pos:]
        # This staged pipeline always uses both descriptor sets, including
        # the fallback in slot zero. Bind the pair after the vertex buffer.
        change('    p_vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_pl_tex, 0, 1, &s_ds_tex, 0, NULL);\n', '')
        change('    TexPush tp = {0};','''    const VkDescriptorSet sets[] = {s_ds_tex, hd[hd_batch].set};
    p_vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_pl_tex, 0, 2, sets, 0, NULL);
    TexPush tp = {0};
    tp.mode=hd_mode; memcpy(tp.region,hd_rect,sizeof hd_rect);''')
        native_triangle = '    tex_triangle_begin(semi, s_texfilter, lod, twx, twy, tox, toy);'
        change(native_triangle,'''    if (hd_batch || gpu_hd_textures_replacements_enabled())
        hd_select(texpage,clut_x,clut_y,lim,semi);
    if (hd_batch) {
        lod = hd[hd_batch].levels>1 && hd_mode!=5 && !twx && !twy &&
              lim==lim_buf && gpu_ac_world_packet();
    }
''' + native_triangle)
        change('const int lod = lim ? 0 : s_lod_taps;', 'int lod = lim ? 0 : s_lod_taps;')
        change('tp.filter = s_tb_filter;', 'tp.filter = hd_batch ? 0 : s_tb_filter;')
    if src.name=='main.cpp':
        change('    session_host_look();','''    session_host_look();
    if (std::getenv("AC1_UNITY_HQ")) g_audio_spu_hq=true;
    const char* history=std::getenv("AC1_UNITY_REWIND");
    if (history && !g_rewind_enabled && !psx_netplay_active() && !sio1_link_active) {
        int depth=0,interval=0;
        if (std::sscanf(history,"%d:%d",&depth,&interval)==2 && depth>=50 && depth<=200 &&
            depth%50==0 && (interval==1 || interval==4 || interval==8 || interval==12 || interval==15)) {
            g_rewind_enabled=1;
            g_rewind_depth=depth;
            g_rewind_interval=interval;
        }
    }''')
        change('        cdrom_set_game_speed(divisor);','''        cdrom_set_game_speed(divisor);
        ac_unity_disc_speed=divisor;''')
        change('extern "C" int ac1_unity_history_mode(int);','''extern "C" int ac1_unity_history_mode(int);
extern "C" { int ac_unity_disc_speed=1; }''')
    if src.name=='savestate.c':
        change('    if (legacy && ok)', '''    if (ok) {
        // Disk slots restore the old CD counters. Keep pending sector timing
        // and apply the player's current data-read setting to future reads.
        extern int ac_unity_disc_speed;
        cdrom_set_game_speed(ac_unity_disc_speed);
        cdrom_set_speed(ac_unity_disc_speed);
    }
    if (legacy && ok)''')
    if src.name=='mod_runtime.cpp':
        # Artwork and texture lookup have no disc preparation. Still honour the
        # package, network, required digest, overlay and patch checks above/below.
        change('if (active(resource.feature_id) && s.manager.feature_resource_active(',
               '''if (!(id=="psx.presentation.bezel" && resource.id=="artwork") &&
                !(id=="psx.enhancement.hd-textures" && resource.id=="pack") &&
                active(resource.feature_id) && s.manager.feature_resource_active(''')
    
    if src.name=='main.cpp':
        marker='#include "../../../launcher/ra/runtime.inc"'
        change(marker,marker+'\n'+(project/'Bridge/ra-status.inc').read_text())
        change('            if (!key_repeat && host_hotkey_input_focused() &&\n                host_keymap_match_event(HOST_KEYMAP_ANALOG_MODE', '''#ifdef AC1_RETROACHIEVEMENTS
            if (!key_repeat && scancode==SDL_SCANCODE_F4 && host_hotkey_input_focused())
                Achievements::unity_status();
#endif
            if (!key_repeat && host_hotkey_input_focused() &&
                host_keymap_match_event(HOST_KEYMAP_ANALOG_MODE''')
        change('        host_osd_push("Cheats enabled. Achievements paused for this session.", 5000);',
               '''        host_osd_push(ac_hard_lock_setting.load()==1 ?
            "Target Assist on. RetroAchievements paused." :
            "Cheats on. RetroAchievements paused.", 6000);''')
        change('if (!g_headless && !ac_cheats.flags && ac_hard_lock_setting.load() != 1) Achievements::start(resolved_disc.string());','''if (!g_headless) {
        if (sio1_link_active || net_cfg.enabled) Achievements::unity_reason="Offline for multiplayer.";
        else if (ac_cheats.flags || ac_hard_lock_setting.load()==1)
            Achievements::unity_reason="Paused for this session. Restart without cheats or Target Assist.";
        else {
            Achievements::start(resolved_disc.string());
            if (Achievements::game) {
                Achievements::unity_reason="Paused for this session. Restart without cheats or Target Assist.";
                host_osd_push("RetroAchievements   |   Connecting...   F4 for status",3500);
            } else if (Achievements::account().token.empty())
                host_osd_push("RetroAchievements offline. Sign in from the launcher.",4500);
            else Achievements::unity_reason="Unable to start. Check disc and connection.";
        }
    }''')
    
    if src.name=='psx_menu_provider_imgui.cpp':
        change('#include <fstream>','#include <fstream>\n#include <vector>\n#include <cstdio>')
        change('int sdl_event(const void *p) {',(project/'Bridge/menu-stream.inc').read_text()+'\nint sdl_event(const void *p) {')
        change('    if (open && AcVs::page', '    UnityUiEvent close_after_event{ui};\n    if (open && AcVs::page')
        change('if (!ui || !recomp_runtime_ui_is_open(ui) || w <= 0 || h <= 0) return;', '''if (!ui || !recomp_runtime_ui_is_open(ui) || w <= 0 || h <= 0) { unity_ui_close(); return; }
    UnityUiEvent close_after_draw{ui};
    if (unity_ui_dir()) ac_menu_viewport(&w,&h);''')
        change('    ImGui::Render();','''    ImGui::Render();
    if (unity_ui_publish(io)) {
#ifdef PSX_HAVE_VULKAN
        if (vk) psx_vk_menu_end();
#endif
        ImGui::SetCurrentContext(prev);
        return;
    }''')
        for key,alt in zip(('UP','DOWN','LEFT','RIGHT'),('W','S','A','D')):
            change('case SDLK_'+key+': return RECOMP_RUNTIME_UI_INPUT_', 'case SDLK_'+alt+': case SDLK_'+key+': return RECOMP_RUNTIME_UI_INPUT_')
        change('case SDLK_RETURN: case SDLK_SPACE:', 'case SDLK_E: case SDLK_RETURN: case SDLK_SPACE:')
        change('case SDLK_ESCAPE: case SDLK_BACKSPACE:', 'case SDLK_Q: case SDLK_ESCAPE: case SDLK_BACKSPACE:')
        change('32.0f))','48.0f))')
        change('font->Scale = 0.5f;', 'font->Scale = 1.f/3.f;')
        change('const float scale = std::clamp(std::min(w / 960.0f, h / 720.0f), 0.85f, 4.0f);',
               '''float scale = std::clamp(std::min(w / 960.0f, h / 720.0f), 0.90f, 4.0f);
    // Preserve enough logical room for navigation in a small physical window.
    if (unity_ui_dir()) scale=std::min(scale,std::min(w/480.0f,h/270.0f));''')
    
    if src.name=='main.cpp':
        if not windows:
            # A manual release can leave the wall pacer late after the audio
            # bridge has refilled. Restrict recovery to live Vulkan PP fights.
            declaration='static int sdl_audio_catchup_sink(int other_sink) {'
            change(declaration, '''#if defined(__linux__) && defined(PSX_COMBAT_WAIT) && !defined(PSX_MASTER_WAIT) && defined(PSX_HAVE_VULKAN) && defined(PSX_NO_DEBUG_TOOLS) && !defined(PSX_COSIM) && !defined(PSX_OBSERVATION_TIME)
#define AC_PP_AUDIO_RELEASE 1
''' + (project/'Bridge/pp-release.inc').read_text() + '''
static int sdl_audio_catchup_sink(int other_sink, bool manual, bool eligible) {
    static AcAudioRelease release;
#else
''' + declaration + '''
#endif''')
            change('        state = PsxAudioCatchup{};', '''        state = PsxAudioCatchup{};
#ifdef AC_PP_AUDIO_RELEASE
        release = {};
#endif''')
            change('''    const double target_ms = s_drc.cfg.target_ms;
    psx_sdl_audio_unlock(sdl_audio_device);
    const int active = psx_audio_catchup_update(&state,''', '''    const double target_ms = s_drc.cfg.target_ms;
#ifdef AC_PP_AUDIO_RELEASE
    const bool recovering = manual || release.tracking();
    const bool primed = recovering && s_drc.primed;
    const double capacity = recovering && s_drc.cfg.source_rate > 0 && rab_push_limit_frames(&s_drc) > 0
        ? 1000.0 * rab_push_limit_frames(&s_drc) / s_drc.cfg.source_rate : 0;
#endif
    psx_sdl_audio_unlock(sdl_audio_device);
#ifdef AC_PP_AUDIO_RELEASE
    if (recovering) {
        if (!eligible || !ac_io || !g_vk_active || psx_audio_sync_enabled() ||
            psx_netplay_active() || !ac_pp_draws_combat()) {
            release = {};
        } else {
            s_frame_pacer.next_deadline = release.step(
                s_frame_count, s_fmv_timeline_epoch, manual, g_turbo_audio_sink_active,
                !manual && !other_sink && present_should_wall_pace(), primed,
                SDL_GetPerformanceCounter(), s_frame_pacer.next_deadline,
                SDL_GetPerformanceFrequency(), g_frame_period_ms, fill_ms, target_ms, capacity);
        }
    }
#endif
    const int active = psx_audio_catchup_update(&state,''')
            change('''        const int catchup_audio_sink = sdl_audio_catchup_sink(
            accelerated_audio_sink || accelerated_audio_mute || fmv_skip_active);''', '''        const int catchup_audio_sink = sdl_audio_catchup_sink(
            accelerated_audio_sink || accelerated_audio_mute || fmv_skip_active
#ifdef AC_PP_AUDIO_RELEASE
            , manual_turbo_requested && g_fast_forward_audio,
            quiet && ac1_mission_wait && !turbo_loads_active && !fmv_skip_active &&
            !psx_bios_hle_boot_turbo_active() && !gpu_display_is_depth24()
#endif
            );''')
            pump = 'static void sdl_audio_pump(bool discard_output = false) {'
            change(pump, '#ifdef AC1_FMV_WINDOW\n'+(project/'Bridge/silent-boot.inc').read_text()+'#endif\n'+pump)
            samples='    frames = host_frames;'
            change(samples,samples+'''
#ifdef AC1_FMV_WINDOW
    static AcSilentBoot boot_audio;
    const bool silent_prefix=!boot_audio.finished && boot_audio.inspect(sdl_audio_buf,frames,
        !legacy && s_drc_ready && ac_io && psx_bios_hle_boot_turbo_active() &&
        !psx_audio_sync_enabled() && !sio1_link_active && !psx_netplay_active() &&
        !psx_selfcheck_resim_active() &&
        (ac_preload_revision==10 || ac_preload_revision==11 ||
         AcPreload::Combat::mapped(ac_preload_revision)));
#endif''')
            change('        rab_push(&s_drc, sdl_audio_buf, frames);','''#ifdef AC1_FMV_WINDOW
        if (!silent_prefix || !boot_audio.filled(s_drc,frames))
#endif
            rab_push(&s_drc, sdl_audio_buf, frames);''')
        # Snapshot the callback's counters under the same device lock as rab_push.
        change('        rab_get_stats(&s_drc, &st);', '''        psx_sdl_audio_lock(sdl_audio_device);
        rab_get_stats(&s_drc, &st);
        psx_sdl_audio_unlock(sdl_audio_device);''')
        change('    rab_get_stats(&s_drc, &st);\n    *fill_ms = st.last_fill_ms;',
               '''    psx_sdl_audio_lock(sdl_audio_device);
    rab_get_stats(&s_drc, &st);
    *fill_ms = rab_fill_ms(&s_drc);
    psx_sdl_audio_unlock(sdl_audio_device);''')
        if not windows:
            change('    overlay_loader_get_load_timing(&overlay_load_us, &overlay_load_max_us,',
                   '    unity_module_timing(&overlay_load_us, &overlay_load_max_us,')
        change('static AcCheats::Session ac_cheats;', 'static AcCheats::Session ac_cheats;\nextern "C" int ac_pp_mounted_layout(void);\nextern "C" uint32_t memory_get_ram_bytes(void);')
        # The same validated setup contract is available to either Unity player.
        change('#if defined(__linux__)\n            if (eff == OVERLAY_BACKEND_GCC',
               '#if defined(__linux__) || defined(_WIN32)\n            if (eff == OVERLAY_BACKEND_GCC')
        change('if (eff == OVERLAY_BACKEND_GCC && env_ac_cmd.empty() && game_id == "SCUS-94182") {',
               'if (eff == OVERLAY_BACKEND_GCC && env_ac_cmd.empty() && (game_id == "SCUS-94182" || game_id == "SLUS-00670" || game_id == "SLUS-01030")) {')
        bind='                const auto signature = AcPreload::prepared_intro('
        change(bind,'''                if (tk_present && ac_cmd == &built_gcc_cmd &&
                    !std::getenv("AC1_RUNTIME_SCAN") &&
                    (!std::getenv("AC1_PRECACHE") || std::strcmp(std::getenv("AC1_PRECACHE"),"0")))
                    unity_prepare_missions(deferred_overlay_project_root,tk_dir,tk_py,source_stateio_file_sha256,
                                           game_id=="SLUS-00670" ? AcPreload::Combat::pp :
                                           game_id=="SLUS-01030" ? AcPreload::Combat::moa1 : 10u);
'''+bind)
        # Use a mapped request instead of replaying the previous session's
        # entire capture when the user starts the game.
        # Both revisions use the AC1 binary and compiler namespace.
        # Choose the policy only after the reader has verified the disc.
        change('                ac_preload_revision = revision;\n            }', '''                ac_preload_revision = revision;
            }
            unity_select_missions(ac_preload_revision);
            // The initial directory scan runs before cold memory initialization,
            // which clears the write-watch bitmap. Use the ordinary cache owner
            // to register the validated ranges after a verified combat mount. A
            // staged slot will later invalidate live proofs in its normal path.
#if defined(_WIN32)
            const bool acMount=game_id=="SCUS-94182" &&
                ((ac_preload_revision==10 && ident.detected_serial==game_id) ||
                 (ac_preload_revision==11 && AcDisc::is_ac1_rerelease(game_id,ident.detected_serial)));
#else
            constexpr bool acMount=false;
#endif
            const bool ppMount=game_id=="SLUS-00670" && ident.detected_serial==game_id &&
                               ac_preload_revision==AcPreload::Combat::pp;
            const bool masterMount=game_id=="SLUS-01030" &&
                ((ac_preload_revision==AcPreload::Combat::moa1 && ident.detected_serial==game_id) ||
                 (ac_preload_revision==AcPreload::Combat::moa2 && extraArena)) &&
                ac_preload_revision==AcPreload::mountedRevision();
            if ((acMount || ppMount || masterMount) && !rematch_session &&
                !net_cfg.enabled && !sio1_link_active && !std::getenv("PSX_REPLAY_FILE") &&
                !std::getenv("PSX_TAS_RESUME_STATE") && !overlay_loader_load_frozen() &&
                !overlay_loader_session_interpreted_sealed() && memory_get_ram_bytes()==0x200000u &&
                !unity_missions.table.folder.empty() && unity_missions.table.revision==ac_preload_revision) {
                const int layout=ppMount ? ac_pp_mounted_layout() : 1;
                if (layout==1 || layout==2) {
                    const auto t0=SDL_GetPerformanceCounter();
                    overlay_loader_rescan();
                    std::fprintf(stderr,"[Loading] verified %s cache index refreshed in %.3f ms\\n",acMount ? "AC1" : masterMount ? "Master" : "PP",
                        (SDL_GetPerformanceCounter()-t0)*1000.0/SDL_GetPerformanceFrequency());
                }
            }''')
        change('if (!prepared && std::filesystem::is_regular_file(captures_path, captures_ec)',
               'if (!prepared && !unity_has_schedule() && std::filesystem::is_regular_file(captures_path, captures_ec)')
        change('        overlay_autocapture_tick();','''        if (unity_missions.policyRevision())
            overlay_autocapture_set_gameplay(unity_missions.allowLiveCompile());
        overlay_autocapture_tick();''')
        change('static void ac_preload_step(const CPUState* cpu, uint32_t pc) {',
               '''// Called from the same guest thread at a clean interrupt boundary.
// Restrict the two registration waits to the brief period after the pilot
// dismisses the Raven test and before the first combat update.
extern "C" int ac1_qualification_poll(void) {
    return ac1_mission_wait && !sio1_link_active &&
           (ac_preload_revision==10 || ac_preload_revision==11) &&
           ac_preload_signals.step==AcPreload::Signals::Step::Testing;
}

static void unity_mission_entry();
static void ac_preload_step(const CPUState* cpu, uint32_t pc) {''')
        # Menu returns and US 1.1 campaign captions are display-only.
        # Neither acquires a reader serial or enters the mission barrier.
        if not windows:
            mounted='static uint64_t ac_master_mount=0;'
            change(mounted,mounted+'''
#if defined(__linux__) && defined(PSX_MASTER_WAIT) && defined(PSX_COMBAT_WAIT) && defined(PSX_HAVE_VULKAN) && defined(PSX_NO_DEBUG_TOOLS)
// Match a live Disc 1 Arena bout only. A tray event or restore can leave an
// old frame on screen, so require the current reader epoch and layout.
static bool ac_moa_copy_turbo = false;
extern "C" int ac_moa_draws_combat(void) {
    if (!ac_moa_copy_turbo) return 0;
    if (ac_preload_revision!=AcPreload::Combat::moa1 || !ac_master_mount ||
        ac_master_mount!=AcPreload::mountEpoch() ||
        ac_preload_revision!=AcPreload::mountedRevision() || !g_psx_ram ||
        sio1_link_active || psx_netplay_active() || AcPreload::loadingStatus()) return 0;
    using Session=AcHardLock::Session;
    const auto& arena=AcHardLock::moa_arena;
    return g_psx_ram[0x3ea7c]==1 && g_psx_ram[0x4ac50]==255 &&
           Session::overlay_valid(arena,g_psx_ram) && Session::is_p1_active(arena,g_psx_ram) &&
           Session::can_lock_now(arena,g_psx_ram);
}
#endif
''')
        revision='static unsigned ac_preload_revision = 0;'
        change(revision,revision+'\n'+(project/'Bridge/return.inc').read_text() + '''
#ifdef AC1_FMV_WINDOW
static void ac_opening_reset();
#endif
''')
        if not windows:
            # The optional cap skips one real guest field. Keep the first
            # opening blank equal in duration at both display rates.
            stage='static void depth24_stage_scanout('
            blank='    s_d24_cutover_blank--;'
            omit='''    if (ac_lock_30fps.load() && (s_frame_count & 1u) && !s_force_present_after_load &&
        !manual_turbo_active && !turbo_loads_active && !fmv_skip_active &&
        !psx_netplay_is_resimulating() && !psx_selfcheck_resim_active())
        return ep;'''
            if any(code.count(k)!=1 for k in (stage,blank,omit)):
                raise ValueError('Check movie cut and frame cap guards together')
            change(stage, '#ifdef AC1_FMV_WINDOW\n'+(project/'Bridge/movie-cut.inc').read_text()+'''
static AcMovieCut ac_movie_cut;
extern "C" unsigned ac_opening_cursor(void);
#endif
'''+stage)
            change(blank,'''#ifdef AC1_FMV_WINDOW
    extern uint64_t s_frame_count;
    const bool capped=ac_io && ac_lock_30fps.load() && !s_force_present_after_load &&
        !sio1_link_active && !psx_netplay_active() && !psx_selfcheck_resim_active() &&
        (ac_preload_revision==10 || ac_preload_revision==11 ||
         AcPreload::Combat::mapped(ac_preload_revision));
    if (ac_movie_cut.reveal(s_d24_cutover_blank,s_frame_count,
                            capped ? ac_opening_cursor() : 0u)) {
        s_d24_cutover_blank=0;
        return;
    }
#endif
'''+blank)
            change(omit,omit[:omit.index('\n        return ep;')]+''' {
#ifdef AC1_FMV_WINDOW
        if (s_d24_cutover_blank==1)
            ac_movie_cut.omit(s_frame_count,ac_opening.blocked || ac_opening.stream ? 0u : ac_opening.last);
#endif
        return ep;
    }''')
            body='static NetplayVblankEpilogue sdl_vblank_present_body(void) {'
            change(body,(project/'Bridge/movie.inc').read_text()+body)
            detach='static void recomp_overlay_detach(void) {'
            change(detach,'#ifdef AC1_FMV_WINDOW\n'+(project/'Bridge/movie-menu.inc').read_text()+'#endif\n'+detach)
            check='    if (g_turbo_wait_sites)\n        // Reuse AC1'
            change(check, '#ifdef AC1_FMV_WINDOW\n'+(project/'Bridge/boot-clock.inc').read_text()+'''    ac_opening.tick(quiet && !manual_turbo_requested);
#endif
'''+check)
        for routine in ('ac_preload_cancel','ac_preload_disable'):
            marker='static void '+routine+'() {'
            change(marker,marker+'\n    unity_menu_return.reset();' + '''
#ifdef AC1_FMV_WINDOW
    ac_opening_reset();
#endif
''')
        guard='if (!ac_preload_signals.awaitingControl()) return;'
        change(guard,'unity_menu_return.acTick(ra);\n        '+guard+
               '\n        if (ra == 0x795c0) unity_mission_entry();')
        # The menu callback lives outside the preload plan. It affects
        # only Unity presentation and never starts a new preload.
        sites='        for (uint32_t pc : AcPreload::sites) include(pc);'
        change(sites,sites+'\n        include(UnityMenuReturn::incomeDone);')
        lookup='    if (!AcPreload::candidates.contains(pos)) return;'
        change(lookup,'''    if (pos==UnityMenuReturn::incomeDone && g_psx_ram && !sio1_link_active)
        unity_menu_return.acResume(cpu->gpr[31]&0x1fffffffu);
'''+lookup)
        observed='    const auto e = ac_preload_signals.observe(ac_preload_revision,pos,ra,selected,latched,controlled);'
        # US 1.1 correctly returns None for campaigns. Observe the validated
        # board selection and the independent latch before that early return.
        change(observed,observed+'\n    unity_menu_return.acEvent(e,pos,ra,ac_preload_signals.request,selected,latched);')
        live='        if (!live || !AcPreload::loadingStatus() ||'
        change(live,'        if (live==&AcHardLock::pp_mission && unity_menu_return.projectInterrupted &&\n'
               '            !AcPreload::loadingStatus()) unity_menu_return.projectTick();\n'+live)
        gate='        AcPreload::dispatch(AcPreload::Event::Control,0);'
        change(gate,'        unity_menu_return.projectControl(live==&AcHardLock::pp_mission, AcPreload::loadingStatus());\n'
               '        unity_mission_entry();\n'+gate)
        change('static void runtime_perf_diag_tick() {',
               (project/'Bridge/loading.inc').read_text()+'\nstatic void runtime_perf_diag_tick() {')
        change('    runtime_perf_diag_tick();', '    const auto mission_snapshot = unity_loading_sample(unity_menu_return.hint());\n    runtime_perf_diag_tick();')
        # Keep the save-screen cadence, the fast-forward control and
        # the disc clock intact. Accelerate only a visible mission load.
        change('    bool save_loading = false;', '    bool save_loading = false, mission_loading = false;')
        change('''    save_loading = g_turbo_wait_sites && !psx_netplay_active() &&
        !psx_selfcheck_resim_active() && fntrace_is_game_started() &&
        !gpu_display_is_depth24() && psx_title_loading();
    if (save_loading) turbo_loads_active = 1;
#endif
    probe_turbo = turbo_loads_active;''',
               '''    const bool can_accelerate = (g_turbo_wait_sites || AcPreload::Combat::mapped(ac_preload_revision)) &&
        !psx_netplay_active() &&
        !psx_selfcheck_resim_active() && fntrace_is_game_started() && !gpu_display_is_depth24();
    save_loading = can_accelerate && psx_title_loading();
    mission_loading = can_accelerate && !save_loading && unity_mission_fast_load();
    if (save_loading || mission_loading) turbo_loads_active = 1;
#endif
    unity_mission_tick(mission_snapshot,mission_loading);
    probe_turbo = turbo_loads_active;''')
        change('(turbo_loads_active && (save_loading || g_turbo_audio_sink_enabled))',
               '(turbo_loads_active && (save_loading || mission_loading || g_turbo_audio_sink_enabled))')
        change('static void runtime_perf_diag_tick() {',
               (project/'Bridge/performance.inc').read_text()+'\nstatic void runtime_perf_diag_tick() {')
        change('    runtime_perf_diag_tick();', '''    runtime_perf_diag_tick();
    unity_cache_status_sample(unity_missions.running!=UnityMissions::idle);
    if (g_runtime_perf.enabled && fps_telemetry_enabled())
        unity_perf_sample();''')
        change('                char osd[96];','                char osd[384];')
        change('static void fps_telemetry_toggle(void) {','''static void unity_counter(const char* text) {
    const char* dir=std::getenv("AC1_UI_DIR");
    if (!dir) { host_osd_set_status(text); return; }
    const auto path=std::string(dir)+"/fps";
    if (!text) { std::remove(path.c_str()); host_osd_set_status(nullptr); return; }
    const auto tmp=path+".new";
    if (auto* file=std::fopen(tmp.c_str(),"w")) {
        std::fputs(text,file);
        if (!std::fclose(file) && !std::rename(tmp.c_str(),path.c_str())) return;
    }
    host_osd_set_status(text);
}
static void fps_telemetry_toggle(void) {''')
        change('        host_osd_set_status(NULL);','        unity_counter(nullptr);')
        change('                host_osd_set_status(osd);','''                GpuDisplayInfo screen{};
                gpu_get_display_info(&screen);
                const int scale=std::max(1,gr_scale());
                const int w=screen.width ? screen.width : 320;
                const int h=screen.height ? screen.height : 240;
                const size_t used=std::strlen(osd);
                std::snprintf(osd+used,sizeof(osd)-used,"  |  %dx%d (%dx)",w*scale,h*scale,scale);
                if (g_runtime_perf.enabled && std::getenv("AC1_UI_DIR"))
                    unity_perf_report(osd,sizeof(osd));
                unity_counter(osd);''')
    if src.name=='psx_cycles.c':
        # Compiled and overlay interrupt checks can report the same poll twice
        # in one guest cycle. A duplicate must not erase the measured period.
        header=source/'games/armored-core/mission_wait.h'
        wait=header.read_text()
        anchor='    const int stable = load_poll.pc == pc && load_poll.sp == sp &&'
        assert wait.count(anchor)==1
        wait=wait.replace(anchor,'''    if (!delta && !writes && load_poll.pc == pc && load_poll.sp == sp &&
        load_poll.io == g_mmio_access_count) return;
'''+anchor)
        # OpenBIOS mcWaitForStatus scans four status words, then loops.
        # Only recognize the end of a complete unsuccessful scan. Reuse the
        # game's measured-period and next-device-deadline checks below.
        def wait_change(a,b):
            nonlocal wait
            assert wait.count(a)==1
            wait=wait.replace(a,b)
        # Run only the validated SCUS-94182 timer poll at normal speed.
        # Keep the generic idle detector and all turbo pacing disabled.
        wait_change('    if (vsync) {\n        if (sp', """    if (pc == TITLE_WAIT_PC) {
        extern int ac1_mission_wait;
        if (!ac1_mission_wait || g_idle_skip_enabled || g_idle_note_suppress ||
            g_psx_guest_time_frozen || g_psx_savestate_pending || g_psx_call_bail ||
            g_precise_mode || g_ls_mode || g_ls_replay_active || psx_in_device_service ||
            s_psx_gcs_live != 1 || psx_selfcheck_resim_active()) return;
        const uint32_t skip = title_wait_skip(cpu, psx_cycle_count, g_guest_store_count,
            g_mmio_access_count, psx_cycle_count - s_devices_synced_cycle);
        if (skip) {
            ++g_idle_skip_count;
            g_idle_skip_cycles += skip;
            g_idle_skip_last_pc = pc;
            g_idle_skip_last_quantum = title_wait_period();
            psx_advance_cycles(skip);
        }
        return;
    }
    const int bios_card = pc == 0xBFC07694u;
    if (bios_card) {
        extern uint32_t memory_get_bios_checksum(void);
        if (memory_get_bios_checksum()!=0xC4DAEB88u ||
            cpu->gpr[2]!=0xAEACu || cpu->gpr[3]!=0 || cpu->gpr[4]!=0x10000u ||
            cpu->gpr[5]!=4 || cpu->gpr[6]!=0 || cpu->gpr[16]!=4 ||
            (ra!=0xBFC02B5Cu && ra!=0xBFC02800u)) return;
    } else if (vsync) {
        if (sp""")
        wait_change('    if (vsync) {\n        /* PsyQ', """    if (bios_card) {
        if (writes || load_word(ram,0x4C00) || load_word(ram,0xAE9C) ||
            load_word(ram,0xAEA0) || load_word(ram,0xAEA4) || load_word(ram,0xAEA8)) return;
    } else if (vsync) {
        /* PsyQ""")
        if not windows:
            # The qualifier has two callers of the same guarded queue poll.
            # Accept only their measured, stable compiled/interpreted periods.
            # Keep the stock device deadline, original caller and queue checks.
            wait_change("ra != 0x800517D8u || sp != 0x801FFE30u",
                        "ra != 0x800517D8u || (sp != 0x801FFE30u && sp != 0x801FFE48u)")
            wait_change("""        if (load_word(ram, 0x1FFE44) != 0x800553ECu ||
            load_word(ram, 0x4A260) == load_word(ram, 0x4A264) ||
            mission_words_hash(ram + 0x517C8, 26) != 0x98B331DEu ||
            mission_words_hash(ram + 0x553E4, 5) != 0xAAF48524u ||""",
                        """        const uint32_t parent = load_word(ram, (sp & 0x1fffffu) + 0x14);
        if (sp == 0x801FFE30u && parent == 0x800553ECu) {
            if (mission_words_hash(ram + 0x553E4, 5) != 0xAAF48524u) return;
        } else {
            extern int ac1_qualification_poll(void);
            if (pc != 0x80029B40u || writes != 77 || (delta != 28 && delta != 51) ||
                g_psx_guest_time_frozen || !ac1_qualification_poll()) return;
            if (sp == 0x801FFE48u && parent == 0x800A41ECu) {
                if (mission_words_hash(ram + 0xA41DC, 7) != 0x0C874174u) return;
            } else if (sp == 0x801FFE30u && parent == 0x80096534u) {
                if (mission_words_hash(ram + 0x96524, 7) != 0xDDEDA466u) return;
            } else return;
        }
        if (load_word(ram, 0x4A260) == load_word(ram, 0x4A264) ||
            mission_words_hash(ram + 0x517C8, 26) != 0x98B331DEu ||""")
        (out/'unity_wait.h').write_text(wait)
        change('#include PSX_TURBO_WAIT_HEADER','#include "unity_wait.h"')
    if src.name=='autocompile.c' and not windows:
        # The bridge retains the worker CPU mask when it pins the game thread.
        # Restore that mask for overlay builds before the compiler spawns jobs.
        code='#ifndef _GNU_SOURCE\n#define _GNU_SOURCE\n#endif\n#include <sched.h>\n'+code
        change('    pid_t pid = fork();','''    cpu_set_t workers;
    const int restore_workers = getenv("AC1_SIM_CORE") && getppid()>1 &&
        sched_getaffinity(getppid(),sizeof(workers),&workers)==0;
    pid_t pid = fork();''')
        change('        (void)nice(10);','''        if (restore_workers) (void)sched_setaffinity(0,sizeof(workers),&workers);
        (void)nice(10);''')
    
    if src.name=='interrupts.c':
        change('wait_pc == 0x80029B40u))', 'wait_pc == 0x80029B40u || wait_pc == 0xBFC07694u || wait_pc == 0x8005721Cu))')
    if src.name=='memcard.c' and not windows:
        # AC1 rewrites whole blocks even for an unchanged save. Check the
        # mounted raw file too, since states can replace the in-memory data.
        change('int memcard_write_sector(int card, int sector, const uint8_t* buf) {', """
static int unity_card_matches_disk(const MemCard *c) {
    if (c->dirty || c->flush_result || !c->filepath[0] || extension_save ||
        c->extension_size || c->extension_read_failed || c->extension_codec_failed)
        return 0;
    int fd = open(c->filepath, O_RDWR | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return 0;
    struct stat st;
    int same = fstat(fd,&st)==0 && S_ISREG(st.st_mode) && st.st_size==MEMCARD_SIZE;
    uint8_t chunk[8192];
    for (size_t pos=0; same && pos<MEMCARD_SIZE; pos+=sizeof chunk)
        same = read(fd,chunk,sizeof chunk)==(ssize_t)sizeof chunk &&
               !memcmp(chunk,c->data+pos,sizeof chunk);
    return close(fd)==0 && same;
}

int memcard_write_sector(int card, int sector, const uint8_t* buf) {""")
        change('    memcpy(cards[card].data + sector * MEMCARD_SECTOR_SIZE, buf, MEMCARD_SECTOR_SIZE);',
               """    uint8_t *dst=cards[card].data + sector * MEMCARD_SECTOR_SIZE;
    if (!memcmp(dst,buf,MEMCARD_SECTOR_SIZE) && unity_card_matches_disk(&cards[card]))
        return 0;
    memcpy(dst,buf,MEMCARD_SECTOR_SIZE);""")

    if src.name=='pgxp_session.cpp':
        change('    const PSXPgxpSessionArm arm = psx_pgxp_session_resolve(&in);',
               """    // The Unity launcher exposes one canonical PGXP feature. Old
    // settings files may still hold explicit false values from the old hub.
    if (in.mod_enabled && std::getenv("AC1_UNITY_RENDER_CHILD")) {
        in.player_geometry_set=0;
        in.player_texture_set=0;
    }
    const PSXPgxpSessionArm arm = psx_pgxp_session_resolve(&in);""")
    if src.name=='main.cpp':
        change('SDL_Window* sdl_window = nullptr;', 'SDL_Window* sdl_window = nullptr;\n#include "input.inc"')
        # Keep the player's Unity presentation preference when the generic
        # runtime settings dialog saves. The legacy native blender stays off.
        change('static int           g_frame_interpolation = 0; /* retired legacy presentation */',
               'static int           g_frame_interpolation = 0; /* retired legacy presentation */\nstatic bool unity_interpolation_preference=false;')
        change('            g_frame_interpolation_fps = gc.runtime.video_frame_interpolation_fps;',
               '            unity_interpolation_preference=gc.runtime.video_frame_interpolation;\n            g_frame_interpolation_fps = gc.runtime.video_frame_interpolation_fps;')
        change('        if (us.has_frame_interpolation)\n            g_frame_interpolation = 0; /* retired legacy presentation */',
               '        if (us.has_frame_interpolation) unity_interpolation_preference=us.frame_interpolation;')
        change('seed.frame_interpolation = (g_frame_interpolation != 0);',
               'seed.frame_interpolation = unity_interpolation_preference;')
        change('                g_frame_interpolation_fps = seed.frame_interpolation_fps;',
               '                unity_interpolation_preference=seed.frame_interpolation;\n                g_frame_interpolation_fps = seed.frame_interpolation_fps;')
        change('ls.frame_interp = g_mod_owned_baseline.captured ? g_mod_owned_baseline.values.frame_interpolation : g_frame_interpolation;',
               'ls.frame_interp = unity_interpolation_preference;')
        change('            g_frame_interpolation_fps = ls.frame_interp_fps;',
               '            unity_interpolation_preference=ls.frame_interp!=0;\n            g_frame_interpolation_fps = ls.frame_interp_fps;')
        change('SDL_PollEvent(&ev)', 'ac_poll(&ev)')
        # Unity window close goes through the SDL shutdown path. Join the
        # reader and stop the GL owner before static storage is released.
        change('static void shutdown_runtime(void) {\n    psx_local_mouse_clear();',
               'static void shutdown_runtime(void) {\n    if (ac_io) { ac_skip_summary(); ac_preload_disable(); }\n    psx_local_mouse_clear();')
        change('    debug_server_shutdown();\n    if (g_vk_active) {',
               '''    debug_server_shutdown();
    if (ac_io && g_gl_active) {
        gl_renderer_render_thread_stop();
        recomp_overlay_detach();
        gl_renderer_shutdown();
        g_gl_active = false;
    }
    if (g_vk_active) {''')
        change('        if (host_pad_layer(&host_word, host_st, &host_lt, &host_rt))\n            return capture_host_layer_pad(out, host_word, host_st, guarded,\n                                          host_view);',
               """        if (host_pad_layer(&host_word, host_st, &host_lt, &host_rt)) {
            if (!host_view) ac_set_combat(false);
            return capture_host_layer_pad(out, host_word, host_st, guarded,host_view);
        }""")
        change('    if ((p.kind == 0 && !dev_here) || p.kind == 3 || p.kind == 4) return 0;',
               """    if ((p.kind == 0 && !dev_here) || p.kind == 3 || p.kind == 4) {
        if (!s && !host_view) ac_set_combat(false);
        return 0;
    }""")
        change('    if (guarded) {\n        out->buttons = 0xFFFFu;\n        out->lx = out->ly = out->rx = out->ry = 0x80u;\n        if(frame_type==SIO_PAD_NEGCON)',
               """    // Report actual local combat control to Unity. The cursor stays
    // free in title screens, replays, paused menus and Link VS.
    const AcHardLock::Layout* mouse_layout=nullptr;
    if (!s && !host_view && ac_io) {
        if (!guarded && !eff_analog && !p.steering_wheel && ac_hard_lock.profile &&
            g_psx_ram && !sio1_link_active && !psx_netplay_active()) {
            for (int i=0;i<ac_hard_lock.profile->count;++i) {
                const auto& l=*ac_hard_lock.profile->layouts[i];
                if (AcHardLock::Session::control_overlay_valid(l,g_psx_ram) &&
                    AcHardLock::Session::is_p1_active(l,g_psx_ram) &&
                    (!l.replay_flag || !g_psx_ram[l.replay_flag]) &&
                    AcHardLock::Session::u16(g_psx_ram,l.actor_base+l.off.actor_ap)) {
                    mouse_layout=&l;
                    break;
                }
            }
        }
        ac_set_combat(mouse_layout!=nullptr);
    }
    if (guarded) {
        out->buttons = 0xFFFFu;
        out->lx = out->ly = out->rx = out->ry = 0x80u;
        if(frame_type==SIO_PAD_NEGCON)""")
        change('        btn &= dev_all_controllers_buttons(suppress_stick);', """        btn &= dev_all_controllers_buttons(suppress_stick);
    if (mouse_layout && ac_relative_aim) {
        // The game stores active-high button masks in the reverse byte order
        // of the SIO pad word. Use its own control assignments.
        const auto binding=[&](int action) -> uint16_t {
            if (action<1 || action>12) return 0;
            uint16_t value=AcHardLock::Session::u16(g_psx_ram,
                mouse_layout->state+mouse_layout->off.bindings+2*(action-1));
            return uint16_t((value>>8)|(value<<8));
        };
        const int actions[]={g_player_mouse_left_action,g_player_mouse_right_action,
                             g_player_mouse_middle_action};
        const int bits[]={1,2,32};
        for (int i=0;i<3;++i) {
            // Weapon switching is a press, while firing and other actions
            // may be held. Preserve clicks that cross two input polls.
            const bool clicked=SDL_GetTicks()<ac_aim_click_until[i];
            const bool pressed=clicked || (actions[i]!=5 && (ac_aim_buttons&bits[i]));
            if (pressed) btn &= ~binding(actions[i]);
        }
        if (!ac_hard_lock.is_locked() && SDL_GetTicks()-ac_aim_time<=40) {
            const uint16_t yaw=binding(3)|binding(4), pitch=binding(10)|binding(12);
            if (ac_aim_x && (btn&yaw)==yaw) {
                btn &= ~binding(ac_aim_x<0 ? 3 : 4);
                if (ac_native_analog) ac_axes.yaw=AcAnalog::Sticks::response(std::min(127,std::abs(ac_aim_x)*8));
            }
            if (ac_aim_y && (btn&pitch)==pitch) {
                btn &= ~binding(ac_aim_y<0 ? 10 : 12);
                if (ac_native_analog) ac_axes.pitch=AcAnalog::Sticks::response(std::min(127,std::abs(ac_aim_y)*8));
            }
        }
    }""")
        change('if (ev.button.button == SDL_BUTTON_MIDDLE &&',
               """if (((ac_relative_aim && ac_combat_active) ?
                     ((ev.button.button==SDL_BUTTON_LEFT && g_player_mouse_left_action==13) ||
                      (ev.button.button==SDL_BUTTON_RIGHT && g_player_mouse_right_action==13) ||
                      (ev.button.button==SDL_BUTTON_MIDDLE && g_player_mouse_middle_action==13)) :
                     ev.button.button==SDL_BUTTON_MIDDLE) &&""")
        change('static bool host_hotkey_input_focused(void) {','static bool host_hotkey_input_focused(void) {\n    if(ac_io) return ac_active;')
        # Unity owns the visible window. Remember its mode even when a hidden
        # worker or gamescope would force SDL into a different mode. The native
        # player keeps its original startup, hotkeys and fullscreen handling.
        change('    if (g_hidden_window) {\n        win_flags &=',
               '    ac_attach();\n    if (!ac_io && g_hidden_window) {\n        win_flags &=')
        change('if (force_no_launcher) g_fullscreen = 1;',
               'if (force_no_launcher && !std::getenv("AC1_UNITY_RENDER_CHILD")) g_fullscreen = 1;')
        change('    sdl_window = SDL_CreateWindow(', '''    if (ac_io) {
        win_flags=SDL_WINDOW_HIDDEN | (win_flags & (SDL_WINDOW_OPENGL | SDL_WINDOW_VULKAN));
        game_w=AC1_WIDTH; game_h=AC1_HEIGHT;
        if (g_video_win_w <= 0) g_video_win_w=1280;
    }
    sdl_window = SDL_CreateWindow(''')
        change('if (psx_window_fullscreen_set(sdl_window, &s_window_fullscreen, g_fullscreen)',
               'if (!ac_io && psx_window_fullscreen_set(sdl_window, &s_window_fullscreen, g_fullscreen)')
        change('host_keymap_match_event(HOST_KEYMAP_FULLSCREEN,',
               '!ac_io && host_keymap_match_event(HOST_KEYMAP_FULLSCREEN,')
        change('v->fullscreen = s_window_fullscreen.mode;',
               'v->fullscreen = ac_io ? g_fullscreen : s_window_fullscreen.mode;')
        change('    if ((m & PSX_VIDEO_LIVE_FULLSCREEN) &&', '''    if (ac_io && (m & PSX_VIDEO_LIVE_FULLSCREEN)) {
        g_fullscreen = next->fullscreen;
    } else if ((m & PSX_VIDEO_LIVE_FULLSCREEN) &&''')
        change('v.fullscreen = ls.fullscreen ? (v.fullscreen ? v.fullscreen : 1) : 0;',
               'v.fullscreen = ac_io ? ls.fullscreen : (ls.fullscreen ? (v.fullscreen ? v.fullscreen : 1) : 0);')
        # Publish accepted output changes from the session host so both menus
        # share one sidecar. The Unity channel alone resizes the GL drawable.
        anchor='#include "unity_live.inc"'
        change(anchor,anchor+'\n'+(project/'Bridge/menu-display.inc').read_text())
        change('        live_setting(setting).pending = value;',
               '        live_setting(setting).pending = value;\n        unity_display_change(setting, value);')
        change('        g_ovl_sess_scale = value;',
               '        g_ovl_sess_scale = value;\n        unity_display_change(setting, value);')
        change('PSX_MENU_SESSION_WINDOW_SCALE: return sdl_window && s_window_fullscreen.mode == 0;',
               'PSX_MENU_SESSION_WINDOW_SCALE: return sdl_window && (ac_io || s_window_fullscreen.mode == 0);')
        change('        if (sdl_window && s_window_fullscreen.mode == 0) {\n            const int w = scale * 320;',
               '''        if (ac_io) {
            g_video_win_w = scale * 320;
        } else if (sdl_window && s_window_fullscreen.mode == 0) {
            const int w = scale * 320;''')
        # The shared framebuffer fallback is used when the GL/Vulkan provider
        # is absent. Show the same pixel dimensions as the main provider.
        change('        *value_out = std::max(1, std::min(4, (runtime_menu_window_width() + 160) / 320));',
               '''        {
            int w=0,h=0;
            ac_menu_display(&w,&h);
            int step=psx_runtime_menu_output_choices(g_video_aspect_num,g_video_aspect_den,w,h);
            *value_out=step ? step : std::clamp((runtime_menu_window_width()+160)/320,1,8);
        }''')
        change('*value_out = s_window_fullscreen.mode;',
               '''{
            const int live=ac_menu_display(nullptr,nullptr);
            *value_out = live>=0 ? live : ac_io ? g_fullscreen : s_window_fullscreen.mode;
        }''')
        change('        if (psx_window_fullscreen_set(sdl_window, &s_window_fullscreen, value)',
               '''        if (ac_io) {
            PsxHostVideoSettings video{};
            psx_video_current(&video);
            video.fullscreen = value;
            ac_menu_fullscreen(value);
            psx_video_apply_live(&video);
            return 1;
        }
        if (psx_window_fullscreen_set(sdl_window, &s_window_fullscreen, value)''')
        change('if (!sdl_window || s_window_fullscreen.mode != 0 || value < 1 || value > 4)',
               'if (!sdl_window || (!ac_io && s_window_fullscreen.mode != 0) || value < 1 || value > 8)')
        change('        const int w = value * 320;\n        SDL_SetWindowSize(',
               '''        const int w = value * 320;
        if (ac_io) {
            g_video_win_w = w;
            unity_display_change(PSX_MENU_SESSION_WINDOW_SCALE, value);
            return 1;
        }
        SDL_SetWindowSize(''')
        change('if (setting == PSX_MENU_SETTING_WINDOW_SCALE) return s_window_fullscreen.mode == 0;',
               'if (setting == PSX_MENU_SETTING_WINDOW_SCALE) return ac_io || s_window_fullscreen.mode == 0;')
        change('    psx_video_telemetry_present(SDL_RenderPresent(renderer)', '    ac_software(renderer);\n    psx_video_telemetry_present(SDL_RenderPresent(renderer)')
        entry='int main(int argc, char** argv) {'
        change(entry, (project/'entry.inc').read_text())
    if src.name=='gpu_gl_renderer.c':
        # PSXRecomp 96f7c9b7d. Keep all authoritative dirty-region updates
        # and the original ring whenever a listener or trace is active.
        change('    GlCohEvent *e = &s_coh_ring[s_coh_seq % GL_COH_RING_CAP];',
               '''#if defined(PSX_NO_DEBUG_TOOLS) && defined(PSX_QUIET_DISPLAY_HISTORY) && PSX_QUIET_DISPLAY_HISTORY
    extern _Atomic int ac1_quiet_gl_history;
    if (!atomic_load_explicit(&ac1_quiet_gl_history, memory_order_relaxed))
#endif
    {
        GlCohEvent *e = &s_coh_ring[s_coh_seq % GL_COH_RING_CAP];''')
        change('''    e->frame = (uint32_t)s_frame_count;
    e->kind  = (uint8_t)kind;
    e->x0 = (int16_t)x0; e->y0 = (int16_t)y0;
    e->x1 = (int16_t)x1; e->y1 = (int16_t)y1;
    s_coh_seq++;''',
               '''        e->frame = (uint32_t)s_frame_count;
        e->kind  = (uint8_t)kind;
        e->x0 = (int16_t)x0; e->y0 = (int16_t)y0;
        e->x1 = (int16_t)x1; e->y1 = (int16_t)y1;
        s_coh_seq++;
    }''')
        import json
        shared=(project/'Bridge/world-mip.inc').read_text()
        marker='    "vec4 hd_texel_filtered('
        change(marker,'    '+json.dumps(shared)+'\n'+marker)
        # Preserve explicit GL filtering, which already uses textureGrad.
        # Point-filtered HD worlds use the same bounded levels as Vulkan.
        change('    "    rgb=hd.rgb;\\n"', '''    "    rgb=hd.rgb;\\n"
    "    if ((v_filter & 32)!=0 && fmode==0 && hd.a==1.0)\\n"
    "      rgb=worldMip(u_hd_texture,(uv-v_hd_source.xy)/v_hd_source.zw,dx,dy,v_hd_source,v_limits,rgb);\\n"''')
        change('void gl_renderer_present(const uint32_t *pixels,',
               '#include "offscreen.h"\nstatic AC1Movie ac_gl_movie;\nvoid gl_renderer_present(const uint32_t *pixels,')
        change('    } else { ac_movie_stop(); gpu_fmv_hd_reset_tracking(); }',
               """        if (!host_osd_needs_present() && !psx_host_ui_capture_active())
            ac_gl_movie=(AC1Movie){pixels,src_w,src_h,linear ? s_fmv_filter_cfg : 0};
    } else { ac_movie_stop(); gpu_fmv_hd_reset_tracking(); }""")
        change('    gl_present_swap();', '    gl_present_swap();\n    ac_gl_movie.pixels=NULL;')
        change('typedef struct RthOvHdr {', 'typedef struct RthOvHdr {\n    AcSkipTiming skip;')
        change('    hd.latency_frame=latency_ring_current_frame();',
               '    hd.skip=ac_skip_timing();\n    hd.latency_frame=latency_ring_current_frame();')
        change('    const int stale = rt_frames_ahead() >= 2 && !skipped_last;', """    const int ahead = rt_frames_ahead();
    int stale = ahead >= 2 && !skipped_last;
    if (ahead == 1 && !skipped_last) {
        RthOvHdr frame;
        memcpy(&frame, p, sizeof frame);
        if (frame.skip.period)
            stale = ac_skip_late_gl(frame.skip, ahead,
                frame.needs_present || frame.has || frame.slide != 0.0f,
                skipped_last, ac_last_picture(), SDL_GetPerformanceCounter());
        if (stale) ac_skip_event(AC_SKIP_GL,frame.skip.turbo);
    }""")
        # The Unity pack buffer belongs to the composing GL context.
        change('static GLuint s_raw_pbo = 0;',
               'static void ac_gl_readback_close(void);\nstatic GLuint s_raw_pbo = 0;')
        change('        if (s_raw_pbo) p_glDeleteBuffers(1, &s_raw_pbo);',
               '        ac_gl_readback_close();\n        if (s_raw_pbo) p_glDeleteBuffers(1, &s_raw_pbo);')
        change('static void gl_window_swap(void) {', '#include "gl-direct.inc"\nstatic void gl_window_swap(int slot) {\n    ac_gl_capture(slot);')
        change('    gl_window_swap();', '    gl_window_swap(slot);')
        change('if (!s_pt_on) { gl_window_swap(); return; }',
               'if (!s_pt_on) { gl_window_swap(-1); return; }\n    ac_queue_movie(pt_current());')
    if windows:
        # The Windows CRT rename fails when the previous frame is still present.
        for old in ['std::rename(tmp.c_str(),path.c_str())','std::rename(temp.c_str(),path.c_str())',
                    'std::rename((base+"next").c_str(),(base+"draw").c_str())']:
            if old in code:
                code = '#ifndef WIN32_LEAN_AND_MEAN\n#define WIN32_LEAN_AND_MEAN\n#endif\n#include <windows.h>\n' + code.replace(old,'(!MoveFileExA('+old[12:-1]+',MOVEFILE_REPLACE_EXISTING))')
    src.write_text(code)

def pp_arithmetic_source(code):
    """Specialize ADD/SUB half shadows only in the private PP target."""
    unit = code.index("static void alu_halves(uint32_t instr, uint32_t result, uint32_t s1, uint32_t s2) {")
    start = code.index("        case 0x20: case 0x21:", unit)
    stop = code.index("        default:", start)
    block = code[start:stop]

    def replace_once(old, new):
        nonlocal block
        if block.count(old) != 1:
            raise ValueError("Review Phantasma PGXP arithmetic against the current framework")
        block = block.replace(old, new)

    # MOVE carries depth, projection and optional provenance. Keep the full
    # snapshot of its one input, even in memory-only mode or a self-move.
    replace_once("""            const PGXPTemp *a = gpr_shadow(rs, &ca);
            const PGXPTemp *b = gpr_shadow(rt, &cb);
""", "")
    replace_once("const PGXPTemp *m = (rt == 0) ? a : b;",
                 "const PGXPTemp *m = gpr_shadow(rt == 0 ? rs : rt, &ca);")
    replace_once("""            if (!s_cpu_mode) { pv_reset(dst, result); return; }
            /* add/sub: require at least one tracked component and halves
             * that combined independently (no cross-half carry). */
            if (!halves_independent(s1, s2, result, is_sub) ||
                (!comp_tracked(a, s1, 0) && !comp_tracked(a, s1, 1) &&
                 !comp_tracked(b, s2, 0) && !comp_tracked(b, s2, 1))) {
                pv_reset(dst, result);
                return;
            }
""", """            // A carry or borrow across halves cannot produce a precise pair.
            if (!s_cpu_mode || !halves_independent(s1, s2, result, is_sub)) {
                pv_reset(dst, result);
                return;
            }
            // Arithmetic drops source tokens. Borrow the live register records
            // until writing back. Only a register overwritten by rd needs saving.
            const PGXPValue *a = rs ? &s_gpr[rs] : &kNoShadow;
            const PGXPValue *b = &s_gpr[rt]; // rt == 0 was handled as MOVE above
            if (!comp_tracked(a, s1, 0) && !comp_tracked(a, s1, 1) &&
                !comp_tracked(b, s2, 0) && !comp_tracked(b, s2, 1)) {
                pv_reset(dst, result);
                return;
            }
            if (dst == a || dst == b) {
                static_cast<PGXPValue&>(ca) = *dst;
                if (dst == a) a = &ca;
                if (dst == b) b = &ca;
            }
""")
    return code[:start] + block + code[stop:]


def stage_opening_operations(pgxp):
    """Specialize the ordinary path. Keep tracking and checkpoint writes exact."""
    from hashlib import sha256
    if sha256(pgxp.encode()).hexdigest() != 'e3082eff849d6bf53b24314a82e95755cac8aa6e86f6c58cf42338e7f1308c8f':
        raise ValueError('Check geometry operations against the selected framework')
    def change(before, after):
        nonlocal pgxp
        if pgxp.count(before) != 1:
            raise ValueError('Review the geometry operation at ' + before[:60])
        pgxp = pgxp.replace(before, after)
    change(r'''}

static void note_store(uint32_t op, uint32_t reg, const PGXPValue *src,
                       uint32_t addr, uint32_t value, const PGXPValue *dst) {
#ifdef PSX_NO_DEBUG_TOOLS
    if (ac1_unity_quiet_writes) return;
#endif
    if (!s_store_ring) return;
    PGXPStoreRecord *r = &s_store_ring[s_store_seq % PGXP_STORE_RING_CAP];
    r->seq = s_store_seq++;
''', r'''}

// Only a live trace needs to preserve the pre-validation value. The
// ring, sequence, checkpoint, lineage and projection rules stay intact.
static inline bool recording_store() {
#ifdef PSX_NO_DEBUG_TOOLS
    if (ac1_unity_quiet_writes) return false;
#endif
    return s_store_ring!=nullptr;
}
static void note_store(uint32_t op, uint32_t reg, const PGXPValue *src,
                       uint32_t addr, uint32_t value, const PGXPValue *dst) {
    if (!recording_store()) return;
    PGXPStoreRecord *r = &s_store_ring[s_store_seq % PGXP_STORE_RING_CAP];
    r->seq = s_store_seq++;
''')
    change(r'''static inline PGXPValue *pgxp_ptr_w(uint32_t addr) {
    PGXPValue *pv = pgxp_ptr(addr);
    ck_note(pv, addr);
    return pv;
}
''', r'''static inline PGXPValue *pgxp_ptr_w(uint32_t addr) {
    PGXPValue *pv = pgxp_ptr(addr);
    if (s_ck_depth) ck_note(pv, addr);
    return pv;
}
''')
    change(r'''/* Drop whichever tracked halves no longer match the actual guest word; the
 * depth belongs to the whole vertex, so any half going stale kills it too. */
static inline void pv_validate(PGXPValue *pv, uint32_t actual) {
    if (pv->gen != s_gen) return;
    uint32_t diff = pv->value ^ actual;
    if (diff) {
        pv->flags &= (uint16_t)~(PGXP_F_PROJECTION | PGXP_F_UNCLAMPED);
        source_set(pv, 0);
    }
    if ((pv->flags & PGXP_F_VX) && (diff & 0x0000FFFFu))
        pv->flags &= (uint16_t)~(PGXP_F_VX | PGXP_F_DX | PGXP_F_VZ);
''', r'''/* Drop whichever tracked halves no longer match the actual guest word; the
 * depth belongs to the whole vertex, so any half going stale kills it too. */
template<bool lineage = true>
static inline void pv_validate(PGXPValue *pv, uint32_t actual) {
    if (pv->gen != s_gen) return;
    const uint32_t diff = pv->value ^ actual;
    if (!diff) return;
    pv->flags &= (uint16_t)~(PGXP_F_PROJECTION | PGXP_F_UNCLAMPED);
    if (lineage) source_set(pv, 0);
    if ((pv->flags & PGXP_F_VX) && (diff & 0x0000FFFFu))
        pv->flags &= (uint16_t)~(PGXP_F_VX | PGXP_F_DX | PGXP_F_VZ);
''')
    change(r'''/* Mark a slot as "known word, no precision" — keeps `value` current so later
 * half-merges stay keyed correctly. */
static inline void pv_reset(PGXPValue *pv, uint32_t value) {
    pv->x16 = 0; pv->y16 = 0; pv->z = 0;
''', r'''/* Mark a slot as "known word, no precision" — keeps `value` current so later
 * half-merges stay keyed correctly. */
template<bool lineage = true>
static inline void pv_reset(PGXPValue *pv, uint32_t value) {
    pv->x16 = 0; pv->y16 = 0; pv->z = 0;
''')
    change(r'''    pv->value = value;
    pv->gen = s_gen;
    source_set(pv, 0);
}

''', r'''    pv->value = value;
    pv->gen = s_gen;
    if (lineage) source_set(pv, 0);
}

''')
    change(r'''}

extern "C" void psx_pgxp_load(struct CPUState *cpu, uint32_t instr,
                              uint32_t addr, uint32_t value) {
    (void)cpu;
    if (!g_pgxp_active) return;
    ++s_hook_stats.load;
    flush_plain_writes();
    uint32_t rt = f_rt(instr);
    if (rt == 0) return;
''', r'''}

template<bool lineage>
static inline void load_extend_half(PGXPValue *dst,uint32_t addr,uint32_t value) {
    PGXPValue *src = pgxp_ptr(addr);
    int hi_half = (addr >> 1) & 1;
    pv_reset<lineage>(dst, value);
    /* The high half of the extended GPR is a known-exact constant
     * (0/-1 for LH, 0 for LHU): track it so re-packing via sll/or in
     * cpu-mode keeps working. */
    dst->y16 = ((int32_t)value >> 16) << 16;
    dst->flags = PGXP_F_VY;
    if (src && src->gen == s_gen && !(src->flags & PGXP_F_UNCLAMPED)) {
        uint32_t actual_half = (value & 0xFFFFu) << (hi_half ? 16 : 0);
        uint32_t mask = hi_half ? 0xFFFF0000u : 0x0000FFFFu;
        uint16_t want = hi_half ? PGXP_F_VY : PGXP_F_VX;
        if ((src->flags & want) && ((src->value ^ actual_half) & mask) == 0) {
            dst->x16 = hi_half ? src->y16 : src->x16;
            dst->flags |= PGXP_F_VX;
            if (src->flags & (hi_half ? PGXP_F_DY : PGXP_F_DX))
                dst->flags |= PGXP_F_DX;
        }
    }
}

// Straight word transfer while lineage is absent and no render-pass journal
// is open. A stale *source* word is validated in place, exactly like the full
// path. Copy all 36 bytes, including the inactive projection and metadata.
static inline void plain_transfer(PGXPValue *dst,PGXPValue *src,uint32_t value) {
    if (!src || src->gen!=s_gen) { pv_reset<false>(dst,value); return; }
    if (src->value!=value) pv_validate<false>(src,value);
    *dst=*src;
}
#if defined(_MSC_VER)
# define AC_MEMORY_SLOW __declspec(noinline)
#elif defined(__clang__) || defined(__GNUC__)
# define AC_MEMORY_SLOW __attribute__((noinline))
#else
# define AC_MEMORY_SLOW
#endif

static AC_MEMORY_SLOW void full_load(uint32_t instr, uint32_t addr, uint32_t value) {
    uint32_t rt = f_rt(instr);
    if (rt == 0) return;
''')
    change(r'''        PGXPValue *src = pgxp_ptr_w(addr);     /* validation may mutate it    */
        if (src && src->gen == s_gen) {
            pv_validate(src, value);
            pv_copy(dst, src);
        } else {
            pv_reset(dst, value);
''', r'''        PGXPValue *src = pgxp_ptr_w(addr);     /* validation may mutate it    */
        if (src && src->gen == s_gen) {
            if (!s_sources && src->value == value) {
                *dst = *src;
            } else {
                pv_validate(src, value);
                pv_copy(dst, src);
            }
        } else {
            pv_reset(dst, value);
''')
    change(r'''    case 0x21:                                 /* LH                          */
    case 0x25: {                               /* LHU                         */
        PGXPValue *src = pgxp_ptr(addr);
        int hi_half = (addr >> 1) & 1;
        pv_reset(dst, value);
        /* The high half of the extended GPR is a known-exact constant
         * (0/-1 for LH, 0 for LHU): track it so re-packing via sll/or in
         * cpu-mode keeps working. */
        dst->y16 = ((int32_t)value >> 16) << 16;
        dst->flags = PGXP_F_VY;
        if (src && src->gen == s_gen && !(src->flags & PGXP_F_UNCLAMPED)) {
            uint32_t actual_half = (value & 0xFFFFu) << (hi_half ? 16 : 0);
            uint32_t mask = hi_half ? 0xFFFF0000u : 0x0000FFFFu;
            uint16_t want = hi_half ? PGXP_F_VY : PGXP_F_VX;
            if ((src->flags & want) && ((src->value ^ actual_half) & mask) == 0) {
                dst->x16 = hi_half ? src->y16 : src->x16;
                dst->flags |= PGXP_F_VX;
                if (src->flags & (hi_half ? PGXP_F_DY : PGXP_F_DX))
                    dst->flags |= PGXP_F_DX;
            }
        }
        return;
    }
''', r'''    case 0x21:                                 /* LH                          */
    case 0x25: {                               /* LHU                         */
        load_extend_half<true>(dst,addr,value);
        return;
    }
''')
    change(r'''    default:                                   /* LB/LBU/LWL/LWR: untrackable */
        pv_reset(dst, value);
        return;
    }
}

''', r'''    default:                                   /* LB/LBU/LWL/LWR: untrackable */
        pv_reset(dst, value);
        return;
    }
}

extern "C" void psx_pgxp_load(struct CPUState *cpu, uint32_t instr,
                              uint32_t addr, uint32_t value) {
    (void)cpu;
    if (!g_pgxp_active) return;
    ++s_hook_stats.load;
    flush_plain_writes();
    const uint32_t op=f_op(instr);
    if ((op==0x23 || (op & ~4u)==0x21) && !s_sources && !s_ck_depth) {
        const uint32_t rt=f_rt(instr);
        if (!rt) return;
        gpr_written(rt);
        PGXPValue *dst=&s_gpr[rt];
        if (op==0x23) plain_transfer(dst,pgxp_ptr(addr),value);
        else load_extend_half<false>(dst,addr,value);
        return;
    }
    full_load(instr,addr,value);
}

''')
    change(r'''}

extern "C" void psx_pgxp_store(struct CPUState *cpu, uint32_t instr,
                               uint32_t addr, uint32_t value) {
    (void)cpu;
    if (!g_pgxp_active) return;
    ++s_hook_stats.store;
    flush_plain_writes();
    PGXPValue *dst = pgxp_ptr_w(addr);
    if (!dst) return;
''', r'''}

static AC_MEMORY_SLOW void full_store(uint32_t instr, uint32_t addr, uint32_t value) {
    PGXPValue *dst = pgxp_ptr_w(addr);
    if (!dst) return;
''')
    change(r'''    switch (sop) {
    case 0x2B: {                               /* SW                          */
        PGXPValue before;
        std::memset(&before, 0, sizeof before);
        if (src) before = *src;
        if (src && src->gen == s_gen) {
            pv_validate(src, value);
            pv_copy(dst, src);
        } else {
            pv_reset(dst, value);
''', r'''    switch (sop) {
    case 0x2B: {                               /* SW                          */
        const bool record = recording_store();
        PGXPValue before;
        if (record && src) {
            std::memset(&before, 0, sizeof before);
            before = *src;
        }
        if (src && src->gen == s_gen) {
            if (!s_sources && src->value == value) {
                *dst = *src;
            } else {
                pv_validate(src, value);
                pv_copy(dst, src);
            }
        } else {
            pv_reset(dst, value);
''')
    change(r'''            }
        }
        note_store(0x2B, rt, src ? &before : nullptr, addr, value, dst);
        return;
    }
''', r'''            }
        }
        if (record) note_store(0x2B, rt, src ? &before : nullptr, addr, value, dst);
        return;
    }
''')
    change(r'''        pv_kill(dst);
        return;
    }
}

/* ------------------------------------------------------------------------- */
''', r'''        pv_kill(dst);
        return;
    }
}

extern "C" void psx_pgxp_store(struct CPUState *cpu, uint32_t instr,
                               uint32_t addr, uint32_t value) {
    (void)cpu;
    if (!g_pgxp_active) return;
    ++s_hook_stats.store;
    flush_plain_writes();
    if (f_op(instr)==0x2b && !s_sources && !s_ck_depth && !s_cpu_mode && !recording_store()) {
        PGXPValue *dst=pgxp_ptr(addr);
        if (!dst) return;
        const uint32_t rt=f_rt(instr);
        plain_transfer(dst,rt ? &s_gpr[rt] : nullptr,value);
        return;
    }
    full_store(instr,addr,value);
}

#undef AC_MEMORY_SLOW

/* ------------------------------------------------------------------------- */
''')
    change(r'''        if (!dst) return;
        PGXPValue *src = &s_gte[f_rt(instr)];
        const PGXPValue before = *src;
        if (src->gen == s_gen) {
            pv_validate(src, value);
''', r'''        if (!dst) return;
        PGXPValue *src = &s_gte[f_rt(instr)];
        const bool record = recording_store();
        PGXPValue before;
        if (record) before = *src;
        if (src->gen == s_gen) {
            pv_validate(src, value);
''')
    change(r'''            pv_reset(dst, value);
        }
        note_store(0x3A, f_rt(instr), &before, addr, value, dst);
        return;
    }
''', r'''            pv_reset(dst, value);
        }
        if (record) note_store(0x3A, f_rt(instr), &before, addr, value, dst);
        return;
    }
''')
    change(r'''static inline int carry_field(PGXPValue *dst, const PGXPValue *src,
                              uint32_t sval, uint32_t result, int hi_half) {
    if (!half_exact(src, sval, hi_half)) return 0;
    uint32_t sh = hi_half ? 16u : 0u;
    if ((((sval ^ result) >> sh) & 0x7FFu) != 0) return 0;
    /* Keep the precise offset from the operand's integer and rebase it on
     * the result half's integer (equal field, flag bits may differ). */
''', r'''static inline int carry_field(PGXPValue *dst, const PGXPValue *src,
                              uint32_t sval, uint32_t result, int hi_half) {
    uint32_t sh = hi_half ? 16u : 0u;
    if (!src || (((sval ^ result) >> sh) & 0x7FFu) != 0) return 0;
    if (!half_exact(src, sval, hi_half)) return 0;
    /* Keep the precise offset from the operand's integer and rebase it on
     * the result half's integer (equal field, flag bits may differ). */
''')
    change(r'''}

static void alu_bitwise(PGXPValue *dst, const PGXPValue *a, uint32_t s1,
                        const PGXPValue *b, uint32_t s2, uint32_t result) {
    pv_reset(dst, result);
    /* Prefer the operand that is a whole vertex, so a vertex ORed with flags
     * keeps its depth even when the flag word happens to share a field. */
    const PGXPValue *p = a; uint32_t pval = s1;
    const PGXPValue *q = b; uint32_t qval = s2;
    if (!has_depth(a) && has_depth(b)) { p = b; pval = s2; q = a; qval = s1; }
    const PGXPValue *from[2] = { nullptr, nullptr };
    for (int hi = 0; hi < 2; hi++) {
        if (carry_field(dst, p, pval, result, hi))      from[hi] = p;
        else if (carry_field(dst, q, qval, result, hi)) from[hi] = q;
        else if (((hi ? result >> 16 : result) & 0xFFFFu) == 0) {
            /* An exactly-zero half is an exact coordinate (the repack
             * pattern ORs a shifted half into a zero half). */
            if (hi) { dst->y16 = 0; dst->flags |= PGXP_F_VY; }
            else    { dst->x16 = 0; dst->flags |= PGXP_F_VX; }
        }
    }
    if (from[0] && from[0] == from[1])
        keep_depth(dst, from[0], from[0] == p ? q : p);
}

static const PGXPValue kNoShadow = {};

/* Snapshot a source GPR shadow: the destination may alias a source (in-place
''', r'''}

/* Compute the two lanes before writing the destination. This covers
 * rd==rs, rd==rt and rt==rs without copying the projection or asking for
 * source lineage on operations which always drop lineage. */
template<bool immediate>
static void alu_bitwise(PGXPValue *dst, const PGXPValue *a, uint32_t s1,
                        const PGXPValue *b, uint32_t s2, uint32_t result) {
    PGXPValue merged{};
    if (!pv_live(a) && (immediate || !pv_live(b))) {
        if (!(result & 0xFFFFu)) merged.flags |= PGXP_F_VX;
        if (!(result >> 16)) merged.flags |= PGXP_F_VY;
    } else {
        const PGXPValue *p = a, *q = b;
        uint32_t pval = s1, qval = s2;
        if (!immediate && !has_depth(a) && has_depth(b)) {
            p = b; pval = s2; q = a; qval = s1;
        }
        int from[2] = {};
        for (int hi=0; hi<2; ++hi) {
            if (carry_field(&merged,p,pval,result,hi)) from[hi]=1;
            else if (!immediate && carry_field(&merged,q,qval,result,hi)) from[hi]=2;
            else if (((result>>(16*hi)) & 0xffffu)==0)
                merged.flags |= hi ? PGXP_F_VY : PGXP_F_VX;
        }
        if (from[0] && from[0]==from[1]) {
            if (from[0]==1) keep_depth(&merged,p,immediate ? nullptr : q);
            else keep_depth(&merged,q,p);
        }
    }
    dst->x16=merged.x16; dst->y16=merged.y16; dst->z=merged.z;
    dst->flags=merged.flags; dst->value=result; dst->gen=s_gen;
    source_set(dst,0);
}

static const PGXPValue kNoShadow = {};
static inline const PGXPValue *read_gpr_shadow(uint32_t r) {
    return r ? &s_gpr[r] : &kNoShadow;
}
static inline void move_gpr_shadow(PGXPValue *dst,uint32_t r,uint32_t result) {
    const PGXPValue *src=read_gpr_shadow(r);
    if (src->gen!=s_gen) { pv_reset(dst,result); return; }
    if (src!=dst) pv_copy(dst,src);
    pv_validate(dst,result);
}

/* Snapshot a source GPR shadow: the destination may alias a source (in-place
''')
    change(r'''}

static void alu_halves(uint32_t instr, uint32_t result, uint32_t s1, uint32_t s2);

extern "C" void psx_pgxp_region_materialize(struct CPUState *cpu, uint32_t mask,
''', r'''}

template<bool scalar> static void alu_halves(uint32_t instr, uint32_t result, uint32_t s1, uint32_t s2);

extern "C" void psx_pgxp_region_materialize(struct CPUState *cpu, uint32_t mask,
''')
    change(r'''    ++s_hook_stats.alu;
    flush_plain_writes();
    int dst = -1;
    double v = 0.0;
    const int has = s_cpu_mode && alu_scalar(instr, result, s1, s2, &dst, &v);
    alu_halves(instr, result, s1, s2);
    if (dst > 0 && dst < 34) {
        if (has) sc_set(&s_gpr_s[dst], v, result);
''', r'''    ++s_hook_stats.alu;
    flush_plain_writes();
    if (!s_cpu_mode) { alu_halves<false>(instr,result,s1,s2); return; }
    int dst = -1;
    double v = 0.0;
    const int has = alu_scalar(instr, result, s1, s2, &dst, &v);
    alu_halves<true>(instr, result, s1, s2);
    if (dst > 0 && dst < 34) {
        if (has) sc_set(&s_gpr_s[dst], v, result);
''')
    change(r'''}

static void alu_halves(uint32_t instr, uint32_t result, uint32_t s1, uint32_t s2) {
    uint32_t op = f_op(instr);
    PGXPTemp ca, cb;
''', r'''}

template<bool scalar> static void alu_halves(uint32_t instr, uint32_t result, uint32_t s1, uint32_t s2) {
    uint32_t op = f_op(instr);
    PGXPTemp ca, cb;
''')
    change(r'''        if (funct == 0x11 || funct == 0x13) {  /* MTHI / MTLO                 */
            PGXPValue *hl = &s_gpr[funct == 0x11 ? PGXP_REG_HI : PGXP_REG_LO];
            if (s_cpu_mode && rs != 0 && s_gpr[rs].gen == s_gen) {
                pv_validate(&s_gpr[rs], result);
                pv_copy(hl, &s_gpr[rs]);
''', r'''        if (funct == 0x11 || funct == 0x13) {  /* MTHI / MTLO                 */
            PGXPValue *hl = &s_gpr[funct == 0x11 ? PGXP_REG_HI : PGXP_REG_LO];
            if (scalar && rs != 0 && s_gpr[rs].gen == s_gen) {
                pv_validate(&s_gpr[rs], result);
                pv_copy(hl, &s_gpr[rs]);
''')
    change(r'''        case 0x12: {                           /* MFLO                        */
            PGXPValue *hl = &s_gpr[funct == 0x10 ? PGXP_REG_HI : PGXP_REG_LO];
            if (s_cpu_mode && hl->gen == s_gen) {
                pv_validate(hl, result);
                pv_copy(dst, hl);
''', r'''        case 0x12: {                           /* MFLO                        */
            PGXPValue *hl = &s_gpr[funct == 0x10 ? PGXP_REG_HI : PGXP_REG_LO];
            if (scalar && hl->gen == s_gen) {
                pv_validate(hl, result);
                pv_copy(dst, hl);
''')
    change(r'''        case 0x04: case 0x06: case 0x07: {     /* SLLV / SRLV / SRAV          */
            uint32_t sh = (funct < 4) ? f_shamt(instr) : (s2 & 31u);
            const PGXPTemp *src = gpr_shadow(rt, &ca);
            int right = (funct & 3u) != 0;
            pv_reset(dst, result);
            if (!s_cpu_mode || sh != 16 || src->gen != s_gen)
                return;
            if (!right) {                      /* << 16: low comp -> Y        */
                if (comp_tracked(src, s1, 0)) {
''', r'''        case 0x04: case 0x06: case 0x07: {     /* SLLV / SRLV / SRAV          */
            uint32_t sh = (funct < 4) ? f_shamt(instr) : (s2 & 31u);
            if (!scalar || sh != 16) {
                pv_reset(dst, result);
                return;
            }
            const PGXPTemp *src = gpr_shadow(rt, &ca);
            int right = (funct & 3u) != 0;
            pv_reset(dst, result);
            if (src->gen != s_gen) return;
            if (!right) {                      /* << 16: low comp -> Y        */
                if (comp_tracked(src, s1, 0)) {
''')
    change(r'''        }
        case 0x24: case 0x25: case 0x26: case 0x27: {  /* AND/OR/XOR/NOR     */
            const PGXPTemp *a = gpr_shadow(rs, &ca);
            const PGXPTemp *b = gpr_shadow(rt, &cb);
            /* OR with $zero is the MOVE idiom: the whole shadow, depth too. */
            if (funct == 0x25 && (rs == 0 || rt == 0)) {
                const PGXPTemp *m = (rt == 0) ? a : b;
                if (m->gen == s_gen) {
                    pv_copy(dst, m);
                    pv_validate(dst, result);
                } else pv_reset(dst, result);
                return;
            }
            alu_bitwise(dst, a, s1, b, s2, result);
            return;
        }
        case 0x20: case 0x21:                  /* ADD / ADDU                  */
        case 0x22: case 0x23: {                /* SUB / SUBU                  */
            const PGXPTemp *a = gpr_shadow(rs, &ca);
            const PGXPTemp *b = gpr_shadow(rt, &cb);
            int is_sub = (funct == 0x22 || funct == 0x23);
            /* MOVE idioms first - exact, so they run in both tiers. */
            if (rt == 0 || (!is_sub && rs == 0)) {
                const PGXPTemp *m = (rt == 0) ? a : b;
                if (m->gen == s_gen) {
                    pv_copy(dst, m);
                    pv_validate(dst, result);
                } else pv_reset(dst, result);
                return;
            }
            if (!s_cpu_mode) { pv_reset(dst, result); return; }
            /* add/sub: require at least one tracked component and halves
             * that combined independently (no cross-half carry). */
''', r'''        }
        case 0x24: case 0x25: case 0x26: case 0x27: {  /* AND/OR/XOR/NOR     */
            /* OR with $zero is the MOVE idiom: the whole shadow, depth too. */
            if (funct == 0x25 && (rs == 0 || rt == 0)) {
                move_gpr_shadow(dst, rt == 0 ? rs : rt, result);
                return;
            }
            alu_bitwise<false>(dst,read_gpr_shadow(rs),s1,read_gpr_shadow(rt),s2,result);
            return;
        }
        case 0x20: case 0x21:                  /* ADD / ADDU                  */
        case 0x22: case 0x23: {                /* SUB / SUBU                  */
            int is_sub = (funct == 0x22 || funct == 0x23);
            /* MOVE idioms first - exact, so they run in both tiers. */
            if (rt == 0 || (!is_sub && rs == 0)) {
                move_gpr_shadow(dst, rt == 0 ? rs : rt, result);
                return;
            }
            if (!scalar) { pv_reset(dst, result); return; }
            const PGXPTemp *a = gpr_shadow(rs, &ca);
            const PGXPTemp *b = gpr_shadow(rt, &cb);
            /* add/sub: require at least one tracked component and halves
             * that combined independently (no cross-half carry). */
''')
    change(r'''    if (dst_reg == 0) return;
    PGXPValue *dst = &s_gpr[dst_reg];
    const PGXPTemp *a = gpr_shadow(f_rs(instr), &ca);

    switch (op) {
    case 0x0F: {                               /* LUI: both halves exact      */
''', r'''    if (dst_reg == 0) return;
    PGXPValue *dst = &s_gpr[dst_reg];
    switch (op) {
    case 0x0F: {                               /* LUI: both halves exact      */
''')
    change(r'''    }
    case 0x08: case 0x09: {                    /* ADDI / ADDIU                */
        add_immediate_halves(dst, a, result, s1, f_simm(instr));
        return;
    }
    case 0x0C: case 0x0D: case 0x0E: {         /* ANDI / ORI / XORI           */
        uint32_t imm = instr & 0xFFFFu;
        alu_bitwise(dst, a, s1, nullptr, imm, result);
        /* ORI into a zero low half writes an exact constant there (the
         * lui/ori and repack idioms). */
''', r'''    }
    case 0x08: case 0x09: {                    /* ADDI / ADDIU                */
        const int32_t immediate = f_simm(instr);
        if (!immediate) { move_gpr_shadow(dst,f_rs(instr),result); return; }
        if (!scalar) { pv_reset(dst, result); return; }
        const PGXPTemp *a = gpr_shadow(f_rs(instr), &ca);
        add_immediate_halves(dst, a, result, s1, immediate);
        return;
    }
    case 0x0C: case 0x0D: case 0x0E: {         /* ANDI / ORI / XORI           */
        uint32_t imm = instr & 0xFFFFu;
        alu_bitwise<true>(dst,read_gpr_shadow(f_rs(instr)),s1,nullptr,imm,result);
        /* ORI into a zero low half writes an exact constant there (the
         * lui/ori and repack idioms). */
''')
    if sha256(pgxp.encode()).hexdigest() != '7878093845861f550d524dc3f04f4bd5212f8661fb9f63df5d22e6e193ec0e3a':
        raise ValueError('Review geometry source and save compatibility together')
    return pgxp


def stage_movie_precision(source,pgxp):
    """Separate Linux enhanced movie policy. Hash the selected sources normally."""
    folder=source/'psxrecomp/runtime/src'
    out=folder/'opening'
    out.mkdir(exist_ok=True)
    def pair(s,marker,repl):
        if s.count(marker)!=1:
            raise ValueError('Check opening precision hook: '+marker)
        return s.replace(marker,repl)
    def start(s,marker,body):
        if s.count(marker)!=1:
            raise ValueError('Check opening precision entry: '+marker)
        at=s.index('{',s.index(marker))+1
        return s[:at]+'\n    '+body+s[at:]
    m='static inline void recompute_active(void) {'
    pgxp=pair(pgxp,m,'static int s_opening_only=0;\n'+m)
    pgxp=pair(pgxp,'((s_enabled || s_source_tracking) && s_suppress == 0)',
              '((s_enabled || s_source_tracking) && s_suppress == 0 && !s_opening_only)')
    m='    if (s_suppress != 0) { s_deferred_invalidate = 1; return; }'
    pgxp=pair(pgxp,m,m+'\n    if (s_opening_only) { s_opening_only=0; recompute_active(); }')
    for func in ('pgxp_set_cpu_mode','pgxp_set_preserve_projection','pgxp_set_culling'):
        pgxp=start(pgxp,'void '+func+'(int enabled)',
                   'if (enabled && s_opening_only) pgxp_invalidate_all();\n   ')
    m='static int ck_in_pass(void) { return s_ck_depth != 0; }'
    pgxp=pair(pgxp,m,m+'\n\n'+(project/'Bridge/movie-precision.inc').read_text())
    for func in ('pgxp_gte_push_sxy','pgxp_gte_mvmva'):
        pgxp=start(pgxp,'void '+func+'(','if (s_opening_only) ac_opening_precision(0);')
    gpu=(folder/'gpu.c').read_text()
    m='static void gpu_reset_state(int clear_vram) {'
    gpu=pair(gpu,m,'extern int ac_opening_precision(int);\n'+m+'\n    ac_opening_precision(0);')
    m='    if (new_depth != display_depth) {'
    gpu=pair(gpu,m,m+'\n        ac_opening_precision(0);')
    (out/'gpu.c').write_text(gpu)
    (out/'pgxp.cpp').write_text(stage_opening_operations(pgxp))


def stage_ac1_pgxp(source):
    """Apply 86e8c3989 to selected players and their execution manifests."""
    root=source/'psxrecomp'
    runtime=root/'runtime'
    code=(runtime/'src/pgxp.cpp').read_text()
    # In this fork a release can start the diagnostic listener. The CPU
    # writes PGXP records on the same thread that samples the policy once
    # per frame. Keep the ring allocation for a later listener or trace.
    marker='extern "C" void pgxp_note_triangle_detail('
    if code.count(marker)!=1:
        raise ValueError('Check PGXP triangle history entry')
    code=code.replace(marker,'''#ifdef PSX_NO_DEBUG_TOOLS
extern "C" int ac1_unity_quiet_writes;
#endif
'''+marker)
    for signature in (marker, 'static void note_store(', 'static void note_word_miss('):
        if code.count(signature)!=1:
            raise ValueError(f'Check PGXP diagnostics in {signature}')
        start=code.index('{\n',code.index(signature))+2
        code=code[:start]+'''#ifdef PSX_NO_DEBUG_TOOLS
    if (ac1_unity_quiet_writes) return;
#endif
'''+code[start:]
    (runtime/'src/ac1_pgxp.cpp').write_text(code)
    stage_movie_precision(source,code)
    (runtime/'src/pp_pgxp.cpp').write_text(pp_arithmetic_source(code))

    # The same source must be selected for compilation, the shared contract
    # and every precision family. Keep the original for all other targets.
    original='"${PSXRECOMP_ROOT}/runtime/src/pgxp.cpp"'
    runtime_build=runtime/'runtime.cmake'
    text=runtime_build.read_text()
    marker='    add_executable(${target}\n        ${PSXRECOMP_RUNTIME_SOURCES}'
    if text.count(marker)!=1 or text.count(original)!=1:
        raise ValueError('Check PGXP source selection in runtime.cmake')
    text=text.replace(original,'"${_runtime_pgxp}"')
    text=text.replace(marker,'''    set(_runtime_pgxp "${PSXRECOMP_ROOT}/runtime/src/pgxp.cpp")
    if(target STREQUAL "psx-armored-core" OR
       ((target STREQUAL "psx-project-phantasma" OR target STREQUAL "psx-master-of-arena")
        AND CMAKE_SYSTEM_NAME STREQUAL "Linux"
        AND CMAKE_BUILD_TYPE STREQUAL "Release" AND PSXRT_GAME_GENERATED_DISPATCH_C
        AND NOT PSXRT_COSIM AND NOT PSX_DEBUG_TOOLS AND NOT PSXRECOMP_FORCE_SETUP_HOST))
        list(REMOVE_ITEM PSXRECOMP_RUNTIME_SOURCES "${_runtime_pgxp}")
        set(_runtime_pgxp "${PSXRECOMP_ROOT}/runtime/src/ac1_pgxp.cpp")
        set(_opening_window OFF)
        if(AC1_FMV_WINDOW AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_BUILD_TYPE STREQUAL "Release"
           AND PSXRT_GAME_GENERATED_DISPATCH_C AND PSX_EXECUTION_PROFILE STREQUAL "ENHANCED"
           AND NOT PSXRT_COSIM AND NOT PSX_DEBUG_TOOLS AND NOT PSXRECOMP_FORCE_SETUP_HOST
           AND NOT PSX_BLOCK_AUDIO AND NOT PSX_OBSERVATION_TIME AND NOT PSXRT_ORACLE)
            if(AC1_PP_LAZY_PGXP)
                message(FATAL_ERROR "Use one precision experiment at a time")
            endif()
            set(_opening_window ON)
            # Scoped to this generated game target. The standard, Windows,
            # and setup-only targets retain their normal configuration.
            set(PSX_DIRECT_GUEST_MEMORY ON)
            if(CMAKE_C_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
                include(CheckIPOSupported)
                check_ipo_supported(RESULT _ac_ipo_ok LANGUAGES C CXX)
                if(_ac_ipo_ok)
                    set(PSX_RUNTIME_IPO ON)
                endif()
            endif()
            set(_runtime_pgxp "${PSXRECOMP_ROOT}/runtime/src/opening/pgxp.cpp")
            list(REMOVE_ITEM PSXRECOMP_RUNTIME_SOURCES "${PSXRECOMP_ROOT}/runtime/src/gpu.c")
            list(APPEND PSXRECOMP_RUNTIME_SOURCES "${PSXRECOMP_ROOT}/runtime/src/opening/gpu.c")
        endif()
        list(APPEND PSXRECOMP_RUNTIME_SOURCES "${_runtime_pgxp}")
        if((target STREQUAL "psx-project-phantasma" OR target STREQUAL "psx-master-of-arena")
            AND PSX_EXECUTION_PROFILE STREQUAL "ENHANCED"
            AND NOT PSX_BLOCK_AUDIO AND NOT PSX_OBSERVATION_TIME AND NOT PSXRT_ORACLE)
            if(AC1_PP_LAZY_PGXP AND target STREQUAL "psx-project-phantasma")
                list(REMOVE_ITEM PSXRECOMP_RUNTIME_SOURCES "${_runtime_pgxp}")
                set(_runtime_pgxp "${PSXRECOMP_ROOT}/runtime/src/pp_pgxp.cpp")
                list(APPEND PSXRECOMP_RUNTIME_SOURCES "${_runtime_pgxp}")
            endif()
            if(target STREQUAL "psx-master-of-arena")
                set(_combat_clock "${PSXRECOMP_ROOT}/runtime/src/master-of-arena")
            else()
                set(_combat_clock "${PSXRECOMP_ROOT}/runtime/src/project-phantasma")
            endif()
            foreach(_file psx_cycles.c interrupts.c)
                list(REMOVE_ITEM PSXRECOMP_RUNTIME_SOURCES "${PSXRECOMP_ROOT}/runtime/src/${_file}")
                list(APPEND PSXRECOMP_RUNTIME_SOURCES "${_combat_clock}/${_file}")
            endforeach()
        endif()
    endif()
'''+marker)
    marker='    target_link_libraries(${target} PRIVATE chdr-static psx_texture_image_decode)'
    if text.count(marker)!=1:
        raise ValueError('Check runtime target links')
    text=text.replace(marker,marker+'''
    if(_opening_window)
        target_compile_definitions(${target} PRIVATE AC1_FMV_WINDOW=1)
    endif()
    if(_combat_clock)
        target_compile_definitions(${target} PRIVATE PSX_COMBAT_WAIT=1)
        if(target STREQUAL "psx-master-of-arena")
            target_compile_definitions(${target} PRIVATE PSX_MASTER_WAIT=1)
        endif()
    endif()''')
    runtime_build.write_text(text)
    # Keep the shared precision recipes untouched. Include the exact source
    # selected for this target before validating and hashing contract files.
    manifest=root/'cmake/psx_execution_profile.cmake'
    text=manifest.read_text()
    marker='    foreach(_source IN LISTS _selected I_CONTRACT_FILES)\n'
    if text.count(marker)!=1:
        raise ValueError('Check execution contract inputs')
    manifest.write_text(text.replace(marker,marker+'''        if(DEFINED _runtime_pgxp AND _source STREQUAL "${PSXRECOMP_ROOT}/runtime/src/pgxp.cpp")
            set(_source "${_runtime_pgxp}")
        elseif(_combat_clock AND (_source STREQUAL "${PSXRECOMP_ROOT}/runtime/src/psx_cycles.c"
            OR _source STREQUAL "${PSXRECOMP_ROOT}/runtime/src/interrupts.c"))
            get_filename_component(_clock_name "${_source}" NAME)
            set(_source "${_combat_clock}/${_clock_name}")
        endif()
'''))

def stage_combat_wait(source,title,header,sites):
    """Compile and hash the measured title-specific timer path together."""
    runtime=source/'psxrecomp/runtime/src'
    target=runtime/title
    target.mkdir(exist_ok=True)
    # The wait helper itself is part of the generated TU. Every edit therefore
    # participates in both the audio and machine-time manifest fingerprints.
    helper=(source/'games'/title/header).read_text().replace('#pragma once\\\n','')
    guard='#if defined(PSX_TURBO_WAIT_HEADER) && !defined(PSX_COSIM) && !defined(PSX_OBSERVATION_TIME)'
    for name in ('psx_cycles.c','interrupts.c'):
        code=(runtime/name).read_text()
        if code.count(guard)!=1:
            raise ValueError(f'Check {name} poll guard')
        code=code.replace(guard,guard.replace('PSX_TURBO_WAIT_HEADER','PSX_COMBAT_WAIT'))
        if name=='psx_cycles.c':
            if code.count('#include "unity_wait.h"')!=1:
                raise ValueError('Check the title timer include')
            code=code.replace('#include "unity_wait.h"',helper)
            code=code.replace('#include "psx_device_observation.inc"','#include "../psx_device_observation.inc"')
        else:
            start=code.index('        if (!np_active && (wait_pc == 0x80028EF4u')
            end=code.index('            extern void psx_title_load_wait(',start)
            condition=' || '.join(f'wait_pc==0x{pc:08X}u' for pc in sites)
            code=code[:start]+f'        if (!np_active && ({condition})) {{\\\n'+code[end:]
        (target/name).write_text(code)


def prepare(source,windows=False):
    if not __debug__:
        raise RuntimeError('Source transform checks must be enabled')
    for game in ('project-phantasma','master-of-arena'):
        config=source/'games'/game/'game.toml'
        video=config.read_text()
        if 'offer_vulkan' not in video:
            if video.count('[video]')!=1:
                raise ValueError(config)
            config.write_text(video.replace('[video]', '[video]\noffer_vulkan = true'))
    # The SDL driver hooks are internal to the pinned static library.
    # Use the packaged archive when a static toolchain is unavailable.
    build=source/'psxrecomp/runtime/runtime.cmake'
    config=build.read_text()
    marker='    find_package(SDL3 3.4 CONFIG QUIET COMPONENTS SDL3'
    if config.count(marker)!=1: raise ValueError(build)
    config=config.replace(marker, """    if(NOT SDL3_DIR OR NOT EXISTS "${SDL3_DIR}/SDL3staticTargets.cmake")
        set(CMAKE_DISABLE_FIND_PACKAGE_SDL3 TRUE)
    endif()
    find_package(SDL3 3.4 CONFIG QUIET COMPONENTS SDL3-static""")
    config=config.replace('    unset(_PSX_SDL3_HINTS)', """    unset(CMAKE_DISABLE_FIND_PACKAGE_SDL3)
    unset(_PSX_SDL3_HINTS)""")
    build.write_text(config)
    stage_ac1_pgxp(source)
    runtime=source/'psxrecomp/runtime/src'
    ui=source/'recomp-ui/src'
    for name in ('debug_server.c','mod_runtime.cpp','main.cpp','gpu_render.c','gpu_hd_textures.cpp','gpu_vk_renderer.c','vk_menu.inc','gpu_gl_renderer.c','savestate.c',
                 'autocompile.c','psx_cycles.c','interrupts.c','memcard.c','pgxp_session.cpp'):
        patch(source,runtime/name,windows)
    if not windows:
        stage_combat_wait(source,'project-phantasma','project_wait.h',(0x80055644,0x800566C4))
        stage_combat_wait(source,'master-of-arena','master_wait.h',(0x8005D2CC,0x8005E2D0))
    for name in ('psx_menu_provider.cpp','psx_menu_provider_imgui.cpp'):
        patch(source,ui/'consoles/psx'/name,windows)
    patch(source,ui/'common/backends/imgui/runtime_ui_imgui.cpp',windows)
    for name in ('input.inc','gl-direct.inc','frame-skip.h','frame-wait.h','offscreen.h','offscreen.inc','readback.inc','vk-host.inc','triangles.inc','vk-scale.inc','vk-hd.inc'):
        shutil.copyfile(project/'Bridge'/name,runtime/name)
    shutil.copyfile(project/'hd.h',runtime/'hd.h')

if __name__=='__main__':
    prepare(Path(sys.argv[1]).resolve())
