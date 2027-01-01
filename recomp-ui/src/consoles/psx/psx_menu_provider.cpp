// psx_menu_provider.cpp -- recomp-ui as a psxrecomp in-game menu provider
// (recomp_ui_psx_menu.h): the menu model and its wiring to PsxMenuHost.
// Every value shown comes from the host and every change goes back through
// it, so the runtime's policies (live apply, restart bits, pause refusal in
// netplay, tray, exits) are the same ones any other provider gets.
#if defined(__has_include)
#if __has_include("psx_menu_host.h")
#define RUI_PSX_HAS_MENU_HOST 1
#endif
#endif

#if defined(RUI_PSX_HAS_MENU_HOST)
#include "psx_menu_host.h"
#include "ac_menu_options.hpp"
#include "internal_resolution.h"
#include <array>
#include "ac_vs.hpp"
#include "sio.h"
#include "recomp_launcher.h"
#include "recomp_ui_psx_menu.h"
#include "psx_menu_provider_internal.h"
#include "common/recomp_runtime_ui_internal.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace rui_psx {
namespace {

const PsxMenuHost *g_host = nullptr;
RecompRuntimeUi *g_ui = nullptr;
PsxHostVideoSettings g_video{};    // the menu's working copy, from video_get
unsigned g_restart = 0;            // restart-only edits made while open
constexpr unsigned kSessionRestart = 1u << 16;  // a session row saved for the restart
bool g_restart_armed = false;      // Restart game: the first press asks again
bool g_paused = false;
int g_disc = 1;
int g_state_slot = 1;
char g_status[160];
char g_subtitle[96];

// The game's look comes from the runtime's look rows (psxrecomp's bundled
// mods and [video] settings) when it has them; FMV filtering stays on the
// Mods page.
const char* const kRenderers[] = {"Software", "OpenGL", "Vulkan"};
const int kRendererValues[] = {0, 1, 2};
const char* const kVsync[] = {"Off", "On", "Adaptive", "VRR"};
const int kVsyncValues[] = {0, 1, -1, 2};
int g_renderers = 2;
bool g_vsync_overridden = false;
enum { RENDERER, RENDER_THREAD, PRESENT_THREAD,
#ifdef PSX_HOST_VIDEO_HAS_VSYNC
       VSYNC,
#endif
       DISC, INSERT };
RecompRuntimeUiItem g_extra[] = {
    {"graphics.renderer", "Graphics", "Renderer", "Applies with a restart when the menu closes.",
     RECOMP_RUNTIME_UI_CHOICE, 0, 1, 1, kRenderers, 2, kRendererValues},
    {"graphics.render_thread", "Graphics", "Render thread",
     "Use a second CPU thread for OpenGL; restarts when this menu closes.",
     RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
    {"graphics.present_thread", "Graphics", "Present thread",
     "Present OpenGL frames on another thread. Requires Render thread; restarts when this menu closes.",
     RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
#ifdef PSX_HOST_VIDEO_HAS_VSYNC
    {"graphics.vsync", "Display", "VSync", "Driver synchronization and variable-refresh presentation.",
     RECOMP_RUNTIME_UI_CHOICE, 0, 2, 1, kVsync, 3, kVsyncValues},
#endif
    {"media.disc", "Disc", "Selected disc", "Choose a disc, then Insert disc and resume.",
     RECOMP_RUNTIME_UI_INT, 1, 1, 1, nullptr, 0, nullptr},
    {"media.insert", "Disc", "Insert disc and resume", "Change the disc while the game keeps running.",
     RECOMP_RUNTIME_UI_ACTION, 0, 0, 0, nullptr, 0, nullptr},
};

// Session rows: only when the runtime offers them (PsxMenuHost session_*).
const char *const kPortChoices[] = {"Port 1", "Port 2"};
// Keep the setting values unchanged. The renderer scales the 240-line
// reference picture, independently of the window and the output aspect.
const char *const kIresChoices[] = {
    "Native (240p)", "2x (480p)", "3x (720p)", "4x (960p)",
    "5x (1200p)", "6x (1440p)", "7x (1680p)", "8x (1920p)",
    "9x (2160p)", "10x (2400p)", "11x (2640p)", "12x (2880p)"
};
static_assert(sizeof kIresChoices / sizeof *kIresChoices == PSX_IR_RENDER_LIMIT);

// The menu owns one choice list for its lifetime. Recompute each label
// when the session aspect changes, including changes made while paused.
struct OutputChoices {
    static constexpr int count = 8;
    char text[count][24]{};
    const char *labels[count]{};
    int aspect = -1, live_width = 0, live_height = 0;
    // A dragged window can fall between presets. Use its nearest step for
    // navigation, keeping the actual dimensions visible on the current row.
    int update(int next, int width = 0, int height = 0) {
        const int step = width > 0 && height > 0 ? std::clamp((width + 160) / 320, 1, count) : 0;
        if (aspect == next && live_width == width && live_height == height) return step;
        aspect = next;
        live_width = width;
        live_height = height;
        for (int i = 0; i < count; ++i) {
            const int w = 320 * (i + 1);
            const int h = aspect == 0 ? w * 3 / 4 : aspect == 2 ? w * 9 / 21 : w * 9 / 16;
            std::snprintf(text[i], sizeof text[i], "%d x %d",
                          i + 1 == step ? width : w, i + 1 == step ? height : h);
            labels[i] = text[i];
        }
        return step;
    }
} g_output;
const char *const kAaChoices[] = {"Off", "FXAA", "FXAA (high quality)"};
const char *const kSmoothChoices[] = {"Game default", "Smooth", "Sharp"};
const char *const kTextureChoices[] = {"Game default", "Nearest", "Bilinear", "xBR"};
const char *const kDitherChoices[] = {"Off (true colour)", "Console", "Fine"};
enum { REINSERT, CONTROLLER_PORT, LOOK_FIRST };
const char *const kCameraChoices[] = {"100% (Original)", "125%", "150%", "175%", "200%"};
const RecompRuntimeUiItem g_session_rows[] = {
    {"media.reinsert", "Disc", "Reinsert current disc", "Open and close the lid with the same disc.",
     RECOMP_RUNTIME_UI_ACTION, 0, 0, 0, nullptr, 0, nullptr},
    {"input.controller_port", "Input", "Controller 1 port",
     "Move controller 1 to console port 2 or back, as if the plug were moved. Some games ask for it.",
     RECOMP_RUNTIME_UI_CHOICE, 0, 1, 1, kPortChoices, 2, nullptr},
    // Look rows: only when the runtime has them (PSX_MENU_HOST_HAS_LOOK_ROWS).
    {"system.restart_game", "System", "Restart game",
     "Reset the console: the game starts again from its boot screen. Unsaved progress is lost.",
     RECOMP_RUNTIME_UI_ACTION, 0, 0, 0, nullptr, 0, nullptr},
    {"graphics.internal_resolution", "Graphics", "Internal resolution",
     "Choose 1x to 12x. High scales use more memory and can slow gameplay. Restart after changing Vulkan or Software resolution.",
     RECOMP_RUNTIME_UI_CHOICE, 0, PSX_IR_RENDER_LIMIT - 1, 1, kIresChoices, PSX_IR_RENDER_LIMIT, nullptr},
    {"graphics.pgxp", "Graphics", "PGXP precision",
     "Steadier 3D: polygons stop wobbling and textures stop warping. Applies with a quick restart.",
     RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
    {"graphics.antialiasing", "Graphics", "Antialiasing",
     "Smooth jagged edges of the finished picture.",
     RECOMP_RUNTIME_UI_CHOICE, 0, 2, 1, kAaChoices, 3, nullptr},
    {"graphics.crt_filter", "Display", "CRT filter",
     "A period TV look (colour and scanlines). Applies with a quick restart.",
     RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
    {"display.camera_distance", "Display", "Camera distance",
     "Experimental chase camera. Takes effect on resume for this session.",
     RECOMP_RUNTIME_UI_CHOICE, 0, 4, 1, kCameraChoices, 5, nullptr},
    {"display.scanlines", "Display", "Scanlines",
     "Dark gaps between display lines, like a CRT. Uses the CRT filter.",
     RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
    {"display.smoothing", "Display", "Smoothing",
     "How the picture is scaled to the window: Smooth blends pixels, Sharp keeps hard edges.",
     RECOMP_RUNTIME_UI_CHOICE, 0, 2, 1, kSmoothChoices, 3, nullptr},
    {"display.texture_filtering", "Graphics", "Texture filtering",
     "Nearest is the console's look; Bilinear softens; xBR rounds pixel-art edges.",
     RECOMP_RUNTIME_UI_CHOICE, 0, 3, 1, kTextureChoices, 4, nullptr},
    {"display.dithering", "Graphics", "Dithering",
     "The console's dither pattern. Off shows true colour; Fine dithers at the internal resolution.",
     RECOMP_RUNTIME_UI_CHOICE, 0, 2, 1, kDitherChoices, 3, nullptr},
    {"graphics.skip_fmv", "Movies", "Skip FMVs",
     "Automatically fast-forward full-motion videos while preserving the game's normal teardown.",
     RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
    {"input.dual_analog", "Input", "Dual analog",
     "Map the left stick to shoulder movement and the right stick to aiming/turning buttons for digital-pad games.",
     RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
    {"input.dual_analog_duplicate_face", "Input", "Duplicate face buttons",
     "Also map L1/R1/L2/R2 to Triangle/Cross/Circle/Square while Dual analog is enabled.",
     RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
    {"input.hard_lock", "Cheats", "Target Assist",
     "Press R3 or middle mouse to lock or release. Independent of Enable cheats. Pauses achievements for this session.",
     RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
    {"audio.fast_forward", "Playback", "Audio during fast-forward",
     "Keep simulating and discard audio. Turn off to skip SPU work while accelerating.",
     RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
};
// The runtime owns availability. Omit inactive backends, unsupported disc
// features and soundtrack controls when no music player was started.
const char *const kMovieFilters[] = {"Nearest", "Bilinear", "Sharp", "Bicubic"};
const char *const kDepths[] = {"50", "100", "150", "200"};
const char *const kIntervals[] = {"1", "4", "8", "12", "15"};
const char *const kAspectRatios[] = {"4:3", "16:9", "21:9"};
const char *const kFloors[] = {"240p", "480p", "720p", "960p", "1200p", "1440p", "1680p", "1920p",
                               "Native", "1080p", "4K", "5K", "8K", "Match display"};
struct LiveRow { int id; RecompRuntimeUiItem item; };
constexpr LiveRow liveRow(int id, const char *key, const char *section, const char *label,
                          const char *help, int step = 1) {
    const auto choices = id == AcMenu::MovieFilter ? kMovieFilters :
                         id == AcMenu::Aspect ? kAspectRatios :
                         id == AcMenu::Floor ? kFloors :
                         id == AcMenu::Depth ? kDepths :
                         id == AcMenu::Interval ? kIntervals : nullptr;
    return {id, {key, section, label, help,
        choices ? RECOMP_RUNTIME_UI_CHOICE :
        AcMenu::maximum(id) == 1 ? RECOMP_RUNTIME_UI_BOOL : RECOMP_RUNTIME_UI_INT,
        AcMenu::minimum(id), AcMenu::maximum(id), step,
        choices, choices ? unsigned(AcMenu::maximum(id) + 1) : 0u, nullptr}};
}
const LiveRow kLiveRows[] = {
    liveRow(AcMenu::Deadzone, "input.deadzone", "Input", "Stick deadzone (%)",
            "Ignore small stick movements for player one. Raise this if your controller drifts."),
    liveRow(AcMenu::Proportional, "input.proportional", "Input", "Proportional sticks",
            "Enable Dual analog first. Stick travel adjusts walking, turning and vertical aim."),
    liveRow(AcMenu::MouseAimSensitivity, "input.mouse_aim_sensitivity", "Input", "Mouse aim sensitivity (%)",
            "Adjust mouse turn speed in combat. Enable Mouse aiming in the launcher. Proportional sticks give variable speed.", 5),
    liveRow(AcMenu::LowLatency, "input.low_latency", "Input", "Low latency input",
            "Sample controller input later in the frame."),
    liveRow(AcMenu::Speed, "system.ff_speed", "Playback", "Fast-forward speed (×)",
            "Target speed while fast-forwarding. Actual speed depends on the scene and hardware."),
    liveRow(AcMenu::Toggle, "input.ff_toggle", "Playback", "Toggle fast-forward",
            "Press once to start and again to stop. Off requires holding the button."),
    liveRow(AcMenu::Mipmap, "graphics.mipmap", "Graphics", "Mipmap emulation",
            "Reduce shimmering on distant textures in OpenGL and Vulkan."),
    liveRow(AcMenu::Anisotropy, "graphics.aniso", "Graphics", "Anisotropic filtering (×)",
            "Use mipmaps for original textures. HD packs use the GPU limit. 1 disables filtering."),
    liveRow(AcMenu::MovieFilter, "graphics.movie_filter", "Movies", "FMV filtering",
            "Choose how OpenGL scales original movies."),
    liveRow(AcMenu::Movies, "graphics.movies", "Movies", "Custom movies",
            "Use replacement videos from the next movie. Turn off Skip FMVs to watch them."),
    liveRow(AcMenu::Soundtrack, "music.enabled", "Music", "Custom soundtrack",
            "Use the selected game’s replacement music. Off returns to disc audio."),
    liveRow(AcMenu::MusicVolume, "music.volume", "Music", "Music volume (%)",
            "Change the soundtrack level without changing sound effects.", 5),
    liveRow(AcMenu::Loop, "music.loop", "Music", "Loop replacements", "Repeat shorter replacements."),
    liveRow(AcMenu::Seamless, "music.seamless", "Music", "Seamless loops", "Blend loop boundaries."),
    liveRow(AcMenu::Normalize, "music.normalize", "Music", "Normalize volume",
            "Match replacement levels when opening the next song."),
    liveRow(AcMenu::Finish, "music.finish", "Music", "Finish song before switching",
            "Let a replacement finish before moving to the next song."),
    liveRow(AcMenu::Fade, "music.fade", "Music", "Crossfade (ms)", "Blend track changes. Zero disables crossfade.", 100),
    liveRow(AcMenu::Live, "music.live", "Music", "Live reload", "Watch for changed settings and replacement files."),
    liveRow(AcMenu::Shuffle, "music.shuffle", "Music", "Shuffle automatic slots", "Shuffle unassigned files for upcoming tracks."),
    liveRow(AcMenu::Originals, "music.originals", "Music", "Include original tracks", "Include disc music in automatic rotations."),
    liveRow(AcMenu::Lock30, "display.lock_30fps", "Display", "Lock to 30 FPS",
            "Limit the picture to 30 FPS at normal game speed. Custom movies keep their original duration."),
    liveRow(AcMenu::DynamicFrameSkip, "display.dynamic_frame_skip", "Display", "Dynamic frame skipping",
            "Experimental for this session. Reuse unchanged Vulkan frames or skip late threaded OpenGL frames in offline combat. Turn off the 30 FPS cap first."),
    liveRow(AcMenu::Aspect, "display.aspect", "Display", "Aspect ratio", "Change the game view for this session. Movies can keep their original shape."),
    liveRow(AcMenu::Dynamic, "graphics.dynamic", "Graphics", "Dynamic resolution", "Reduce resolution when the GPU is busy, up to the allocated scale."),
    liveRow(AcMenu::Floor, "graphics.floor", "Graphics", "Minimum resolution", "Lowest target when dynamic resolution is active."),
    liveRow(AcMenu::SpuHQ, "audio.spuhq", "Audio", "High-quality SPU", "Use higher-quality interpolation for console sounds."),
    liveRow(AcMenu::Rewind, "system.rewind", "Playback", "Rewind", "Keep recent snapshots for F8. Turning off clears history."),
    liveRow(AcMenu::Depth, "system.depth", "Playback", "Rewind snapshots", "Changing the number of snapshots clears rewind history."),
    liveRow(AcMenu::Interval, "system.interval", "Playback", "Frames between snapshots", "Smaller intervals capture more frequently."),
    liveRow(AcMenu::EnableCheats, "cheats.enabled", "Cheats", "Enable cheats", "Using a cheat stops achievements for this session. Saved changes can persist."),
    liveRow(AcMenu::Credits, "cheats.credits", "Cheats", "Max credits", "Pauses achievements for this session. Saved credits persist."),
    liveRow(AcMenu::Armor, "cheats.armor", "Cheats", "Infinite AP", "Pauses achievements for this session. Keeps AP full."),
    liveRow(AcMenu::Energy, "cheats.energy", "Cheats", "Infinite energy", "Pauses achievements for this session. Refills energy."),
    liveRow(AcMenu::Ammo, "cheats.ammo", "Cheats", "Infinite ammo", "Pauses achievements for this session. Refills ammo."),
    liveRow(AcMenu::Parts, "cheats.parts", "Cheats", "Unlock parts", "Pauses achievements for this session. Saved unlocks persist."),
    liveRow(AcMenu::Plus, "cheats.plus", "Cheats", "Human Plus", "Pauses achievements for this session. Saved upgrades persist."),
    liveRow(AcMenu::TimeLimit, "cheats.time", "Cheats", "Unlimited mission time", "Pauses achievements for this session. Keeps the mission timer full."),
    liveRow(AcMenu::Weak, "cheats.weak", "Cheats", "Weak opponents", "Pauses achievements for this session. Weakens supported opponents."),
};

// Section names and row order are presentation only. The host and saved
// preferences still use their original keys. Standard rows (including save
// slots and confirmed exits) stay paired with the framework's prompts.
template<size_t N>
size_t menuRank(const char *name, const char *const (&order)[N]) {
    for (size_t i = 0; i < N; ++i)
        if (std::strcmp(name, order[i]) == 0) return i;
    return N;
}

constexpr const char *kSectionOrder[] = {
    "System", "Link VS", "Display", "Graphics", "Input", "Playback",
    "Audio", "Music", "Movies", "Cheats", "Disc"
};

// Session and live controls are registered separately. Bring related rows
// together after the host has filtered out unavailable features.
constexpr const char *kRowOrder[] = {
    "display.aspect", "display.camera_distance", "display.lock_30fps", "display.dynamic_frame_skip",
    "graphics.vsync", "display.smoothing", "graphics.crt_filter",
    "display.scanlines",
    "graphics.renderer", "graphics.internal_resolution", "graphics.dynamic",
    "graphics.floor", "graphics.pgxp", "graphics.antialiasing",
    "display.texture_filtering", "graphics.mipmap", "graphics.aniso",
    "display.dithering", "graphics.render_thread", "graphics.present_thread",
    "input.controller_port", "input.dual_analog", "input.proportional",
    "input.mouse_aim_sensitivity", "input.deadzone", "input.dual_analog_duplicate_face", "input.low_latency",
    "system.ff_speed", "input.ff_toggle", "audio.fast_forward",
    "system.rewind", "system.depth", "system.interval",
    "music.enabled", "music.volume", "music.normalize",
    "music.shuffle", "music.originals", "music.loop",
    "music.seamless", "music.finish", "music.fade",
    "music.live",
    "graphics.skip_fmv", "graphics.movies", "graphics.movie_filter",
};

constexpr size_t kSessionRowCount = sizeof g_session_rows / sizeof g_session_rows[0];
RecompRuntimeUiItem g_items[1 + sizeof g_extra / sizeof g_extra[0] + kSessionRowCount + sizeof kLiveRows / sizeof kLiveRows[0]];

#if defined(PSX_MENU_HOST_HAS_SESSION)
bool has_session() { return g_host && g_host->session_get && g_host->session_set && g_host->session_enabled; }
int session_of(const RecompRuntimeUiItem *item) {
    if (!item || !item->key) return 0;
    for (const auto& row : kLiveRows)
        if (!std::strcmp(item->key, row.item.key)) return row.id;
    if (!std::strcmp(item->key, RECOMP_RUNTIME_UI_KEY_WINDOW_SCALE)) return PSX_MENU_SESSION_WINDOW_SCALE;
    if (!std::strcmp(item->key, RECOMP_RUNTIME_UI_KEY_VOLUME)) return PSX_MENU_SESSION_VOLUME;
    if (!std::strcmp(item->key, "input.controller_port")) return PSX_MENU_SESSION_CONTROLLER_PORT;
    if (!std::strcmp(item->key, "media.reinsert")) return PSX_MENU_SESSION_REINSERT_DISC;
#if defined(PSX_MENU_HOST_HAS_LOOK_ROWS)
    static const struct { const char *key; int setting; } kLook[] = {
        {"system.restart_game", PSX_MENU_SESSION_RESTART_GAME},
        {"graphics.internal_resolution", PSX_MENU_SESSION_INTERNAL_RESOLUTION},
        {"graphics.pgxp", PSX_MENU_SESSION_PGXP},
        {"graphics.antialiasing", PSX_MENU_SESSION_ANTIALIASING},
        {"graphics.crt_filter", PSX_MENU_SESSION_CRT_FILTER},
        {"display.camera_distance", PSX_MENU_SESSION_CAMERA_DISTANCE},
        {"display.scanlines", PSX_MENU_SESSION_SCANLINES},
        {"display.smoothing", PSX_MENU_SESSION_SMOOTHING},
        {"display.texture_filtering", PSX_MENU_SESSION_TEXTURE_FILTERING},
        {"display.dithering", PSX_MENU_SESSION_DITHERING},
        {"graphics.skip_fmv", PSX_MENU_SESSION_SKIP_FMV},
        {"input.dual_analog", PSX_MENU_SESSION_DUAL_ANALOG},
        {"input.dual_analog_duplicate_face", PSX_MENU_SESSION_DUAL_ANALOG_FACE},
        {"input.hard_lock", PSX_MENU_SESSION_HARD_LOCK},
        {"audio.fast_forward", PSX_MENU_SESSION_FAST_FORWARD_AUDIO},
    };
    for (const auto &l : kLook)
        if (!std::strcmp(item->key, l.key)) return l.setting;
#endif
    return 0;
}
#else
bool has_session() { return false; }
#endif

bool is(const RecompRuntimeUiItem *item, const char *key) { return item && item->key && !std::strcmp(item->key, key); }
int disc_count() { return g_host && g_host->disc_count ? g_host->disc_count() : 0; }
bool netplay() { return g_host && g_host->netplay_active && g_host->netplay_active(); }

void status(const char *text) {
    std::snprintf(g_status, sizeof g_status, "%s", text);
    recomp_runtime_ui_set_status(g_ui, g_status);
}

void apply_video() {
    if (!g_host || !g_host->video_apply) return;
    const unsigned bits = g_host->video_apply(&g_video);
    if (bits & PSX_MENU_RESTART_AFTER_MATCH) {
        status("Applies after the match");
        return;  // never relaunch during netplay
    }
    g_restart = (g_restart & kSessionRestart) |
                (bits & (PSX_VIDEO_RESTART_RENDERER | PSX_VIDEO_RESTART_RESOLUTION | PSX_VIDEO_RESTART_THREADS));
    if (g_restart) status("Applies with a quick restart when you close the menu");
}

int cb_get(void *, const RecompRuntimeUiItem *item, int *out) {
#if defined(PSX_MENU_HOST_HAS_SESSION)
    if (const int s = session_of(item)) {
        if (!has_session()) return 0;
        if (s == PSX_MENU_SESSION_WINDOW_SCALE) {
            int aspect = 1;
            if (!g_host->session_get(AcMenu::Aspect, &aspect)) aspect = 1;
            g_output.update(aspect);
        }
        return g_host->session_get(s, out);
    }
#endif
    if (is(item, RECOMP_RUNTIME_UI_KEY_FULLSCREEN)) *out = g_video.fullscreen;
    else if (is(item, RECOMP_RUNTIME_UI_KEY_STATE_SLOT)) *out = g_state_slot;
    else if (is(item, "graphics.renderer")) *out = g_video.renderer;
    else if (is(item, "graphics.render_thread")) *out = g_video.render_thread;
    else if (is(item, "graphics.present_thread")) *out = g_video.present_thread;
#ifdef PSX_HOST_VIDEO_HAS_VSYNC
    else if (is(item, "graphics.vsync")) *out = g_video.vsync;
#endif
    else if (is(item, "media.disc")) *out = g_disc;
    else return 0;
    return 1;
}

int cb_set(void *, const RecompRuntimeUiItem *item, int v) {
#if defined(PSX_MENU_HOST_HAS_SESSION)
    if (const int s = session_of(item)) {
        const int rc = has_session() ? g_host->session_set(s, v) : 0;
#if defined(PSX_MENU_HOST_HAS_LOOK_ROWS)
        if (rc == PSX_MENU_SESSION_AT_RESTART) {
            g_restart |= kSessionRestart;
            status("Applies with a quick restart when you close the menu");
        }
#endif
        if (!rc && netplay()) status("Unavailable online");
        return rc != 0;
    }
#endif
    if (is(item, RECOMP_RUNTIME_UI_KEY_FULLSCREEN)) g_video.fullscreen = v;
    else if (is(item, RECOMP_RUNTIME_UI_KEY_STATE_SLOT)) {
        const int count = g_host->state_slot_count ? g_host->state_slot_count() : 1;
        if (v < 1 || v > count) return 0;
        g_state_slot = v;
        return 1;
    }
    else if (is(item, "graphics.renderer")) {
        if (v < 0 || v >= g_renderers) return 0;
        g_video.renderer = v;
    }
    else if (is(item, "graphics.render_thread")) g_video.render_thread = v ? 1 : 0;
    else if (is(item, "graphics.present_thread")) g_video.present_thread = v ? 1 : 0;
#ifdef PSX_HOST_VIDEO_HAS_VSYNC
    else if (is(item, "graphics.vsync")) g_video.vsync = v;
#endif
    else if (is(item, "media.disc")) {
        if (v < 1 || v > disc_count()) return 0;
        g_disc = v;
        return 1;
    } else {
        return 0;
    }
    apply_video();
    return 1;
}

void close_menu() { recomp_runtime_ui_close(g_ui); }

int cb_action(void *, const RecompRuntimeUiItem *item) {
    if (is(item, "ac.link")) { AcVs::show(); return 0; }
    if (!g_host) return 0;
#if defined(PSX_MENU_HOST_HAS_LOOK_ROWS)
    if (is(item, "system.restart_game")) {
        if (!has_session() || !g_host->session_enabled(PSX_MENU_SESSION_RESTART_GAME)) {
            status("Restart is unavailable online.");
            return 0;
        }
        if (!g_restart_armed) {
            g_restart_armed = true;
            status("Press again to restart the game. Unsaved progress is lost.");
            return 0;
        }
        g_restart_armed = false;
        // Refusal must keep this session and its menu: otherwise a relaunch
        // could reload the original state/replay instead of performing a reset.
        if (!g_host->session_set(PSX_MENU_SESSION_RESTART_GAME, 1)) {
            status("Restart is unavailable in this game mode.");
            return 0;
        }
        g_restart = 0;
        close_menu();
        g_host->request_exit(PSX_MENU_EXIT_RELAUNCH);
        return 0;
    }
#endif
    g_restart_armed = false;
    if (is(item, RECOMP_RUNTIME_UI_KEY_SAVE_STATE)) {
        if (!g_host->state_save || !g_host->state_available || !g_host->state_available()) {
            status("Save states are unavailable in this mode");
            return 0;
        }
        if (!g_host->state_save(g_state_slot - 1)) {
            status("Save state failed");
            return 0;
        }
        close_menu();
    } else if (is(item, RECOMP_RUNTIME_UI_KEY_LOAD_STATE)) {
        if (!g_host->state_load || !g_host->state_available || !g_host->state_available()) {
            status("Save states are unavailable in this mode");
            return 0;
        }
        if (!g_host->state_load(g_state_slot - 1)) {
            status("That state slot is empty");
            return 0;
        }
        close_menu();
    } else if (is(item, RECOMP_RUNTIME_UI_KEY_RESUME)) {
        close_menu();
    } else if (is(item, RECOMP_RUNTIME_UI_KEY_RETURN_TO_LAUNCHER)) {
        close_menu();
        g_host->request_exit(PSX_MENU_EXIT_TO_FRONTEND);
    } else if (is(item, RECOMP_RUNTIME_UI_KEY_QUIT)) {
        close_menu();
        g_host->request_exit(PSX_MENU_EXIT_QUIT);
#if defined(PSX_MENU_HOST_HAS_SESSION)
    } else if (is(item, "media.reinsert")) {
        if (!has_session() || !g_host->session_set(PSX_MENU_SESSION_REINSERT_DISC, 1)) {
            status("Disc changes are unavailable in this game mode.");
            return 0;
        }
        close_menu();  // the lid cycle runs in the game
#endif
    } else if (is(item, "media.insert")) {
        const int rc = g_host->disc_insert ? g_host->disc_insert(g_disc) : -1;
        if (rc != 0) {
            status(rc == 3 ? "Disc changes are unavailable in this game mode." : "That disc could not be inserted.");
            return 0;
        }
        close_menu();  // the lid cycle runs in the game
    }
    return 0;  // keep our own status instead of the generic "Done"
}

int cb_enabled(void *, const RecompRuntimeUiItem *item) {
    if (is(item, "ac.link")) return AcVs::linked || AcVs::selected;
#if defined(PSX_MENU_HOST_HAS_SESSION)
    if (const int s = session_of(item)) return has_session() && g_host->session_enabled(s);
#endif
    if (is(item, "graphics.render_thread")) return g_video.renderer == 1;
    if (is(item, "graphics.present_thread")) return g_video.renderer == 1 && g_video.render_thread;
    if (is(item, "graphics.vsync")) return !g_vsync_overridden;
    if (item && item->key && !std::strncmp(item->key, "media.", 6)) return disc_count() > 1 && !netplay();
    return 1;
}

void cb_visibility(void *, int open) {
    if (!g_host) return;
    if (open) {
        // Every opening starts at the first section, so the menu reads the
        // same way each time (and key-driven checks are deterministic).
        recomp_runtime_ui_enter_section(g_ui, 0);
        recomp_runtime_ui_leave_section(g_ui);
        if (g_host->video_get) g_host->video_get(&g_video);
        g_restart = 0;
        g_restart_armed = false;
        const int mounted = g_host->disc_mounted ? g_host->disc_mounted() : 0;
        g_disc = mounted > 0 ? mounted : 1;
        if (disc_count() > 1) std::snprintf(g_subtitle, sizeof g_subtitle, "Mounted: Disc %d", mounted);
        else g_subtitle[0] = 0;
        g_paused = false;
        if (g_host->set_paused) {
            g_paused = g_host->set_paused(1) != 0;
            if (!g_paused) status("Online: the game keeps running");
        }
    } else {
        if (g_paused && g_host->set_paused) g_host->set_paused(0);
        g_paused = false;
        if (g_restart) {
            g_restart = 0;
            g_host->request_exit(PSX_MENU_EXIT_RELAUNCH);
        }
    }
}

int p_attach(void *, void *, void *, const PsxMenuHost *host) {
    std::lock_guard<std::mutex> lk(lock());
    if (!host || host->abi_version != PSX_MENU_ABI_VERSION) return 0;
    // Chosen by default (the title chose no provider): keep the title's
    // presentation -- recomp-ui's game menu is for multi-disc titles.
#if defined(PSX_MENU_HOST_HAS_DEFAULT_SELECTION)
    /* AC Recomp historically uses this settings menu for every title, including
     * single-disc games. Do not let the provider's multi-disc default policy
     * remove the title's in-game settings surface. */
    (void)host->default_selection;
#endif
    g_host = host;
    if (g_ui) recomp_runtime_ui_destroy(g_ui);
    const int discs = disc_count();
    g_extra[DISC].maximum = discs > 1 ? discs : 1;
    RecompLauncherCGameInfo gi{};
    if (host->launcher_game_info) host->launcher_game_info(&gi);
    g_renderers = gi.num_renderers > 0 && gi.num_renderers <= 3 ? gi.num_renderers : 2;
    g_extra[RENDERER].choice_count = g_renderers;
    g_extra[RENDERER].maximum = g_renderers - 1;
    g_extra[RENDERER].choices = gi.renderer_labels ? gi.renderer_labels : kRenderers;
#ifdef PSX_HOST_VIDEO_HAS_VSYNC
    g_extra[VSYNC].choice_count = gi.has_vsync_vrr ? 4 : 3;
    g_extra[VSYNC].maximum = gi.has_vsync_vrr ? 3 : 2;
#endif
    g_vsync_overridden = false;
    if (gi.mods && gi.mods->feature_count && gi.mods->feature_get) {
        const int count = gi.mods->feature_count(gi.mods->ctx);
        for (int i = 0; i < count; ++i) {
            RecompLauncherCModFeature feature{};
            if (gi.mods->feature_get(gi.mods->ctx, i, &feature) &&
                feature.enabled && feature.forces_vsync_off) g_vsync_overridden = true;
        }
    }
    RecompRuntimeUiStandardConfig cfg{};
    cfg.menu.title = "SYSTEM SETUP";
    cfg.menu.subtitle = "ARMORED CORE // NEST";
    cfg.menu.theme = "ac";
    cfg.menu.accept_label = "Enter / Cross";
    cfg.menu.back_label = "Esc / Circle";
    cfg.menu.callbacks.get_value = cb_get;
    cfg.menu.callbacks.set_value = cb_set;
    cfg.menu.callbacks.run_action = cb_action;
    cfg.menu.callbacks.is_enabled = cb_enabled;
    cfg.menu.callbacks.visibility_changed = cb_visibility;
    cfg.features = RECOMP_RUNTIME_UI_STANDARD_FULLSCREEN |
                   RECOMP_RUNTIME_UI_STANDARD_WINDOW_SCALE |
                   RECOMP_RUNTIME_UI_STANDARD_RESUME |
                   RECOMP_RUNTIME_UI_STANDARD_RETURN_TO_LAUNCHER |
                   RECOMP_RUNTIME_UI_STANDARD_RESTART |
                   RECOMP_RUNTIME_UI_STANDARD_QUIT;
    if (g_host->state_slot_count && g_host->state_slot_count() > 0) {
        cfg.features |= RECOMP_RUNTIME_UI_STANDARD_STATE_SLOT |
                        RECOMP_RUNTIME_UI_STANDARD_SAVE_STATE |
                        RECOMP_RUNTIME_UI_STANDARD_LOAD_STATE;
    }
    // Window size, volume, the controller 1 port, a same-disc reinsert and
    // the look rows come from the runtime's session rows when it has them.
    const bool session = has_session();
    if (session)
        cfg.features |= RECOMP_RUNTIME_UI_STANDARD_WINDOW_SCALE | RECOMP_RUNTIME_UI_STANDARD_VOLUME;
    cfg.window_scale_max = OutputChoices::count;
    cfg.state_slot_count = g_host->state_slot_count ? g_host->state_slot_count() : 0;
    size_t n = 0;
    const size_t base = discs > 1 ? INSERT + 1 : DISC;
    for (size_t i = 0; i < base; ++i) g_items[n++] = g_extra[i];
    if (session) {
        if (discs > 0) g_items[n++] = g_session_rows[REINSERT];
        g_items[n++] = g_session_rows[CONTROLLER_PORT];
#if defined(PSX_MENU_HOST_HAS_LOOK_ROWS)
        /* Restart is provided by the standard System action, preserving the
         * original AC menu's single confirmation-styled row. */
        for (size_t i = LOOK_FIRST + 1; i < kSessionRowCount; ++i) {
            if (is(&g_session_rows[i], "display.camera_distance") &&
                !g_host->session_enabled(PSX_MENU_SESSION_CAMERA_DISTANCE)) continue;
            if (is(&g_session_rows[i], "input.hard_lock") &&
                !g_host->session_enabled(PSX_MENU_SESSION_HARD_LOCK)) continue;
            g_items[n++] = g_session_rows[i];
        }
        for (const auto& row : kLiveRows) {
            int value;
            if (g_host->session_get(row.id, &value)) g_items[n++] = row.item;
        }
#endif
    }
    std::stable_sort(g_items, g_items + n, [](const auto& a, const auto& b) {
        return menuRank(a.key, kRowOrder) < menuRank(b.key, kRowOrder);
    });
    if (AcVs::offered)
        g_items[n++] = {"ac.link", "Link VS", "Connection",
            "Highlight VS Start to connect. Return here to disconnect.",
            RECOMP_RUNTIME_UI_ACTION, 0, 0, 0, nullptr, 0, nullptr};
    cfg.extra_items = g_items;
    cfg.extra_item_count = n;
    g_ui = recomp_runtime_ui_create_standard(&cfg);
    if (!g_ui) { g_host = nullptr; return 0; }
    g_output.update(1);
    for (size_t i = 0; i < g_ui->config.item_count; ++i) {
        auto& row = g_ui->owned_items[i];
        if (is(&row, RECOMP_RUNTIME_UI_KEY_WINDOW_SCALE) && row.choice_count <= OutputChoices::count)
            row.choices = g_output.labels;
    }
    std::stable_sort(g_ui->sections, g_ui->sections + g_ui->section_count,
                     [](const char *a, const char *b) {
        return menuRank(a, kSectionOrder) < menuRank(b, kSectionOrder);
    });
    return 1;
}

int p_event(void *, const void *ev) { return sdl_event(ev); }
int p_is_open(void *) {
    std::lock_guard<std::mutex> lk(lock());
    return g_ui && recomp_runtime_ui_is_open(g_ui);
}
void p_set_open(void *, int open) {
    std::lock_guard<std::mutex> lk(lock());
    if (!g_ui) return;
    if (open) recomp_runtime_ui_open(g_ui);
    else recomp_runtime_ui_close(g_ui);
}
void p_draw(void *, int w, int h) { draw(w, h); }
void p_detach(void *) {
    release_gl();
    std::lock_guard<std::mutex> lk(lock());
    if (AcVs::page != AcVs::Closed) {
        if (AcVs::page == AcVs::Waiting) sio1_net_cancel();
        AcVs::request = AcVs::None;
        AcVs::page = AcVs::Closed;
    }
    if (g_ui) {
        recomp_runtime_ui_close(g_ui);   // drops a held pause
        recomp_runtime_ui_destroy(g_ui);
    }
    g_ui = nullptr;
    g_host = nullptr;
}

const PsxMenuProvider g_provider = {
    PSX_MENU_ABI_VERSION, "recomp-ui", nullptr,
    p_attach, p_event, p_is_open, p_set_open, p_draw, p_detach,
};

}  // namespace

// Called on the host thread even when the overlay has paused gameplay.
extern "C" int ac_vs_tick(bool confirmed, bool at_start, uint64_t now) {
    using namespace AcVs;
    std::lock_guard<std::mutex> lk(lock());
    if (!g_ui || !offered) return 0;
    selected = at_start;
    if (linked && !sio1_link_active) {
        linked = false;
        if (page == Connected) {
            show();
            message = "Peer disconnected.";
        }
    }
    if (confirmed && at_start && !sio1_link_active && page == Closed) show();
    if (page == Closed) return 0;
    if (!recomp_runtime_ui_is_open(g_ui)) recomp_runtime_ui_open(g_ui);
    if (page == Form && !client && !lan[0]) sio1_local_address(lan, sizeof lan);
    const Action action = request;
    request = None;
    if (action == Stop || action == Disconnect) {
        sio1_net_cancel();
        linked = false;
    }
    if (action == Stop || action == Resume || action == Disconnect) {
        page = Closed;
        recomp_runtime_ui_close(g_ui);
        return 0;
    }
    if (action == Serve || action == Dial) {
        if (!at_start) {
            page = Closed;
            recomp_runtime_ui_close(g_ui);
            return 0;
        }
        message.clear();
        if (sio1_net_start_game(client ? ip.c_str() : nullptr, portValue(port), now, offered->wire_id))
            page = Waiting;
        else message = client ? "Connection failed. Check the address." : "Can't serve on that port. Try another.";
    }
    if (page == Waiting) {
        int state = sio1_net_step(now);
        if (state < 0) {
            page = Form;
            message = "Connection failed. Check the IP and port, then retry.";
        } else if (state > 0) {
            linked = true;
            page = Closed;
            recomp_runtime_ui_close(g_ui);
            return 2;
        }
    }
    return 1;
}

std::mutex &lock() {
    static std::mutex m;
    return m;
}
RecompRuntimeUi *model() { return g_ui; }
void input(int in) {
    if (!g_ui) return;
    if (in == RECOMP_RUNTIME_UI_INPUT_TOGGLE) {
        if (recomp_runtime_ui_is_open(g_ui)) recomp_runtime_ui_close(g_ui);
        else recomp_runtime_ui_open(g_ui);
        return;
    }
    recomp_runtime_ui_handle_input(g_ui, (RecompRuntimeUiInput)in, 1, 0);
}

}  // namespace rui_psx

extern "C" const PsxMenuProvider *recomp_ui_psx_menu_provider(void) { return &rui_psx::g_provider; }
extern "C" void recomp_ui_psx_menu_input(int in) {
    std::lock_guard<std::mutex> lk(rui_psx::lock());
    rui_psx::input(in);
}

#endif  // RUI_PSX_HAS_MENU_HOST
