// Menu callbacks may run on the renderer. Only the main thread touches
// gameplay, audio and achievement state. -1 means unavailable for this boot.
struct LiveSetting {
    std::atomic<int> value{-1};
    std::atomic<int> pending{-1};
};
static LiveSetting ac_live[AcMenu::End - AcMenu::First];
static LiveSetting& live_setting(int id) { return ac_live[id - AcMenu::First]; }
static bool live_id(int id) { return id >= AcMenu::First && id < AcMenu::End; }

static uint32_t ac_rewind_entry;
static constexpr int rewind_frames[] = {1, 4, 8, 12, 15};

static constexpr int floor_lines[] = {240, 480, 720, 960, 1200, 1440, 1680, 1920,
                                      PSX_IR_NATIVE, 1080, 2160, 2880, 4320, PSX_IR_DISPLAY};
static_assert(sizeof floor_lines / sizeof *floor_lines == AcMenu::maximum(AcMenu::Floor) + 1);

static void live_init() {
    using namespace AcMenu;
    for (auto& row : ac_live) { row.value = -1; row.pending = -1; }
    live_setting(Deadzone).value = std::min(50, (controller_deadzone * 100 + 16383) / 32767);
    live_setting(Lock30).value = ac_lock_30fps.load();
#ifdef AC1_UNITY_FRAME_SKIP
    if (ac_io && (g_gl_active || g_vk_active)) {
        live_setting(DynamicFrameSkip).value = ac_dynamic_frame_skip;
        std::fprintf(stdout, "AC1 dynamic frame skipping: %s (%s)\n",
                     ac_dynamic_frame_skip ? "on" : "off", g_vk_active ? "Vulkan" : "OpenGL");
    }
#endif
    live_setting(LowLatency).value = g_low_latency_input;
    if (g_player_mouse_aim)
        live_setting(MouseAimSensitivity).value = std::clamp(g_player_mouse_aim_sensitivity, 25, 200);
    if (ac_analog_layout && dual_analog_buttons_offered)
        live_setting(Proportional).value = ac_native_analog != nullptr;
    double speed = manual_fast_forward_multiplier();
    if (speed >= 2 && speed <= 16) live_setting(Speed).value = int(std::lround(speed));
    live_setting(Toggle).value = g_fast_forward_toggle_mode;
    if (!g_ws_adaptive_view)
        live_setting(Aspect).value = g_video_aspect_num * 3 == g_video_aspect_den * 4 ? 0 :
                                    g_video_aspect_num * 9 == g_video_aspect_den * 21 ? 2 : 1;
    if (g_gl_active) {
        if (gl_renderer_dynamic_resolution_ceiling() >= 2 && g_video_dynres_env < 0) {
            live_setting(Dynamic).value = g_dynres.active;
            if (g_video_dynres_min_env == PSX_IR_UNSET)
                for (int i = 0; i <= maximum(Floor); ++i)
                    if (dynres_min_value() == floor_lines[i]) live_setting(Floor).value = i;
        }
        live_setting(MovieFilter).value = g_video_fmv_filter;
    }
    if (g_gl_active || g_vk_active) {
        live_setting(Mipmap).value = g_video_texture_lod != 0;
        live_setting(Anisotropy).value = std::clamp(g_video_aniso, 1, 16);
        const auto* root = std::getenv("AC1_VIDEO_ROOT");
        if (ac_movies_on || (root && *root)) live_setting(Movies).value = ac_movies_on.load();
    }
    for (int id = Soundtrack; id <= Originals; ++id)
        live_setting(id).value = ac_music_menu_option(id, -1);
    if (!std::getenv("PSX_AUDIO_SHADOW")) live_setting(SpuHQ).value = g_audio_spu_hq;
    if (ac_rewind_entry && !std::getenv("PSX_REWIND") && !std::getenv("PSX_REWIND_DEPTH") &&
        !std::getenv("PSX_REWIND_INTERVAL")) {
        live_setting(Rewind).value = g_rewind_enabled;
        live_setting(Depth).value = g_rewind_depth / 50 - 1;
        for (int i = 0; i < 5; ++i)
            if (rewind_frames[i] == g_rewind_interval) live_setting(Interval).value = i;
    }
    if (ac_cheat_profile) live_setting(EnableCheats).value = ac_cheats.flags != 0;
    for (int id = Credits; id <= Weak; ++id)
        if (ac_cheat_profile && (ac_cheat_profile->allowed & bit(id)))
            live_setting(id).value = (ac_cheats.flags & bit(id)) != 0;
}

static bool live_enabled(int id) {
    using namespace AcMenu;
    if (live_setting(id).value < 0) return false;
    if (id > Soundtrack && id <= Originals) return live_setting(Soundtrack).value == 1;
    if (id == DynamicFrameSkip)
        return !live_setting(Lock30).value.load() && !sio1_link_active && !psx_netplay_active();
    if (id == Floor && live_setting(Dynamic).value != 1) return false;
    if (id >= Aspect && id <= Floor) return !mh_netplay_active() && !sio1_link_active;
    if (id >= Rewind && id <= Interval)
        return mh_state_available() && !sio1_link_active && !psx_rewind_title_blocked() &&
               (id == Rewind || live_setting(Rewind).value == 1);
    if (cheat(id) && live_setting(EnableCheats).value != 1) return false;
    if (id == EnableCheats || cheat(id) || id == Proportional || id == MouseAimSensitivity ||
        id == Speed || id == Toggle)
        if (psx_netplay_active() || sio1_link_active) return false;
    if (id == Proportional) {
        const int posted = g_ovl_sess_dual_analog.load();
        return posted >= 0 ? posted != 0 : dual_analog_buttons != 0;
    }
    return true;
}

static void live_service() {
    using namespace AcMenu;
    bool lod_changed = false, rearm = false, update_cheats = false;
    for (int id = First; id < End; ++id) {
        auto& row = live_setting(id);
        if (row.pending.load() < 0) continue;
        const int v = row.pending.exchange(-1);
        if (v < 0) continue;
        if (id >= Soundtrack && id <= Originals) {
            ac_music_menu_option(id, v);
        } else if (id == EnableCheats || cheat(id)) {
            update_cheats = true;
        } else switch (id) {
        case Aspect:
            if (live_enabled(Aspect)) {
                psx_debug_display_aspect(v == 0 ? 4 : v == 1 ? 16 : 21, v ? 9 : 3, 0);
            }
            break;
        case Floor:
        case Dynamic:
            if (!live_enabled(id) || gl_renderer_dynamic_resolution_ceiling() < 2) break;
            if (id == Floor) ac_floor_override = floor_lines[v];
            g_video_dynres = live_setting(Dynamic).value;
            if (g_video_dynres) dynres_setup();
            else {
                g_dynres.active = false;
                gl_renderer_request_internal_scale(gl_renderer_dynamic_resolution_ceiling());
            }
            break;
        case SpuHQ:
            g_audio_spu_hq = v != 0;
            spu_shadow_set_enabled(v);
            break;
        case Rewind: g_rewind_enabled = v; rearm = true; break;
        case Depth: g_rewind_depth = (v + 1) * 50; rearm = true; break;
        case Interval:
            g_rewind_interval = rewind_frames[v];
            psx_rewind_set_interval(g_rewind_interval);
            break;
        case Deadzone:
            controller_deadzone = g_players[0].deadzone = v * 32767 / 100;
            break;
        case MouseAimSensitivity:
            g_player_mouse_aim_sensitivity = std::clamp(v, 25, 200);
            if (!g_overlay_settings_path.empty()) {
                PSXRecompV4::UserSettings settings =
                    PSXRecompV4::load_user_settings(g_overlay_settings_path);
                if (!settings.parse_error) {
                    settings.extra_player_settings["controller.mouse_aim_sensitivity"] =
                        std::to_string(g_player_mouse_aim_sensitivity);
                    (void)PSXRecompV4::save_user_settings(g_overlay_settings_path, settings);
                }
            }
            break;
        case Proportional:
            ac_native_analog = v ? ac_analog_layout : nullptr;
            ac_refresh_input_step();
            ac_axes = {};
            break;
        case LowLatency: g_low_latency_input = v; break;
        case Speed: ac_speed_override = v; break;
        case Toggle:
            g_manual_turbo_latched = 0;
            g_fast_forward_toggle_mode = v != 0;
            break;
        case Mipmap: g_video_texture_lod = v; lod_changed = true; break;
        case Anisotropy: g_video_aniso = v; lod_changed = true; break;
        case MovieFilter:
            ac_fmv_override = g_video_fmv_filter = v;
            gl_renderer_set_fmv_filter(v);
            break;
        case Lock30: ac_lock_30fps = v; break;
        case DynamicFrameSkip:
            ac_dynamic_frame_skip = v != 0;
            std::fprintf(stdout, "AC1 dynamic frame skipping: %s (session)\n", v ? "on" : "off");
            break;
        case Movies: ac_movies_on = v; break;
        }
    }
    if (rearm && live_enabled(Rewind)) {
        psx_rewind_shutdown();
        psx_rewind_set_depth(g_rewind_depth);
        psx_rewind_set_enabled(g_rewind_enabled);
        if (g_rewind_enabled) {
            psx_rewind_configure(memory_get_bios_checksum(), ac_rewind_entry);
            if (!psx_rewind_enabled()) {
                g_rewind_enabled = 0;
                live_setting(Rewind).value = 0;
                host_osd_push("Rewind unavailable", 3000);
            }
        }
    }
    if (update_cheats && ac_cheat_profile && live_enabled(EnableCheats)) {
        unsigned flags = 0;
        if (live_setting(EnableCheats).value == 1)
            for (int id = Credits; id <= Weak; ++id)
                if (live_setting(id).value == 1) flags |= bit(id);
        if (flags && !ac_cheats.flags) {
#ifdef AC1_RETROACHIEVEMENTS
            Achievements::stop_game();
#endif
            host_osd_push("Cheats enabled. Achievements paused for this session.", 5000);
        }
        ac_cheats.p = ac_cheat_profile;
        ac_cheats.flags = flags & ac_cheat_profile->allowed;
    }
    if (lod_changed && g_gl_active) gl_renderer_set_texture_lod(g_video_texture_lod, g_video_aniso);
    if (lod_changed && g_vk_active) vk_renderer_set_texture_lod(g_video_texture_lod, g_video_aniso);
}
