// Armored Core Recomp hub launcher: picks a game, its discs, and settings/controls
// shared by every game, then starts that game's own executable.

#include <SDL3/SDL.h>
#include "../psxrecomp/runtime/include/ac_keyboard_defaults.h"
#include "../psxrecomp/runtime/include/fast_forward.h"
#if defined(__linux__) || defined(_WIN32)
#include "../psxrecomp/runtime/include/link_pad.hpp"
#endif

#include "imgui.h"
#include "imgui_internal.h"
#include "cheats.hpp"
#include "title_start.hpp"
#include "title_setup.h"
#ifdef AC1_TITLE_LAUNCHER
#include "../psxrecomp/recompiler/src/config_loader.h"
#endif
#include "../psxrecomp/runtime/include/ac_linux_toolchain.hpp"
#include "../psxrecomp/runtime/src/ac_pack_paths.hpp"
#include "../psxrecomp/runtime/src/undub.hpp"
#include "../psxrecomp/runtime/src/music.hpp"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_opengl3_loader.h"
#include "imgui_impl_sdl3.h"
#include "tinyfiledialogs.h"

#ifdef AC1_TITLE_LAUNCHER
#define STB_IMAGE_STATIC
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_PNG
#define STBI_ONLY_TGA
#include "stb_image.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <set>
#include <string>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

struct GameDef {
    const char* id;
    const char* title;
    const char* exe;
    const char* config_rel;  // folder (relative to the exe dir) holding the staged game.toml
    const char* overlay_id;  // game.id: owns only this title's compiled overlays
};

static const GameDef kGames[] = {
    {"armored-core", "Armored Core", "AC1", "games/armored-core", "SCUS-94182"},
    {"project-phantasma", "Project Phantasma", "ArmoredCoreProjectPhantasma", "games/project-phantasma", "SLUS-00670"},
    {"master-of-arena", "Master of Arena", "ArmoredCoreMasterOfArena", "games/master-of-arena", "SLUS-01030"},
};
static const int kGameCount = (int)(sizeof(kGames) / sizeof(kGames[0]));
static Music::Settings g_music[kGameCount];
static std::string music_prefix(int g) { return "music." + std::to_string(g) + "."; }
static bool g_undub[kGameCount]{};
static unsigned g_cheats[kGameCount]{};
static const int kPathCap = 1024;

// Settings shared by every game; written into each game's own settings.toml at launch.
// Everything is an int so one table can load and save it.
struct CommonSettings {
    int window = 1;  // index into kWindowW
    int renderer = 2;  // Prefer the discrete GPU on new installs. Keep stored selections.
    int res = 1;       // 0..7 = Nx scale, 8.. = kResPresets
    int dynres = 0;
    int dynres_min = 0;  // same index scale as res
    int fullscreen = 0;  // 0 off, 1 borderless, 2 exclusive
    int aspect = 1;      // 0 4:3, 1 16:9, 2 21:9
    int mipmap = 0, anisotropy = 1, native_analog = 0, hard_lock = 0, camera_step = 0;
    int texfilter = 1;   // 0 nearest, 1 bilinear, 2 xbr
    int aa = 0;
    int fmv = 0;  // 0 nearest, 1 bilinear, 2 sharp, 3 bicubic
    int geometry = 0;
    int persp = 0;
    int screen = 0;  // 0 raw, 1 crt, 2 composite, 3 trinitron
    int scanlines = 0;
    int scan_strength = 50;
    int vsync = 1;  // 0 immediate, 1 on, 2 adaptive
    int interp = 0, lock_30fps = 1, dynamic_frame_skip = 0;
    int fov = 100;  // percent
    int lowlat = 1;
    int render_thread = 1;  // OpenGL runs GPU commands on its own worker by default.
    int present_thread = 0;
    int frame_gen = 0;
    int rate = 2;  // index into kRates
    int audio = 1;
    int ff_audio = 1;
    int volume = 80;
    int spuhq = 0;
    int slot = 1;
    int fastboot = 0;
    int bioshle = 1;
    int skipfmv = 0;
    int mission_cache = 3; // Preserve the saved Quick (0), Full (1) and Build on load (2) values.
    int rewind = 0;
    int rewind_depth = 0;     // index into kRewindDepth
    int rewind_interval = 4;  // index into kRewindInterval
    int ff_speed = 4;
    int mouse_aim = 0, mouse_aim_sensitivity = 100;
    int mouse_left_action=7, mouse_right_action=5, mouse_middle_action=13;
    int dual = 0;
    int dual_dup = 0;
    int deadzone = 10;  // percent
    int card1 = 1;
    int card2 = 1;
    char bios[1024] = {0};
    char memcard_dir[1024] = {0};
};

struct GameState {
    std::vector<std::string> default_roster;       // from game.toml, absolute
    std::vector<std::array<char, kPathCap>> edit;  // chosen image per disc slot
    int boot = 1;                                  // 1-based disc inserted at start
    bool multi() const { return edit.size() > 1; }
};

#include "mod_settings.hpp"
static std::vector<ModFeature> g_mod_features;
static bool g_mod_preferences_migrated = false;
static bool g_boot_preferences_migrated = false;
static ModFeature* find_feature(const char* id);

struct KeyDef {
    const char* key;
    const char* label;
    SDL_Scancode legacy;
};

// Original launcher defaults are only used to recognize unmigrated profiles.
static const KeyDef kKeys[] = {
    {"up", "D-pad Up", SDL_SCANCODE_UP},
    {"down", "D-pad Down", SDL_SCANCODE_DOWN},
    {"left", "D-pad Left", SDL_SCANCODE_LEFT},
    {"right", "D-pad Right", SDL_SCANCODE_RIGHT},
    {"triangle", "Triangle", SDL_SCANCODE_A},
    {"circle", "Circle", SDL_SCANCODE_S},
    {"cross", "Cross", SDL_SCANCODE_X},
    {"square", "Square", SDL_SCANCODE_Z},
    {"l1", "L1", SDL_SCANCODE_Q},
    {"l2", "L2", SDL_SCANCODE_E},
    {"r1", "R1", SDL_SCANCODE_W},
    {"r2", "R2", SDL_SCANCODE_R},
    {"l3", "L3 (stick click)", SDL_SCANCODE_T},
    {"r3", "R3 (stick click)", SDL_SCANCODE_Y},
    {"start", "Start", SDL_SCANCODE_RETURN},
    {"select", "Select", SDL_SCANCODE_RSHIFT},
    {"ls_up", "Left stick Up", SDL_SCANCODE_UNKNOWN},
    {"ls_down", "Left stick Down", SDL_SCANCODE_UNKNOWN},
    {"ls_left", "Left stick Left", SDL_SCANCODE_UNKNOWN},
    {"ls_right", "Left stick Right", SDL_SCANCODE_UNKNOWN},
    {"rs_up", "Right stick Up", SDL_SCANCODE_UNKNOWN},
    {"rs_down", "Right stick Down", SDL_SCANCODE_UNKNOWN},
    {"rs_left", "Right stick Left", SDL_SCANCODE_UNKNOWN},
    {"rs_right", "Right stick Right", SDL_SCANCODE_UNKNOWN},
};
static const int kKeyCount = (int)(sizeof(kKeys) / sizeof(kKeys[0]));

#define AC_KEY_CODE(name, key) SDL_SCANCODE_##key,
static constexpr SDL_Scancode kDefaultKeys[] = { AC_KEYBOARD_DEFAULTS(AC_KEY_CODE) };
#undef AC_KEY_CODE
static_assert(sizeof(kDefaultKeys)/sizeof(*kDefaultKeys) == kKeyCount);

struct HotDef {
    const char* key;  // config.ini [KeyMap] name
    const char* label;
    const char* def;
};

static const HotDef kHot[] = {
    {"Menu", "In-game menu", "Escape"},
    {"Fullscreen", "Toggle fullscreen", "Alt+Return, Ctrl+F"},
    {"Turbo", "Fast forward (hold)", "Tab"},
    {"TurboToggle", "Fast forward (toggle)", "F9"},
    {"SaveStateMenu", "Save state menu", "F7"},
    {"Rewind", "Rewind", "F8"},
    {"Scanlines", "Toggle scanlines", "F6"},
    {"DisplayPerf", "Show FPS", "F"},
    {"VolumeUp", "Volume up", "Keypad +"},
    {"VolumeDown", "Volume down", "Keypad -"},
    {"Reset", "Restart game", "Ctrl+R"},
};
static const int kHotCount = (int)(sizeof(kHot) / sizeof(kHot[0]));

// Controller twin of each hotkey: settings.toml [hotkeys] key and default (button-combo encoding).
static const char* const kHotPadKey[] = {"menu_pad", "fullscreen_pad", "fast_forward_pad",
                                         "fast_forward_toggle_pad", "save_state_menu_pad", "rewind_pad",
                                         "scanlines_pad", "fps_pad", "volume_up_pad", "volume_down_pad",
                                         "restart_pad"};
static const int kHotPadDef[] = {1032, 0, 1528, 0, 2040, 1272, 0, 0, 0, 0, 0};

static const char* const kRendererNames[] = {"Software", "OpenGL", "Vulkan"};
static const int kWindowW[] = {960, 1280, 1600, 1920, 2560};
static const int kRates[] = {22050, 32000, 44100, 48000};
static const int kRewindDepth[] = {50, 100, 150, 200};
static const int kRewindInterval[] = {1, 4, 8, 12, 15};
static const char* const kResPresets[] = {"native", "720p", "1080p", "1440p", "4k", "5k", "8k", "display"};
static const char* const kResNames[] = {
    "1x (240 lines)", "2x (480 lines)", "3x (720 lines)", "4x (960 lines)", "5x (1200 lines)",
    "6x (1440 lines)", "7x (1680 lines)", "8x (1920 lines)", "Native",
    "720p", "1080p", "1440p", "4K", "5K", "8K", "Match display"};

static fs::path g_exe_dir;
static AcTitle::Launch g_title_launch;
static double g_launch_speed = 0; // 0 uses the saved slider, -1 is unlimited.
static int g_launch_cache = -1;
static bool g_cache_chosen = false;
static bool g_launch_analog = false;
static bool g_product_profile = false;
static bool g_setup_busy = false;
static bool g_back_to_hub = false;
static fs::path g_root;
static CommonSettings g_common;
static GameState g_state[3];
// Indexed by mouse_aim, independent of which physical pad is selected.
using KeyLayout = std::array<SDL_Scancode, kKeyCount>;
static KeyLayout g_binds[2];
static int g_capture_layout = 0;
static std::string g_hot[16];

struct PadInfo {
    SDL_JoystickID id;
    SDL_Gamepad* pad;
    std::string name, guid, key, path_key;
};
static std::vector<PadInfo> g_pads;
static std::string g_device = "auto";  // keyboard, auto or SDL GUID
static std::string g_device_key;  // physical device when multiple pads share a GUID
static std::string g_padmap[24];
static int g_pad_capture = -1;
// Default controller sources, in kKeys order (same names input.ini uses).
static const char* const kPadDef[24] = {
    "dpup", "dpdown", "dpleft", "dpright", "y", "b", "a", "x", "leftshoulder", "lefttrigger",
    "rightshoulder", "righttrigger", "leftstick", "rightstick", "start", "back", "lefty-", "lefty+",
    "leftx-", "leftx+", "righty-", "righty+", "rightx-", "rightx+"};
static int g_capture = -1;      // index into kKeys while waiting for a key press
static int g_hot_capture = -1;  // index into kHot while waiting for a key combo
static int g_hot_col = 0;       // 0 = keyboard column, 1 = controller column
static double g_hot_t0 = 0;     // when the capture window opened
static uint32_t g_hot_held = 0, g_hot_best = 0;
static int g_hot_axis = 0;
static int g_hotpad[16];
static const double kCaptureSecs = 3.0;
static double g_synced_until = 0;  // time until which the "synced" notice shows
static float g_ui = 1.0f;       // display scale
static float g_row_x = 0;       // x where a row's control starts

struct IntField {
    const char* name;
    int* v;
    int lo, hi;
};
static std::vector<IntField> g_fields;

static void init_fields() {
    CommonSettings& c = g_common;
    g_fields = {
        {"window", &c.window, 0, 4}, {"renderer", &c.renderer, 0, 2}, {"res", &c.res, 0, 15},
        {"dynres", &c.dynres, 0, 1}, {"dynres_min", &c.dynres_min, 0, 15}, {"fullscreen", &c.fullscreen, 0, 2}, {"aspect", &c.aspect, 0, 2},
        {"mipmap", &c.mipmap, 0, 1}, {"anisotropy", &c.anisotropy, 1, 16},
        {"native_analog", &c.native_analog, 0, 1},
        {"hard_lock", &c.hard_lock, 0, 1}, {"camera_step", &c.camera_step, 0, 4},
        {"texfilter", &c.texfilter, 0, 2}, {"aa", &c.aa, 0, 1}, {"fmv", &c.fmv, 0, 3},
        {"geometry", &c.geometry, 0, 1}, {"persp", &c.persp, 0, 1}, {"screen", &c.screen, 0, 3},
        {"scanlines", &c.scanlines, 0, 1}, {"scan_strength", &c.scan_strength, 0, 100},
        {"vsync", &c.vsync, 0, 2}, {"interp", &c.interp, 0, 1},
        {"dynamic_frame_skip", &c.dynamic_frame_skip, 0, 1}, {"lock_30fps", &c.lock_30fps, 0, 1}, {"fov", &c.fov, 50, 200},
        {"lowlat", &c.lowlat, 0, 1}, {"render_thread", &c.render_thread, 0, 1},
        {"present_thread", &c.present_thread, 0, 1}, {"frame_gen", &c.frame_gen, 0, 1},
        {"rate", &c.rate, 0, 3}, {"audio", &c.audio, 0, 1},
        {"ff_audio", &c.ff_audio, 0, 1}, {"volume", &c.volume, 0, 100},
        {"spuhq", &c.spuhq, 0, 1}, {"slot", &c.slot, 1, 12}, {"fastboot", &c.fastboot, 0, 1},
        {"mission_cache", &c.mission_cache, 0, 3},
        {"bioshle", &c.bioshle, 0, 1}, {"skipfmv", &c.skipfmv, 0, 1}, {"rewind", &c.rewind, 0, 1},
        {"rewind_depth", &c.rewind_depth, 0, 3}, {"rewind_interval", &c.rewind_interval, 0, 4},
        {"ff_speed", &c.ff_speed, 2, 16}, {"dual", &c.dual, 0, 1}, {"dual_dup", &c.dual_dup, 0, 1},
        {"mouse_aim", &c.mouse_aim, 0, 1}, {"mouse_aim_sensitivity", &c.mouse_aim_sensitivity, 25, 200},
        {"mouse_left_action", &c.mouse_left_action, 0, 13},
        {"mouse_right_action", &c.mouse_right_action, 0, 13},
        {"mouse_middle_action", &c.mouse_middle_action, 0, 13},
        {"deadzone", &c.deadzone, 0, 50}, {"card1", &c.card1, 0, 1}, {"card2", &c.card2, 0, 1},
    };
}

// Armored Core palette from recomp-ui's launcher theme.
static ImVec4 rgb(int hex, float a = 1.0f) {
    return ImVec4(((hex >> 16) & 255) / 255.0f, ((hex >> 8) & 255) / 255.0f, (hex & 255) / 255.0f, a);
}
// Shared by the hub and its embedded panels. Keep the bright action fill
// separate from the darker amber used for text against light surfaces.
static ImVec4 kBg, kBg2, kPanel, kPanelHot, kControl, kControlHot, kBorder,
              kAmber, kAmberDim, kCyan, kText, kMuted, kGood, kBad;
static void set_palette(bool light) {
    kBg         = rgb(light ? 0xDEE6EC : 0x000000);
    kBg2        = rgb(light ? 0xF4F7FA : 0x060708);
    kPanel      = rgb(light ? 0xFAFCFD : 0x0B0D0F);
    kPanelHot   = rgb(light ? 0xD2EBF2 : 0x15181B);
    kControl    = rgb(light ? 0xEDF2F6 : 0x121518);
    kControlHot = rgb(light ? 0xFFE5B2 : 0x322506);
    kBorder     = rgb(light ? 0x879BAA : 0x38424D);
    kAmber      = rgb(light ? 0x904600 : 0xFF9E00);
    kAmberDim   = rgb(light ? 0x733500 : 0xBF7300);
    kCyan       = rgb(light ? 0x00647B : 0x00D1F2);
    kText       = rgb(light ? 0x172938 : 0xE0E7ED);
    kMuted      = rgb(light ? 0x485D6D : 0x9AAABB);
    kGood       = rgb(light ? 0x006944 : 0x00EB94);
    kBad        = rgb(light ? 0xAF2415 : 0xFF3814);
}
static ImU32 u32(const ImVec4& c) { return ImGui::ColorConvertFloat4ToU32(c); }

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

struct TomlDoc {
    std::vector<std::string> lines;

    void load(const fs::path& p) {
        std::ifstream f(p);
        std::string l;
        while (std::getline(f, l)) lines.push_back(l);
    }
    bool save(const fs::path& p) const {
        std::error_code ec;
        fs::create_directories(p.parent_path(), ec);
        std::ofstream f(p, std::ios::trunc);
        if (!f) return false;
        for (const auto& l : lines) f << l << "\n";
        return true;
    }
    static bool is_key(const std::string& t, const std::string& key) {
        if (t.rfind(key, 0) != 0) return false;
        const std::string rest = trim(t.substr(key.size()));
        return !rest.empty() && rest[0] == '=';
    }
    void set_root(const std::string& key, const std::string& val) {
        size_t i=0;
        for (; i<lines.size(); ++i) {
            const auto t=trim(lines[i]);
            if (!t.empty() && t[0]=='[') break;
            if (is_key(t,key)) {
                lines[i]=key+" = "+val;
                return;
            }
        }
        lines.insert(lines.begin()+static_cast<long>(i),key+" = "+val);
    }
    int root_integer(const std::string& key) const {
        for (const auto& line:lines) {
            const auto t=trim(line);
            if (!t.empty() && t[0]=='[') break;
            if (is_key(t,key)) return std::atoi(trim(t.substr(t.find('=')+1)).c_str());
        }
        return 0;
    }
    void set(const std::string& sec, const std::string& key, const std::string& val) {
        size_t hdr = lines.size();
        for (size_t i = 0; i < lines.size(); ++i)
            if (trim(lines[i]) == "[" + sec + "]") { hdr = i; break; }
        if (hdr == lines.size()) {
            if (!lines.empty() && !trim(lines.back()).empty()) lines.push_back("");
            lines.push_back("[" + sec + "]");
            lines.push_back(key + " = " + val);
            return;
        }
        size_t end = lines.size();
        for (size_t i = hdr + 1; i < lines.size(); ++i) {
            const std::string t = trim(lines[i]);
            if (!t.empty() && t[0] == '[') { end = i; break; }
            if (is_key(t, key)) { lines[i] = key + " = " + val; return; }
        }
        size_t ins = end;
        while (ins > hdr + 1 && trim(lines[ins - 1]).empty()) --ins;
        lines.insert(lines.begin() + (long)ins, key + " = " + val);
    }
    void remove(const std::string& sec, const std::string& key) {
        bool in = false;
        for (size_t i = 0; i < lines.size(); ++i) {
            const std::string t = trim(lines[i]);
            if (!t.empty() && t[0] == '[') in = t == "[" + sec + "]";
            else if (in && is_key(t, key)) { lines.erase(lines.begin() + (long)i); return; }
        }
    }
};

static std::string quote(const std::string& s) {
    std::string o = "\"";
    for (char c : s) { if (c == '\\' || c == '"') o += '\\'; o += c; }
    return o + "\"";
}
static const char* tf(int b) { return b ? "true" : "false"; }

static fs::path config_dir(int g) { return g_exe_dir / kGames[g].config_rel; }
static fs::path settings_path(int g) { return config_dir(g) / "settings.toml"; }
static fs::path hub_ini() { return g_exe_dir / "launcher.ini"; }
static fs::path mod_state_path() {
    return g_exe_dir / "features" / "state.toml";
}

static fs::path find_root() {
    fs::path p = g_exe_dir;
    for (int i = 0; i < 6; ++i) {
        std::error_code ec;
        if (fs::exists(p / "CMakeLists.txt", ec) && fs::exists(p / "games", ec)) return p;
        if (!p.has_parent_path() || p.parent_path() == p) break;
        p = p.parent_path();
    }
    return g_exe_dir;
}

static std::vector<std::string> read_roster(int g) {
    std::vector<std::string> out;
    const auto path = config_dir(g) / "game.toml";
    if (std::strcmp(kGames[g].id, "master-of-arena") == 0) {
        out = MasterRoster::read(path);
        if (out.empty()) {
            // Retain both existing hub preferences. Never infer a partial roster.
            out.resize(2);
            std::fprintf(stderr, "launcher: cannot read the Master of Arena disc list\n");
        }
    } else {
        // The other two launchers use the original single-image setting.
        std::ifstream f(path);
        std::string l;
        while (std::getline(f, l)) {
            const std::string t = trim(l);
            if (!TomlDoc::is_key(t, "disc")) continue;
            const size_t a = t.find('"'), b = t.rfind('"');
            if (a != std::string::npos && b > a) out.push_back(t.substr(a + 1, b - a - 1));
            break;
        }
    }
    for (auto& d : out) {
        if (d.empty()) continue;
        fs::path p(d);
        if (p.is_relative()) p = g_root / p;
        d = p.string();
    }
    return out;
}

static void set_buf(char* dst, const std::string& s) { std::snprintf(dst, kPathCap, "%s", s.c_str()); }

static void reset_binds(int layout) {
    std::copy_n(kDefaultKeys, kKeyCount, g_binds[layout].begin());
}

static void bind_key(KeyLayout& keys, int index, SDL_Scancode key) {
    // Swap occupied keys so a movement key never silently triggers two actions.
    if (key != SDL_SCANCODE_UNKNOWN && key != keys[index]) {
        for (int i = 0; i < kKeyCount; ++i)
            if (keys[i] == key) keys[i] = keys[index];
    }
    keys[index] = key;
}
static void reset_hotkeys() {
    for (int i = 0; i < kHotCount; ++i) {
        g_hot[i] = kHot[i].def;
        g_hotpad[i] = kHotPadDef[i];
    }
}
static void reset_padmap() {
    for (int i = 0; i < kKeyCount; ++i) g_padmap[i] = kPadDef[i];
}

static void refresh_pads() {
    for (auto& p : g_pads)
        if (p.pad) SDL_CloseGamepad(p.pad);
    g_pads.clear();
    int n = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&n);
    for (int i = 0; ids && i < n; ++i) {
        PadInfo p;
        p.id = ids[i];
        p.pad = SDL_OpenGamepad(ids[i]);
        const char* nm = SDL_GetGamepadNameForID(ids[i]);
        p.name = nm ? nm : "Controller";
        char guid[64] = {0};
        SDL_GUIDToString(SDL_GetJoystickGUIDForID(ids[i]), guid, sizeof(guid));
        p.guid = guid;
#if defined(__linux__) || defined(_WIN32)
        const auto info = link_pad_info(p.id, i + 1);
        p.name = std::to_string(i + 1) + "  /  " + info.name;
        p.key = info.key;
        p.path_key = info.path_key;
#endif
        g_pads.push_back(p);
    }
    SDL_free(ids);
    // Some controllers report identical serials. Use their separate paths.
    for (size_t i = 0; i < g_pads.size(); ++i) {
        const auto key = g_pads[i].key;
        for (size_t j = i + 1; j < g_pads.size(); ++j) {
            if (key != g_pads[j].key) continue;
            g_pads[i].key = g_pads[i].path_key;
            g_pads[j].key = g_pads[j].path_key;
        }
    }
}

// Move focus immediately across child windows. A deferred tab request can be
// cancelled when the previously focused widget is submitted later in the frame.
static void focus_menu_item() {
    ImGui::NavMoveRequestCancel();
    ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
    ImGui::SetNavCursorVisible(true);
}

// Directional scoring from a tab can otherwise land in the game list, which
// starts higher on screen than the first setting in the selected panel.
static void enter_menu_panel(bool down) {
    if (down && ImGui::IsItemFocused()) {
        ImGui::NavMoveRequestCancel();
        ImGui::NavInitWindow(ImGui::GetCurrentWindow(), true);
    }
}

// Keep the order and wording identical in the wizard and the two tabs.
struct KeyAction { int index; const char* label; };
static constexpr KeyAction kActions[] = {
    {0, "Forward (Up)"}, {1, "Backward (Down)"}, {8, "Strafe left (L1)"}, {10, "Strafe right (R1)"},
    {2, "Turn left (Left)"}, {3, "Turn right (Right)"}, {9, "Look up (L2)"}, {11, "Look down (R2)"},
    {6, "Boost (Cross)"}, {7, "Fire (Square)"}, {4, "Weapon (Triangle)"}, {5, "Blade (Circle)"},
    {13, "Target Assist (R3)"}, {12, "L3"}, {14, "Start"}, {15, "Select"}
};
static constexpr int kActionCount = int(std::size(kActions));

// The Unity player forwards these keyboard scancodes to the native runtime.
static bool playable_key(SDL_Scancode code) {
    return (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_0) ||
           (code >= SDL_SCANCODE_F1 && code <= SDL_SCANCODE_F12) ||
           (code >= SDL_SCANCODE_RIGHT && code <= SDL_SCANCODE_UP) ||
           code == SDL_SCANCODE_RETURN || code == SDL_SCANCODE_TAB ||
           code == SDL_SCANCODE_SPACE || code == SDL_SCANCODE_MINUS ||
           code == SDL_SCANCODE_EQUALS || code == SDL_SCANCODE_LSHIFT ||
           code == SDL_SCANCODE_RSHIFT || code == SDL_SCANCODE_LCTRL ||
           code == SDL_SCANCODE_RCTRL || code == SDL_SCANCODE_LALT;
}

struct KeyWizard {
    bool open = false, cancel = false, apply = false, unsupported = false;
    int step = 0;
    // Undo must also restore the other side of any key swap.
    KeyLayout history[kActionCount + 1]{};

    void back() {
        if (step) --step;
        unsupported = false;
    }
    void next(SDL_Scancode key, bool skip = false) {
        if (step == kActionCount) return;
        history[step + 1] = history[step];
        if (!skip) bind_key(history[step + 1], kActions[step].index, key);
        ++step;
        unsupported = false;
    }
    void press(SDL_Scancode key) {
        if (key == SDL_SCANCODE_ESCAPE) cancel = true;
        else if (key == SDL_SCANCODE_BACKSPACE) back();
        else if (step == kActionCount) apply |= key == SDL_SCANCODE_RETURN;
        else if (key == SDL_SCANCODE_TAB) next(SDL_SCANCODE_UNKNOWN, true);
        else if (key == SDL_SCANCODE_DELETE) next(SDL_SCANCODE_UNKNOWN);
        else if (playable_key(key)) next(key);
        else unsupported = true;
    }
};
static KeyWizard g_wizard;
static bool g_unsupported_key = false;

static bool capturing_binding() {
    return g_wizard.open || g_capture >= 0 || g_pad_capture >= 0 || g_hot_capture >= 0;
}

// Use the hub's existing SDL handles so every connected pad can drive the
// menus without changing the player's gameplay device. Merge the left stick
// with the D-pad for directional focus and ImGui's normal key repeat.
static void menu_gamepad_input(ImGuiIO& io, bool blocked) {
    static bool wait_for_release = false;
    unsigned buttons = 0;
    for (const auto& device : g_pads) {
        if (!device.pad) continue;
        for (int i = 0; i <= SDL_GAMEPAD_BUTTON_DPAD_RIGHT; ++i)
            if (SDL_GetGamepadButton(device.pad, static_cast<SDL_GamepadButton>(i)))
                buttons |= 1u << i;
        const int x = SDL_GetGamepadAxis(device.pad, SDL_GAMEPAD_AXIS_LEFTX);
        const int y = SDL_GetGamepadAxis(device.pad, SDL_GAMEPAD_AXIS_LEFTY);
        if (std::max(std::abs(x), std::abs(y)) > 16000) {
            const auto direction = std::abs(x) > std::abs(y)
                ? (x < 0 ? SDL_GAMEPAD_BUTTON_DPAD_LEFT : SDL_GAMEPAD_BUTTON_DPAD_RIGHT)
                : (y < 0 ? SDL_GAMEPAD_BUTTON_DPAD_UP : SDL_GAMEPAD_BUTTON_DPAD_DOWN);
            buttons |= 1u << direction;
        }
    }
    // A button used for a binding, or held when focus returns from the game,
    // must be released before it can activate a menu item.
    if (blocked) wait_for_release = true;
    if (wait_for_release && !buttons) wait_for_release = false;
    if (blocked || wait_for_release) buttons = 0;
    if (!g_pads.empty()) io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    auto feed = [&](ImGuiKey key, SDL_GamepadButton button) {
        io.AddKeyEvent(key, (buttons & (1u << button)) != 0);
    };
    feed(ImGuiKey_GamepadDpadLeft, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
    feed(ImGuiKey_GamepadDpadRight, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    feed(ImGuiKey_GamepadDpadUp, SDL_GAMEPAD_BUTTON_DPAD_UP);
    feed(ImGuiKey_GamepadDpadDown, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    feed(ImGuiKey_GamepadFaceDown, SDL_GAMEPAD_BUTTON_SOUTH);
    feed(ImGuiKey_GamepadFaceRight, SDL_GAMEPAD_BUTTON_EAST);
    feed(ImGuiKey_GamepadFaceLeft, SDL_GAMEPAD_BUTTON_WEST);
    feed(ImGuiKey_GamepadL1, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    feed(ImGuiKey_GamepadR1, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    feed(ImGuiKey_GamepadStart, SDL_GAMEPAD_BUTTON_START);
}

static int g_link_port = 9418;

static void load_hub() {
    std::ifstream f(hub_ini());
    bool has_mouse_keys = false;
    std::string l;
    while (std::getline(f, l)) {
        const size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = trim(l.substr(0, eq)), v = trim(l.substr(eq + 1));
        if (k == "lock_30fps" && v != "0" && v != "1") continue;
#ifdef _WIN32
        // Never start a full prebuild from a malformed profile value.
        if (k == "mission_cache") {
            g_common.mission_cache = v.size()==1 && v[0]>='0' && v[0]<='3' ? v[0]-'0' : 0;
            continue;
        }
#endif
        const int n = std::atoi(v.c_str());
        bool done = false;
        for (auto& fld : g_fields)
            if (k == fld.name) { *fld.v = std::clamp(n, fld.lo, fld.hi); done = true; break; }
        if (done) continue;
        if (k == "mod_preferences_migrated") g_mod_preferences_migrated = n == 1;
        else if (k == "boot_preferences_migrated") g_boot_preferences_migrated = n == 1;
        else if (k == "bios") set_buf(g_common.bios, v);
        else if (k == "link_port" && n > 0 && n <= 65535) g_link_port = n;
        else if (k == "device_key") g_device_key = v;
        else if (k == "device") g_device = v.empty() ? "keyboard" : v;
        else if (k.rfind("pad.", 0) == 0) {
            for (int i = 0; i < kKeyCount; ++i)
                if (k == std::string("pad.") + kKeys[i].key) g_padmap[i] = v;
        }
        else if (k == "memcard_dir") set_buf(g_common.memcard_dir, v);
        else if (k.rfind("bind.", 0) == 0 || k.rfind("mouse_bind.", 0) == 0) {
            const bool mouse = k.rfind("mouse_bind.", 0) == 0;
            const auto name = k.substr(k.find('.') + 1);
            for (int i = 0; i < kKeyCount; ++i) {
                if (name != kKeys[i].key) continue;
                has_mouse_keys |= mouse;
                g_binds[mouse][i] = v == "None" ? SDL_SCANCODE_UNKNOWN : SDL_GetScancodeFromName(v.c_str());
                break;
            }
        } else if (k.rfind("hotpad.", 0) == 0) {
            for (int i = 0; i < kHotCount; ++i)
                if (k == std::string("hotpad.") + kHot[i].key) g_hotpad[i] = n;
        } else if (k.rfind("hot.", 0) == 0) {
            for (int i = 0; i < kHotCount; ++i)
                if (k == std::string("hot.") + kHot[i].key) g_hot[i] = v;
        } else
            for (int g = 0; g < kGameCount; ++g) {
                const std::string id = kGames[g].id;
                if (k.rfind(music_prefix(g),0) == 0)
                    g_music[g].read(k.substr(music_prefix(g).size()),v);
                if (k == "undub." + id) g_undub[g] = n == 1;
                if (k == "cheats." + id && n >= 0)
                    g_cheats[g] = unsigned(n) & (AcCheats::Enabled | AcCheats::profiles[g].allowed);
                if (k == "boot." + id) g_state[g].boot = std::max(1, n);
                for (size_t i = 0; i < g_state[g].edit.size(); ++i)
                    if (k == "path." + id + "." + std::to_string(i + 1)) set_buf(g_state[g].edit[i].data(), v);
            }
    }
    if (!has_mouse_keys) {
        // Upgrade the untouched layout and the old WASD-only edit that left
        // W/A/S doubled on R1, Triangle and Circle. Keep other custom layouts.
        bool stock = true, overlap = true;
        const SDL_Scancode wasd[] = {SDL_SCANCODE_W, SDL_SCANCODE_S, SDL_SCANCODE_A, SDL_SCANCODE_D};
        for (int i = 0; i < kKeyCount; ++i) {
            stock &= g_binds[0][i] == kKeys[i].legacy;
            overlap &= g_binds[0][i] == (i < 4 ? wasd[i] : kKeys[i].legacy);
        }
        if (stock || overlap) reset_binds(0);
        g_binds[1] = g_binds[0];
    }
    if (!g_boot_preferences_migrated) {
        // Old launcher files always echoed false for HLE, which the runtime
        // deliberately ignored. Preserve the active game default on upgrade
        // unless the profile already contained explicit format-2 settings.
        TomlDoc current;
        current.load(g_exe_dir / "settings.toml");
        if (current.root_integer("settings_format") < 2)
            g_common.bioshle = 1;
        g_boot_preferences_migrated = true;
    }
}

static const char* bind_name(SDL_Scancode sc) {
    if (sc == SDL_SCANCODE_UNKNOWN) return "None";
    const char* n = SDL_GetScancodeName(sc);
    return n && n[0] ? n : "None";
}

static std::string hub_state() {
    std::ostringstream f;
    f << "device_key=" << g_device_key << "\n";
    f << "link_port=" << g_link_port << "\n";
    f << "mod_preferences_migrated=" << g_mod_preferences_migrated << "\n";
    f << "boot_preferences_migrated=" << g_boot_preferences_migrated << "\n";
    for (auto& fld : g_fields) f << fld.name << "=" << *fld.v << "\n";
    f << "bios=" << g_common.bios << "\nmemcard_dir=" << g_common.memcard_dir << "\ndevice=" << g_device << "\n";
    for (int i = 0; i < kKeyCount; ++i) f << "pad." << kKeys[i].key << "=" << g_padmap[i] << "\n";
    for (int i = 0; i < kKeyCount; ++i) {
        f << "bind." << kKeys[i].key << "=" << bind_name(g_binds[0][i]) << "\n";
        f << "mouse_bind." << kKeys[i].key << "=" << bind_name(g_binds[1][i]) << "\n";
    }
    for (int i = 0; i < kHotCount; ++i) f << "hot." << kHot[i].key << "=" << g_hot[i] << "\n";
    for (int i = 0; i < kHotCount; ++i) f << "hotpad." << kHot[i].key << "=" << g_hotpad[i] << "\n";
    for (int g = 0; g < kGameCount; ++g) {
        g_music[g].save(f,music_prefix(g));
        f << "undub." << kGames[g].id << "=" << g_undub[g] << "\n";
        f << "cheats." << kGames[g].id << "=" << g_cheats[g] << "\n";
        f << "boot." << kGames[g].id << "=" << g_state[g].boot << "\n";
        for (size_t i = 0; i < g_state[g].edit.size(); ++i)
            if (g_state[g].edit[i][0])
                f << "path." << kGames[g].id << "." << (i + 1) << "=" << g_state[g].edit[i].data() << "\n";
    }
    return f.str();
}

static std::string last_hub_state;

static void save_hub() {
    // launcher.ini is a flat list. Keep the normal hub serializer authoritative
    // and retain unrelated keys from external tools. Include previously written
    // keys so clearing an optional music or disc path actually removes it.
    const auto current = hub_state();
    std::set<std::string> owned;
    const auto collect = [&](const std::string& data) {
        std::istringstream in(data);
        std::string line;
        while (std::getline(in, line)) owned.insert(line.substr(0, line.find('=')));
    };
    collect(last_hub_state);
    collect(current);
    std::string extras;
    {
        std::ifstream in(hub_ini());
        std::string line;
        while (std::getline(in, line)) {
            const auto eq = line.find('=');
            if (eq == std::string::npos || !owned.count(trim(line.substr(0, eq))))
                extras += line + "\n";
        }
        if (in.bad()) return;
    }
    if (std::ofstream(hub_ini(), std::ios::trunc) << current << extras) last_hub_state = current;
}

// Every game reads keybinds.ini from its own folder, so one shared mapping is written to each.
static void write_keybinds(int g) {
    std::ofstream f(config_dir(g) / "keybinds.ini", std::ios::trunc);
    if (!f) return;
    f << "# Written by the Armored Core launcher; the same mapping is used by every game.\n\n[player1]\n";
    for (int i = 0; i < kKeyCount; ++i) {
        char line[96];
        std::snprintf(line, sizeof(line), "%-10s= %s\n", kKeys[i].key, bind_name(g_binds[g_common.mouse_aim][i]));
        f << line;
    }
    f << "\n[player2]\n";
    for (int i = 0; i < kKeyCount; ++i) {
        char line[96];
        std::snprintf(line, sizeof(line), "%-10s= None\n", kKeys[i].key);
        f << line;
    }
}

static void write_inputini(int g) {
    std::ofstream f(config_dir(g) / "input.ini", std::ios::trunc);
    if (!f) return;
    f << "; Written by the Armored Core launcher; the same controller mapping is used by every game.\n\n"
      << "[controller]\nenabled = true\ndevice = 0\ndeadzone = " << g_common.deadzone * 32767 / 100
      << "\n\n[mapping]\n";
    for (int i = 0; i < kKeyCount; ++i) f << kKeys[i].key << " = " << g_padmap[i] << "\n";
}

// Hotkeys are read from config.ini next to the executables, so one file serves every game.
static void write_hotkeys() {
    const fs::path path = g_exe_dir / "config.ini";
    TomlDoc d;
    d.load(path);
    for (int i = 0; i < kHotCount; ++i) d.set("KeyMap", kHot[i].key, g_hot[i].empty() ? "None" : g_hot[i]);
    d.save(path);
}

static void load_mod_features() {
    auto root = mod_state_path().parent_path() / "bundled";
    if (!fs::exists(root)) root = g_root / "psxrecomp/runtime/features/builtin/packages";
    g_mod_features = ModSettings::load(root, mod_state_path());
    if (g_mod_preferences_migrated) return;

    // Preferences that used to be written into settings.toml now belong to
    // the built-in features. Preserve enabled mod configurations; otherwise
    // carry the old launcher choices forward once.
    auto enable = [](ModFeature& feature) {
        feature.enabled = true;
        feature.dirty = true;
    };
    auto set_option = [](ModFeature& feature, const char* id, const std::string& value) {
        if (auto* option = feature.option(id); option && option->value != value) {
            option->value = value;
            option->dirty = feature.dirty = true;
        }
    };
    const auto& c = g_common;
    if (auto* f = find_feature("pgxp"); f && !f->enabled && (c.geometry || c.persp)) {
        enable(*f);
        set_option(*f, "geometry", tf(c.geometry));
        set_option(*f, "perspective", tf(c.persp));
    }
    if (auto* f = find_feature("image-filtering"); f && !f->enabled &&
            (c.texfilter != 1 || c.aa || c.fmv)) {
        static const char* const texture[] = {"nearest", "bilinear", "xbr"};
        static const char* const movie[] = {"nearest", "bilinear", "sharp", "bicubic"};
        enable(*f);
        set_option(*f, "texture_filtering", texture[c.texfilter]);
        set_option(*f, "smoothing", c.aa ? "smooth" : "sharp");
        set_option(*f, "fmv_filtering", movie[c.fmv]);
    }
    if (auto* f = find_feature("enhanced-audio"); f && !f->enabled && c.spuhq)
        enable(*f);
    if (auto* f = find_feature("rewind"); f && !f->enabled && c.rewind) {
        enable(*f);
        set_option(*f, "buffer", std::to_string(kRewindDepth[c.rewind_depth]));
        set_option(*f, "interval", std::to_string(kRewindInterval[c.rewind_interval]));
    }
}

static bool save_mod_features() {
    if (ModSettings::save(mod_state_path(), g_mod_features)) {
        if (!g_mod_features.empty()) g_mod_preferences_migrated = true;
        return true;
    }
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Settings",
        "Could not save features/state.toml. Check the file and folder permissions.", nullptr);
    return false;
}

// The runtime builds its disc roster from the staged game.toml, so the chosen images go there.
static bool rewrite_roster(int g) {
    if (std::strcmp(kGames[g].id, "master-of-arena") != 0) return false;
    std::vector<std::string> paths;
    for (const auto& e : g_state[g].edit) paths.emplace_back(e.data());
    return MasterRoster::update(config_dir(g) / "game.toml", paths);
}

static void apply_to_game(int g) {
    const fs::path path = settings_path(g);
    TomlDoc d;
    d.load(path);
    const CommonSettings& c = g_common;
    char buf[32];
    // Format 2 makes these explicitly chosen boot settings valid overrides.
    if (d.root_integer("settings_format") < 2)
        d.set_root("settings_format", "2");

    static const char* const kRenderer[] = {"\"software\"", "\"opengl\"", "\"vulkan\""};
    d.set("video", "renderer", kRenderer[c.renderer]);
    static const char* const kAspect[] = {"\"4:3\"", "\"16:9\"", "\"21:9\""};
    d.set("video", "aspect_ratio", kAspect[c.aspect]);
    d.set("video", "window_width", std::to_string(kWindowW[c.window]));
    d.set("video", "fullscreen", std::to_string(c.fullscreen));
    if (c.res < 8) {
        d.set("video", "supersampling", std::to_string(c.res + 1));
        d.set("video", "internal_resolution", std::to_string((c.res + 1) * 240));
    } else {
        d.set("video", "internal_resolution", quote(kResPresets[c.res - 8 == 7 ? 7 : c.res - 8]));
    }
    d.set("video", "dynamic_resolution", tf(c.dynres));
    if (c.dynres_min < 8) d.set("video", "dynamic_resolution_min", std::to_string((c.dynres_min + 1) * 240));
    else d.set("video", "dynamic_resolution_min", quote(kResPresets[c.dynres_min - 8]));
    d.set("video", "vsync", c.vsync == 0 ? "\"immediate\"" : c.vsync == 2 ? "\"adaptive\"" : "\"on\"");
    if (find_feature("image-filtering")) {
        d.remove("video", "texture_filtering");
        d.remove("video", "antialiasing");
        d.remove("video", "fmv_filter");
    }
    d.set("video", "texture_lod", quote(c.mipmap ? "mipmap" : "off"));
    d.set("video", "anisotropic_filtering", std::to_string(c.anisotropy));
    // The Image Filtering feature owns smoothing and FMV scaling.
    static const char* const kScreen[] = {"\"raw\"", "\"crt\"", "\"composite\"", "\"trinitron\""};
    d.set("video", "crt_filter", kScreen[c.screen]);
    d.set("video", "scanlines", tf(c.scanlines));
    std::snprintf(buf, sizeof(buf), "%.2f", c.scan_strength / 100.0);
    d.set("video", "scanline_strength", buf);
    d.set("video", "frame_interpolation", tf(c.interp));
    d.set("video", "dynamic_frame_skip", tf(c.dynamic_frame_skip));
    std::snprintf(buf, sizeof(buf), "%.2f", c.fov / 100.0);
    d.set("video", "fov_scale", buf);
    if (find_feature("pgxp")) {
        // A legacy explicit false overrides the PGXP feature. Remove both
        // old overrides so the shared mod options are authoritative.
        d.remove("video", "geometry_correction");
        d.remove("video", "perspective_texturing");
    } else {
        d.set("video", "geometry_correction", tf(c.geometry));
        d.set("video", "perspective_texturing", tf(c.persp));
    }
    d.set("video", "low_latency_input", tf(c.lowlat));
    // Keep the user's preference in launcher.ini when switching to another
    // backend. Write only the active pipeline to the selected game.
    const bool threaded = c.renderer == 1 && c.render_thread;
    d.set("video", "render_thread", tf(threaded));
    d.set("video", "present_thread", tf(threaded && c.present_thread));
    d.set("video", "frame_generation", tf(false));
    d.set("video", "fast_boot", tf(c.fastboot));
    d.set("video", "auto_skip_fmv", tf(c.skipfmv));
    d.set("video", "bios_hle", tf(c.bioshle));
    d.remove("video", "rewind");
    d.remove("video", "rewind_depth");
    d.remove("video", "rewind_interval");
    d.set("audio", "enabled", tf(c.audio));
    d.set("audio", "volume", std::to_string(c.volume));
    d.set("hotkeys", "fast_forward_audio", tf(c.ff_audio));
    d.remove("audio", "spu_hq");
    d.remove("audio", "frequency");
    d.set("savestate", "slot", std::to_string(c.slot));
    d.set("hotkeys", "fast_forward_speed", std::to_string(std::min(c.ff_speed, 5)));
    for (int i = 0; i < kHotCount; ++i) d.set("hotkeys", kHotPadKey[i], std::to_string(g_hotpad[i]));
    d.set("controller", "p1_device", quote(g_device));
    d.set("controller", "dual_analog_buttons", tf(c.dual));
    d.set("controller", "dual_analog_duplicate_face", tf(c.dual && c.dual_dup));
    d.set("controller", "hard_lock", tf(c.hard_lock));
    d.set("controller", "mouse_aim", tf(c.mouse_aim));
    d.set("controller", "mouse_aim_sensitivity", std::to_string(c.mouse_aim_sensitivity));
    d.set("controller", "mouse_left_action", std::to_string(c.mouse_left_action));
    d.set("controller", "mouse_right_action", std::to_string(c.mouse_right_action));
    d.set("controller", "mouse_middle_action", std::to_string(c.mouse_middle_action));
    const int dz = c.deadzone * 32767 / 100;
    d.set("controller", "p1_deadzone", std::to_string(dz));
    d.set("controller", "p2_deadzone", std::to_string(dz));
    d.set("bios", "path", quote(c.bios));
    d.set("memcard", "dir", quote(c.memcard_dir[0] ? std::string(c.memcard_dir) : (AcPacks::user_dir(g_root) / "saves").string()));
    d.set("memcard", "enable1", tf(c.card1));
    d.set("memcard", "enable2", tf(c.card2));

    GameState& s = g_state[g];
    if (s.multi()) {
        if (rewrite_roster(g)) {
            const int idx = std::clamp(s.boot, 1, (int)s.edit.size());
            d.set("disc", "selected", std::to_string(idx));
            d.set("disc", "path", quote(s.edit[(size_t)idx - 1].data()));
        } else {
            std::fprintf(stderr, "launcher: Master of Arena roster unchanged. Check game.toml.\n");
        }
    } else if (!s.edit.empty() && s.edit[0][0]) {
        d.set("disc", "path", quote(s.edit[0].data()));
    }
    if (!d.save(path)) std::fprintf(stderr, "launcher: could not write %s\n", path.string().c_str());
    write_keybinds(g);
    write_inputini(g);
    write_hotkeys();
}

static bool exists(const char* p) {
    std::error_code ec;
    return p && p[0] && fs::exists(p, ec);
}

static std::string dialog_start(const char* cur) {
    std::string s = cur && cur[0] ? fs::path(cur).parent_path().string() : g_root.string();
    if (s.empty()) s = g_root.string();
    return s + "/";
}

static void browse_file(char* buf, const char* title, bool disc) {
    static const char* const kDisc[] = {"*.cue", "*.chd", "*.bin", "*.iso", "*.img", "*.pbp"};
    static const char* const kBios[] = {"*.bin", "*.BIN"};
    const std::string start = dialog_start(buf);
    const char* r = disc ? tinyfd_openFileDialog(title, start.c_str(), 6, kDisc, "Disc images", 0)
                         : tinyfd_openFileDialog(title, start.c_str(), 2, kBios, "BIOS images", 0);
    if (r) set_buf(buf, r);
}

static void browse_folder(char* buf, const char* title) {
    const std::string start = dialog_start(buf);
    const char* r = tinyfd_selectFolderDialog(title, start.c_str());
    if (r) set_buf(buf, r);
}

// "// TITLE //" panel heading with a tag box, as in the game launchers.
static void heading(const char* tag, const char* title) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    const float h = ImGui::GetTextLineHeight();
    const ImVec2 ts = ImGui::CalcTextSize(tag);
    const float box = 26.0f * g_ui;
    const float boxw = std::max(box, ts.x + 12 * g_ui);
    dl->AddRect(ImVec2(p.x, p.y), ImVec2(p.x + boxw, p.y + box), u32(kCyan), 0, 0, g_ui);
    dl->AddText(ImVec2(p.x + (boxw - ts.x) * 0.5f, p.y + (box - ts.y) * 0.5f), u32(kAmber), tag);
    float x = p.x + boxw + 10 * g_ui;
    const float y = p.y + (box - h) * 0.5f;
    dl->AddText(ImVec2(x, y), u32(kAmber), "// ");
    x += ImGui::CalcTextSize("// ").x;
    char ch[2] = {0, 0};
    for (const char* q = title; *q; ++q) {
        ch[0] = *q;
        dl->AddText(ImVec2(x, y), u32(kCyan), ch);
        x += ImGui::CalcTextSize(ch).x + 1.5f * g_ui;
    }
    dl->AddText(ImVec2(x, y), u32(kAmber), " //");
    const float w = ImGui::GetContentRegionAvail().x;
    dl->AddLine(ImVec2(p.x, p.y + box + 5 * g_ui), ImVec2(p.x + w, p.y + box + 5 * g_ui), u32(kBorder), g_ui);
    dl->AddRectFilled(ImVec2(p.x, p.y + box + 4 * g_ui), ImVec2(p.x + 22 * g_ui, p.y + box + 6 * g_ui), u32(kAmber));
    ImGui::Dummy(ImVec2(w, box + 14 * g_ui));
}

static void tooltip(const char* text) {
    if (!text || !*text || !ImGui::BeginTooltip()) return;
    const float width = std::min(24.0f * ImGui::GetFontSize(), ImGui::GetIO().DisplaySize.x * 0.65f);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

static GLuint load_texture(const fs::path&, int*, int*);

static bool g_tip_label_hot = false;

// Label on the left in muted text, control right-anchored (width ctrl_w), as in the game launchers.
static void row_label(const char* s, float ctrl_w = -1.0f) {
    const float width = ImGui::GetContentRegionAvail().x;
    if (ctrl_w < 0) ctrl_w = 190.0f * g_ui;
    ctrl_w = std::min(width, ctrl_w);
    const bool fits = ImGui::CalcTextSize(s).x + ImGui::GetStyle().ItemSpacing.x + ctrl_w <= width;
    const float x = ImGui::GetCursorPosX();
    if (fits) ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
    ImGui::TextWrapped("%s", s);
    ImGui::PopStyleColor();
    g_tip_label_hot = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    if (fits) ImGui::SameLine(x + width - ctrl_w);
    ImGui::SetNextItemWidth(ctrl_w);
}

// Call right after a row's control: shows the help text when the label or control is hovered.
static void row_tip(const char* tip) {
    if (tip && (g_tip_label_hot || ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)))
        tooltip(tip);
}

static void combo_row(const char* label, int* v, const char* const* items, int n, const char* tip = nullptr) {
    ImGui::PushID(label);
    row_label(label);
    *v = std::clamp(*v, 0, n - 1);
    if (ImGui::BeginCombo("##c", items[*v])) {
        for (int i = 0; i < n; ++i) {
            if (ImGui::Selectable(items[i], *v == i)) *v = i;
            if (*v == i) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    row_tip(tip);
    ImGui::PopID();
}

static void check_row(const char* label, int* v, const char* tip = nullptr) {
    ImGui::PushID(label);
    row_label(label, ImGui::GetFrameHeight());
    bool b = *v != 0;
    if (ImGui::Checkbox("##k", &b)) *v = b ? 1 : 0;
    row_tip(tip);
    ImGui::PopID();
}

static void slider_row(const char* label, int* v, int lo, int hi, const char* fmt, const char* tip = nullptr) {
    ImGui::PushID(label);
    row_label(label);
    ImGui::SliderInt("##s", v, lo, hi, fmt);
    row_tip(tip);
    ImGui::PopID();
}

// "-  80%  +" stepper like the launchers' volume row.
static void stepper_row(const char* label, int* v, int lo, int hi, int step, const char* tip = nullptr) {
    ImGui::PushID(label);
    row_label(label);
    const float bw = 32 * g_ui, gap = 6 * g_ui;
    const float fw = 150 * g_ui - 2 * bw - 2 * gap;
    bool hot = ImGui::IsItemHovered();
    if (ImGui::Button("-", ImVec2(bw, 0))) *v = std::max(lo, *v - step);
    hot |= ImGui::IsItemHovered();
    ImGui::SameLine(0, gap);
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%d%%", *v);
    const float cx = ImGui::GetCursorPosX();
    ImGui::SetCursorPosX(cx + (fw - ImGui::CalcTextSize(buf).x) * 0.5f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(buf);
    hot |= ImGui::IsItemHovered();
    ImGui::SameLine(0, 0);
    ImGui::SetCursorPosX(cx + fw + gap);
    if (ImGui::Button("+", ImVec2(bw, 0))) *v = std::min(hi, *v + step);
    hot |= ImGui::IsItemHovered();
    if (tip && (g_tip_label_hot || hot)) tooltip(tip);
    ImGui::PopID();
}

static void note(const char* s) {
    ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
    ImGui::TextWrapped("%s", s);
    ImGui::PopStyleColor();
}

static void path_row(const char* label, char* buf, bool is_disc, bool folder, const char* placeholder,
                     const char* tip = nullptr) {
    ImGui::PushID(label);
    ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
    ImGui::TextUnformatted(label);
    ImGui::PopStyleColor();
    bool hot = ImGui::IsItemHovered();
    ImGui::SetNextItemWidth(-ImGui::CalcTextSize("Browse").x - ImGui::GetStyle().FramePadding.x * 2 -
                            ImGui::GetStyle().ItemSpacing.x);
    ImGui::InputTextWithHint("##path", placeholder, buf, kPathCap);
    hot |= ImGui::IsItemHovered();
    if (tip && hot) tooltip(tip);
    ImGui::SameLine();
    if (ImGui::Button("Browse")) {
        if (folder) browse_folder(buf, label);
        else browse_file(buf, label, is_disc);
    }
    if (buf[0]) {
        const bool ok = exists(buf);
        ImGui::TextColored(ok ? kGood : kBad, "%s",
                           ok ? (folder ? "Folder found" : "File found")
                              : (folder ? "Folder missing" : "File missing"));
    }
    ImGui::Spacing();
    ImGui::PopID();
}

static bool panel_begin(const char* id, float w) {
    const bool open = ImGui::BeginChild(id, ImVec2(w, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened);
    g_row_x = ImGui::GetContentRegionAvail().x * 0.48f;
    return open;
}

#include "music.inc"
#include "mod_panel.inc"

static constexpr float kTwoPanelWidth = 660.0f;

template<class Left, class Right>
static void two_panels(Left left, Right right) {
    const float available = ImGui::GetContentRegionAvail().x;
    const bool stacked = available < kTwoPanelWidth * g_ui;
    const float w = stacked ? available : (available - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    panel_begin("left", w);
    left();
    if (stacked) {
        ImGui::Spacing();
        ImGui::PushID("right");
        right();
        ImGui::PopID();
    } else {
        ImGui::EndChild();
        ImGui::SameLine();
        panel_begin("right", w);
        right();
    }
    ImGui::EndChild();
}

static void panel_display(int selected) {
    CommonSettings& c = g_common;
    heading("DISP", "DISPLAY");
    char win[5][32];
    const char* wins[5];
    for (int i = 0; i < 5; ++i) {
        const int w = kWindowW[i];
        const int h = c.aspect == 0 ? w * 3 / 4 : c.aspect == 2 ? w * 9 / 21 : w * 9 / 16;
        std::snprintf(win[i], sizeof(win[i]), "%d x %d", w, h);
        wins[i] = win[i];
    }
    combo_row("Window/Output", &c.window, wins, 5,
              "Sets the window and output size. Fullscreen and borderless scale this picture to fit your screen.");
    combo_row("Renderer", &c.renderer, kRendererNames, 3,
              "Vulkan is recommended. OpenGL and Software are also available.");
    static const char* const kFull[] = {"Off", "Borderless", "Exclusive"};
    combo_row("Fullscreen", &c.fullscreen, kFull, 3,
              "Off opens a window. Borderless fills the desktop. Exclusive requests fullscreen where supported.");
    static const char* const kAsp[] = {"4:3 (Standard)", "16:9 (Widescreen)", "21:9 (Ultrawide)"};
    combo_row("Aspect ratio", &c.aspect, kAsp, 3,
              "Shape of the picture. 16:9 and 21:9 widen the view in games that support widescreen.");
    if (selected == 0) {
        static const char* const distances[] = {"100% (Original)", "125%", "150%", "175%", "200%"};
        combo_row("Camera distance", &c.camera_step, distances, 5,
                  "Single-player chase camera. Try a different distance in Esc > Display during a mission.");
    }
    stepper_row("Field of view", &c.fov, 50, 200, 5,
                "Widens or narrows the 3D projection. 100% matches the original game.");
}

static void panel_pacing() {
    CommonSettings& c = g_common;
    heading("FPS", "FRAME PACING");
    static const char* const kVs[] = {"Off", "On", "Adaptive"};
    combo_row("VSync", &c.vsync, kVs, 3,
              "Syncs frames to your display to prevent tearing. Adaptive only syncs when running at full speed.");
    check_row("Lock to 30 FPS", &c.lock_30fps,
              "On by default. Show 30 frames per second at normal game speed. Turn this off for frame blending or dynamic frame skipping.");
    ImGui::BeginDisabled(c.lock_30fps != 0);
    check_row("Frame interpolation", &c.interp, "Blend subtle motion with up to 50% of the previous frame. Sharp changes use the new frame. The 30 FPS cap disables blending.");
    ImGui::EndDisabled();
    ImGui::BeginDisabled(c.lock_30fps != 0 || c.renderer == 0);
    check_row("Dynamic frame skipping", &c.dynamic_frame_skip,
              "Experimental. During offline combat, Vulkan can reuse an unchanged frame. Threaded OpenGL can skip a late frame when a newer one is queued. Game speed and audio stay unchanged. Turn off if motion looks uneven.");
    ImGui::EndDisabled();
    ImGui::Spacing();
    heading("PIPE", "PIPELINE");
    check_row("Low latency input", &c.lowlat, "Reads the controller as late as possible to reduce input lag.");
    const bool available = c.renderer == 1;
    if (!available) note("Threaded rendering requires OpenGL.");
    ImGui::BeginDisabled(!available);
    check_row("Render thread", &c.render_thread, "Runs OpenGL on a separate CPU thread starting next launch.");
    ImGui::BeginDisabled(!c.render_thread);
    check_row("Present thread", &c.present_thread, "Presents frames on a separate thread. Applies next launch.");
    ImGui::EndDisabled();
    ImGui::EndDisabled();
}

static void panel_resolution() {
    CommonSettings& c = g_common;
    heading("RES", "RESOLUTION");
    if (auto* feature = find_feature("internal-resolution")) {
        feature_controls(*feature);
    } else {
        combo_row("Internal resolution", &c.res, kResNames, 16,
                  "Resolution the 3D scene is drawn at. Higher is sharper but needs a faster GPU.");
        note("All renderers support up to 12x, subject to memory and hardware limits.");
        check_row("Dynamic resolution", &c.dynres,
                  "Lowers the render resolution automatically when the game would otherwise run slowly.");
        if (c.dynres)
            combo_row("Minimum resolution", &c.dynres_min, kResNames, 16,
                      "The lowest resolution dynamic resolution is allowed to drop to.");
    }
    note("Render scale sets 3D detail. Set Window/Output under Display.");
}

static void panel_filtering() {
    CommonSettings& c = g_common;
    heading("IMG", "FILTERING");
    if (auto* feature = find_feature("image-filtering")) {
        feature_controls(*feature);
        if (c.renderer != 1 && feature->enabled)
            note("xBR filtering requires OpenGL. This renderer uses bilinear instead.");
    } else note("Image filtering settings are missing.");
}

static void panel_graphics() {
    CommonSettings& c = g_common;
    heading("GFX", "GEOMETRY");
    if (auto* feature = find_feature("pgxp")) {
        feature_controls(*feature);
    } else {
        check_row("Geometry precision", &c.geometry,
                  "Removes the wobbling polygon vertices of the original hardware (PGXP) for steadier 3D models.");
        check_row("Perspective textures", &c.persp, "Corrects the warped, swimming textures of the original hardware.");
    }
    ImGui::BeginDisabled(c.renderer == 0);
    check_row("Mipmap emulation", &c.mipmap,
              "OpenGL and Vulkan average distant texture details to reduce shimmering. Higher filtering levels cost more GPU time.");
    slider_row("Anisotropic filtering", &c.anisotropy, 1, 16, "%dx",
               "Sharpens textures at shallow angles. Enable mipmap emulation for original textures. HD packs use the GPU limit. 1x disables it.");
    ImGui::EndDisabled();
}

static void panel_effects() {
    CommonSettings& c = g_common;
    heading("FX", "EFFECTS");
    feature_controls("post-processing");
    if (c.renderer != 1) note("FXAA, bloom and custom shaders require OpenGL.");
    ImGui::Spacing();
    heading("CRT", "SCREEN");
    if (auto* feature = find_feature("crt-filter")) {
        feature_controls(*feature);
    } else {
        static const char* const kScr[] = {"Raw", "CRT", "Composite", "Trinitron"};
        combo_row("Screen model", &c.screen, kScr, 4,
                  "Display shader preset. Raw applies nothing; the others imitate those kinds of screen.");
        check_row("Scanlines", &c.scanlines, "Draws CRT-style scanlines over the picture.");
        if (c.scanlines)
            stepper_row("Scanline strength", &c.scan_strength, 0, 100, 5, "How dark the scanlines are.");
    }
}

static void panel_audio() {
    CommonSettings& c = g_common;
    heading("AUD", "AUDIO");
    note("Audio output runs at the PlayStation's native 44100 Hz.");
    check_row("Audio", &c.audio, "Turns all sound on or off.");
    check_row("Audio during fast-forward", &c.ff_audio,
              "Controls accelerated audio output. The game still advances its audio hardware.");
    stepper_row("Volume", &c.volume, 0, 100, 5, "Master volume.");
    if (auto* feature = find_feature("enhanced-audio"))
        feature_controls(*feature);
    else note("Enhanced audio settings are missing.");
}

static int g_invalidate_game = -1;
static std::string g_invalidate_error;

static void panel_system(int selected) {
    CommonSettings& c = g_common;
    heading("SYS", "SYSTEM");
    slider_row("State slot", &c.slot, 1, 12, "%d", "Which of the 12 save-state slots quick save and load use.");
    check_row("Fast boot", &c.fastboot, "Skips the PlayStation boot logo.");
    check_row("HLE BIOS", &c.bioshle, "Uses faster emulated BIOS routines instead of running the real BIOS code.");
    check_row("Skip FMVs", &c.skipfmv, "Automatically skips pre-rendered movies.");
    feature_controls("8mb-ram");
    ImGui::Spacing();
    ImGui::BeginDisabled(g_setup_busy);
    path_row("BIOS image (empty = bundled OpenBIOS)", c.bios, false, false, "OpenBIOS",
             "Pick a retail BIOS image. Leave it empty to use the bundled OpenBIOS.");
    if (ImGui::Button("Use OpenBIOS")) c.bios[0] = 0;
    ImGui::Spacing();
    if (ImGui::Button("Invalidate Build Cache")) {
        g_invalidate_game = selected;
        g_invalidate_error.clear();
    }
    if (ImGui::IsItemHovered())
        tooltip("Delete this title's generated C and overlay caches, then open its Generate & rebuild setup.");
    ImGui::EndDisabled();
}

static void panel_speed() {
    heading("CD", "DISC SPEED");
    feature_controls("cd-speed");
    // Overrides also accept fractions, 1x and unlimited. Keep the integer
    // preference independently editable and never round the active value into it.
    if (g_launch_speed) {
        row_label("Fast forward speed");
        if (g_launch_speed < 0) ImGui::TextColored(kAmber, "Unlimited (this launch)");
        else ImGui::TextColored(kAmber, "%gx (this launch)", g_launch_speed);
    }
    slider_row(g_launch_speed ? "Saved speed" : "Fast forward speed", &g_common.ff_speed, 2, 16, "%dx",
               "Speed while the fast-forward hotkey is held.");
    ImGui::Spacing();
    if (ImGui::CollapsingHeader("Advanced")) {
        feature_controls("fast-loading");
        note("Legacy host pacing. Use CD Speed for regular play.");
        feature_controls("debug-server");
        note("The debug server allows local tools to change game memory. Leave it off for normal play.");
    }
}

static void panel_saves() {
    CommonSettings& c = g_common;
    heading("SAV", "MEMORY CARDS");
    path_row("Memory card folder (shared by all games)", c.memcard_dir, false, true,
             (AcPacks::user_dir(g_root) / "saves").string().c_str(), "Folder holding the memory card files. All games share it.");
    check_row("Card 1", &c.card1, "Inserts memory card 1.");
    check_row("Card 2", &c.card2, "Inserts memory card 2.");
    ImGui::Spacing();
    heading("REW", "REWIND");
    if (auto* feature = find_feature("rewind"))
        feature_controls(*feature);
    else note("Rewind settings are missing.");
}

static std::string last_pressed;
static Uint64 pressed_until;

static void identify_pad(SDL_JoystickID id) {
    for (const auto& pad : g_pads) {
        if (pad.id != id) continue;
        last_pressed = pad.name;
        pressed_until = SDL_GetTicks() + 2500;
        break;
    }
}

static const PadInfo* selected_pad() {
    for (const auto& pad : g_pads) {
        if (g_device_key.empty() ? pad.guid == g_device : pad.key == g_device_key)
            return &pad;
    }
    return nullptr;
}

static void panel_device() {
    CommonSettings& c = g_common;
    heading("PAD", "CONTROL SCHEME");
    note("Choose the input for this launcher, including Link VS.");
    ImGui::Spacing();
    const auto* pad = selected_pad();
    const char* label = g_device == "keyboard" ? "Keyboard" :
                        g_device == "auto" ? "Automatic" :
                        pad ? pad->name.c_str() : "Saved controller disconnected";
    ImGui::PushID("device");
    row_label("Control device", 360.0f * g_ui);
    if (ImGui::BeginCombo("##c", label)) {
        if (ImGui::Selectable("Keyboard", g_device == "keyboard")) {
            g_device = "keyboard";
            g_device_key.clear();
        }
        if (g_device == "keyboard") ImGui::SetItemDefaultFocus();
        if (ImGui::Selectable("Automatic", g_device == "auto")) {
            g_device = "auto";
            g_device_key.clear();
        }
        if (g_device == "auto") ImGui::SetItemDefaultFocus();
        for (const auto& item : g_pads) {
            ImGui::PushID(static_cast<int>(item.id));
            if (ImGui::Selectable(item.name.c_str(), &item == pad)) {
                g_device = item.guid;
                g_device_key = item.key;
            }
            if (&item == pad) ImGui::SetItemDefaultFocus();
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    row_tip("Automatic uses the first pad for Host and the second for Client when two are connected.");
    ImGui::PopID();
    check_row("Target Assist", &c.hard_lock,
              "All games. Press R3 or your mapped mouse button to lock or release a target.");
    ImGui::PushStyleColor(ImGuiCol_Text, kAmber);
    ImGui::TextWrapped("Target Assist disables RetroAchievements for the entire session.");
    ImGui::PopStyleColor();
    check_row("Dual analog buttons", &c.dual,
              "Maps the right stick to buttons so two-stick control works with a digital pad.");
    if (c.dual || g_launch_analog)
        check_row("Proportional sticks", &c.native_analog,
                  "Single-player controls. Stick travel adjusts walking, turning and vertical aim. Boost and menus keep their original behavior.");
    if (c.dual)
        check_row("Duplicate face on shoulders", &c.dual_dup,
                  "Maps controller shoulders to face buttons. Keyboard strafing and pitch stay independent.");
    check_row("Mouse aiming", &c.mouse_aim,
              "Move the mouse during combat to turn and aim vertically. Menus release the pointer.");
    note(c.mouse_aim ? "Keyboard + Mouse is active. Adjust aiming and buttons on that tab."
                     : "Keyboard is active. Enable mouse aiming to use Keyboard + Mouse.");
    slider_row("Stick deadzone", &c.deadzone, 0, 50, "%d%%",
               "How far a stick must move before it registers. Raise it if the stick drifts.");
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
    ImGui::TextUnformatted(g_pads.empty() ? "No controllers detected." : "Detected controllers:");
    for (const auto& p : g_pads) ImGui::BulletText("%s", p.name.c_str());
    ImGui::PopStyleColor();
    if (ImGui::Button("Rescan controllers")) refresh_pads();
    if (SDL_GetTicks() < pressed_until)
        ImGui::TextColored(kGood, "Input detected on %s", last_pressed.c_str());
    else note("Press a controller button to identify the pad.");
}

static void panel_padmap() {
    heading("MAP", "CONTROLLER BUTTONS");
    note("Select a controller button to remap it. Esc cancels and Delete unbinds. Edit fallback keys on the active keyboard tab.");
    ImGui::Spacing();
    if (ImGui::BeginTable("pad_bindings", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Pad input", ImGuiTableColumnFlags_WidthStretch, 1);
        ImGui::TableSetupColumn(g_common.mouse_aim ? "Keyboard + Mouse fallback" : "Keyboard fallback",
                                ImGuiTableColumnFlags_WidthStretch, 1.3f);
        ImGui::TableSetupColumn("Controller", ImGuiTableColumnFlags_WidthStretch, 1);
        ImGui::TableHeadersRow();
        for (int i = 0; i < kKeyCount; ++i) {
            ImGui::PushID(2000 + i);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(kKeys[i].label);
            ImGui::TableSetColumnIndex(1);
            ImGui::TextDisabled("%s", bind_name(g_binds[g_common.mouse_aim][i]));
            ImGui::TableSetColumnIndex(2);
            const bool waiting = g_pad_capture == i;
            if (waiting) ImGui::PushStyleColor(ImGuiCol_Button, kControlHot);
            if (ImGui::Button((std::string(waiting ? "Press a control..." : g_padmap[i].c_str()) + "###binding").c_str(), ImVec2(-FLT_MIN, 0)))
                g_pad_capture = waiting ? -1 : i;
            if (waiting) ImGui::PopStyleColor();
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::Spacing();
    if (ImGui::Button("Reset controller to defaults")) { reset_padmap(); g_pad_capture = -1; }
}

static void keyboard_wizard(int layout) {
    auto& wizard = g_wizard;
    if (ImGui::Button("Keyboard wizard")) {
        g_capture = -1;
        wizard = {};
        wizard.open = true;
        wizard.history[0] = g_binds[layout];
        ImGui::OpenPopup("Keyboard wizard");
    }
    if (!wizard.open) return;
    ImGui::SetNextWindowSize(ImVec2(std::min(620 * g_ui, ImGui::GetIO().DisplaySize.x - 30), 0));
    if (!ImGui::BeginPopupModal("Keyboard wizard", nullptr,
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) return;
    const bool review = wizard.step == kActionCount;
    const auto& draft = wizard.history[wizard.step];
    ImGui::TextColored(kCyan, "%s", layout ? "KEYBOARD + MOUSE" : "KEYBOARD");
    ImGui::SameLine();
    ImGui::TextDisabled("%d / %d", std::min(wizard.step + 1, kActionCount), kActionCount);
    ImGui::ProgressBar(float(wizard.step) / kActionCount, ImVec2(-FLT_MIN, 6 * g_ui), "");
    ImGui::Spacing();
    if (review) {
        ImGui::TextUnformatted("Review your keys");
        if (ImGui::BeginTable("review", 4, ImGuiTableFlags_RowBg)) {
            for (int col = 0; col < 4; ++col)
                ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthStretch, col % 2 ? 1.f : 2.f);
            for (int row = 0; row < kActionCount / 2; ++row) {
                for (int i : {row, row + kActionCount / 2}) {
                    const auto& action = kActions[i];
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(action.label);
                    ImGui::TableNextColumn();
                    ImGui::TextColored(kCyan, "%s", bind_name(draft[action.index]));
                }
            }
            ImGui::EndTable();
        }
        note("Enter applies this layout. Backspace goes back. Esc discards changes.");
    } else {
        const auto& action = kActions[wizard.step];
        ImGui::Text("Press a key for %s", action.label);
        ImGui::TextColored(kCyan, "Current key    %s", bind_name(draft[action.index]));
        note("Occupied keys swap. Tab skips this action. Backspace goes back. Delete clears the key. Esc cancels.");
        if (wizard.unsupported) ImGui::TextColored(kBad, "This key is unavailable in Unity. Try another key.");
    }
    ImGui::Spacing();
    ImGui::BeginDisabled(!wizard.step);
    if (ImGui::Button("Back")) wizard.back();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (review) {
        if (ImGui::Button("Apply layout")) wizard.apply = true;
    } else {
        if (ImGui::Button("Skip")) wizard.next(SDL_SCANCODE_UNKNOWN, true);
        ImGui::SameLine();
        if (ImGui::Button("Clear")) wizard.next(SDL_SCANCODE_UNKNOWN);
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) wizard.cancel = true;
    if (wizard.apply || wizard.cancel) {
        if (wizard.apply && !wizard.cancel) {
            g_binds[layout] = draft;
            g_common.mouse_aim = layout;
        }
        wizard.open = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

static void panel_input(int layout) {
    auto& c = g_common;
    if (g_capture_layout != layout) g_capture = -1;
    g_capture_layout = layout;
    if (ImGui::RadioButton(layout ? "Use keyboard + mouse" : "Use keyboard layout", c.mouse_aim == layout))
        c.mouse_aim = layout;
    ImGui::SameLine();
    keyboard_wizard(layout);
    ImGui::SameLine();
    if (ImGui::Button("Reset this layout")) {
        reset_binds(layout);
        g_capture = -1;
        if (layout) {
            const CommonSettings defaults;
            c.mouse_aim_sensitivity = defaults.mouse_aim_sensitivity;
            c.mouse_left_action = defaults.mouse_left_action;
            c.mouse_right_action = defaults.mouse_right_action;
            c.mouse_middle_action = defaults.mouse_middle_action;
        }
    }
    note("Shared by all games. Select a key to change it. Occupied keys swap. Esc cancels and Delete clears.");
    if (g_capture >= 0 && g_unsupported_key)
        ImGui::TextColored(kBad, "This key is unavailable in Unity. Try another key.");
    if (layout) {
        heading("AIM", "MOUSE");
        slider_row("Mouse aim sensitivity", &c.mouse_aim_sensitivity, 25, 200, "%d%%",
                   "Adjust mouse response. Enable Proportional sticks for variable-speed turning where supported.");
        static const char* const actions[] = {"Disabled", "Move forward", "Move backward", "Turn left", "Turn right", "Change weapon", "Boost", "Fire", "Energy blade", "Strafe left", "Look up", "Strafe right", "Look down", "Target Assist"};
        combo_row("Left mouse button", &c.mouse_left_action, actions, 14);
        combo_row("Right mouse button", &c.mouse_right_action, actions, 14);
        combo_row("Middle mouse button", &c.mouse_middle_action, actions, 14,
                  "Target Assist toggles a target lock only when that feature is enabled.");
    }
    auto key = [&](int i, const char* action) {
        ImGui::PushID(i);
        row_label(action);
        const bool waiting = g_capture == i;
        if (waiting) ImGui::PushStyleColor(ImGuiCol_Button, kControlHot);
        const char* label = waiting ? "Press a key..." : bind_name(g_binds[layout][i]);
        if (ImGui::Button((std::string(label) + "###binding").c_str(), ImVec2(-FLT_MIN, 0))) {
            g_capture = waiting ? -1 : i;
            g_unsupported_key = false;
        }
        if (waiting) ImGui::PopStyleColor();
        ImGui::PopID();
    };
    if (ImGui::BeginTable("key_layout", 2, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_BordersInnerV)) {
        for (int i = 0; i < kActionCount; ++i) {
            if (i == 0 || i == kActionCount / 2) {
                ImGui::TableNextColumn();
                heading(i ? "02" : "01", i ? "ACTIONS" : "MOVEMENT");
            }
            key(kActions[i].index, kActions[i].label);
        }
        ImGui::EndTable();
    }
    if (ImGui::CollapsingHeader("Stick directions"))
        for (int i = 16; i < kKeyCount; ++i) key(i, kKeys[i].label);
}

static std::string hotpad_label(int v) {
    static const char* const kBtn[] = {"Cross", "Circle", "Square", "Triangle", "Select", "Guide", "Start",
                                       "L3", "R3", "L1", "R1", "Up", "Down", "Left", "Right"};
    if (v <= 0) return "None";
    std::string s;
    if (v >= 1000) {
        const uint32_t mask = (uint32_t)(v - 1000);
        for (int b = 0; b < 15; ++b)
            if (mask & (1u << b)) s += (s.empty() ? "" : " + ") + std::string(kBtn[b]);
        return s.empty() ? "None" : s;
    }
    if (v >= 100) {
        const int ax = (v - 100) / 2;
        static const char* const kAx[] = {"Left X", "Left Y", "Right X", "Right Y", "L2", "R2"};
        s = ax >= 0 && ax < 6 ? kAx[ax] : "Axis";
        if (ax == 4 || ax == 5) return "Select + " + s;
        return "Select + " + s + (((v - 100) & 1) ? "+" : "-");
    }
    const int b = v - 1;
    return std::string("Select + ") + (b >= 0 && b < 15 ? kBtn[b] : "Button");
}

static void panel_hotkeys() {
    heading("KEY", "HOTKEYS");
    note("Each action can have a keyboard shortcut and a controller shortcut at the same time. Select a binding, then "
         "press the keys (keyboard) or hold the buttons (controller) before the timer runs out. "
         "Right-click, Delete or X/Square unbinds. Esc cancels.");
    ImGui::Spacing();
    const double now = SDL_GetTicks() / 1000.0;
    const double left = std::max(0.0, kCaptureSecs - (now - g_hot_t0));
    const int secs = (int)left + (left > (int)left ? 1 : 0);
    if (ImGui::BeginTable("hotkeys", 3, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg)) {
        const float w = ImGui::GetContentRegionAvail().x;
        ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Keyboard", ImGuiTableColumnFlags_WidthFixed, std::min(210 * g_ui, w * 0.3f));
        ImGui::TableSetupColumn("Controller", ImGuiTableColumnFlags_WidthFixed, std::min(260 * g_ui, w * 0.36f));
        ImGui::TableHeadersRow();
        for (int i = 0; i < kHotCount; ++i) {
            ImGui::PushID(1000 + i);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
            ImGui::TextUnformatted(kHot[i].label);
            ImGui::PopStyleColor();
            for (int col = 0; col < 2; ++col) {
                ImGui::TableSetColumnIndex(col + 1);
                ImGui::PushID(col);
                const bool waiting = g_hot_capture == i && g_hot_col == col;
                char cap[48];
                std::snprintf(cap, sizeof(cap), col == 0 ? "[ press keys... %d ]" : "[ hold buttons... %d ]", secs);
                const std::string shown = col == 0 ? (g_hot[i].empty() ? "None" : g_hot[i]) : hotpad_label(g_hotpad[i]);
                if (waiting) ImGui::PushStyleColor(ImGuiCol_Button, kControlHot);
                if (ImGui::Button((std::string(waiting ? cap : shown.c_str()) + "###binding").c_str(), ImVec2(-FLT_MIN, 0))) {
                    if (waiting) {
                        g_hot_capture = -1;
                    } else {
                        g_hot_capture = i;
                        g_hot_col = col;
                        g_hot_t0 = now;
                        g_hot_held = g_hot_best = 0;
                        g_hot_axis = 0;
                    }
                }
                if (waiting) ImGui::PopStyleColor();
                if (g_hot_capture < 0) {
                    const bool hover = ImGui::IsItemHovered();
                    if (hover) tooltip("Select to rebind. Right-click, Delete or X/Square to unbind.");
                    const bool clear = ImGui::IsItemFocused() &&
                        (ImGui::IsKeyPressed(ImGuiKey_Delete, false) ||
                         ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, false));
                    if (clear || (hover && ImGui::IsMouseReleased(ImGuiMouseButton_Right))) {
                        if (col == 0) g_hot[i].clear();
                        else g_hotpad[i] = 0;
                    }
                }
                ImGui::PopID();
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::Spacing();
    note("A single controller button or trigger only fires while Select is held; capture two or more "
         "buttons together for a shortcut that works on its own.");
    if (ImGui::Button("Reset hotkeys to defaults")) { reset_hotkeys(); g_hot_capture = -1; }
}

// The same panels are compiled into each Unity game and the multi-game hub.
#ifdef AC1_TITLE_LAUNCHER
static constexpr bool single_title = true;
#else
static constexpr bool single_title = false;
#endif
static bool g_own_launcher = false;
static bool g_rebuild_requested = false;
static bool g_setup_once = false;
static int g_setup_missing = -1;
static int g_launch = -1;

#include "link_vs.inc"
#ifdef AC1_RETROACHIEVEMENTS
#include "ra/client.hpp"
#include "ra/panel.inc"
#endif

static bool needs_first_run(int g);

static bool setup_images_present(const GameState& state) {
    if (state.edit.empty()) return false;
    for (size_t i = 0; i < state.edit.size(); ++i) {
        std::error_code ec;
        const auto& path = state.edit[i];
        if (!path[0] || !fs::is_regular_file(path.data(), ec)) return false;
        const auto absolute = fs::absolute(path.data(), ec);
        if (ec || absolute.string().size() >= path.size()) return false;
        if (i && fs::equivalent(state.edit[0].data(), absolute, ec)) return false;
    }
    return true;
}

static void panel_game(int g) {
    GameState& s = g_state[g];
    heading("DISC", "DISC");
    if (g_setup_missing == g && setup_images_present(s)) g_setup_missing = -1;
    if (g_setup_missing == g) {
        ImGui::TextColored(kAmber, "%s", s.multi()
            ? "Choose both Master of Arena disc images before starting setup."
            : "Choose a readable disc image before starting setup.");
    }
    if (s.multi()) {
        s.boot = std::clamp(s.boot, 1, (int)s.edit.size());
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        ImGui::TextUnformatted("Start with");
        ImGui::PopStyleColor();
        for (int i = 1; i <= (int)s.edit.size(); ++i) {
            char label[32];
            std::snprintf(label, sizeof(label), "Disc %d", i);
            if (i > 1) ImGui::SameLine();
            const bool on = s.boot == i;
            ImGui::PushStyleColor(ImGuiCol_Button, on ? kControlHot : kControl);
            ImGui::PushStyleColor(ImGuiCol_Border, on ? kAmber : kBorder);
            if (ImGui::Button(label, ImVec2(120 * g_ui, 0))) s.boot = i;
            ImGui::PopStyleColor(2);
        }
        ImGui::Spacing();
        for (size_t i = 0; i < s.edit.size(); ++i) {
            char label[64];
            std::snprintf(label, sizeof(label), "Disc %d image", (int)i + 1);
            path_row(label, s.edit[i].data(), true, false, "Select a CUE, BIN, raw ISO or CHD");
        }
        note("Switch discs while playing from the in-game menu (SYSTEM SETUP > Disc).");
    } else if (!s.edit.empty()) {
        if (g == 0) note("Use US v1.0 (SCUS-94182) or v1.1 (SLUS-01323).");
        path_row("Disc image", s.edit[0].data(), true, false, "Select a CUE, BIN, raw ISO or CHD");
    }
    ImGui::Spacing();
#if defined(__linux__) || defined(_WIN32)
    {
        constexpr auto label = "Mission cache";
        constexpr auto combat = "Combat focused##hub_cache";
        constexpr auto quick = "Quick setup##hub_cache";
        constexpr auto load = "Build on load##hub_cache";
        constexpr auto full = "Full setup##hub_cache";
        const auto& style = ImGui::GetStyle();
        const float gap = style.ItemSpacing.x;
        const auto width = [&](const char* title) {
            return std::ceil(ImGui::GetFrameHeight() + style.ItemInnerSpacing.x +
                             ImGui::CalcTextSize(title, nullptr, true).x);
        };
        const float row = width(combat) + width(quick) + width(load) + width(full) + 3 * gap;
        const float available = ImGui::GetContentRegionAvail().x;
        if (available >= ImGui::CalcTextSize(label).x + 16 * g_ui + row)
            row_label(label, row);
        else
            note(label);
        float remaining=ImGui::GetContentRegionAvail().x;
        const auto option=[&](const char* title, int value, bool first=false) {
            const float button=width(title);
            if (!first && remaining >= gap + button) {
                ImGui::SameLine(0, gap);
                remaining-=gap;
            } else if (!first) {
                remaining=ImGui::GetContentRegionAvail().x;
            }
            if (ImGui::RadioButton(title, &g_common.mission_cache, value))
                g_cache_chosen = true;
            remaining-=button;
        };
        option(combat, 3, true);
        option(quick, 0);
        option(load, 2);
        option(full, 1);
        if (g_launch_cache >= 0 && g_common.mission_cache != g_launch_cache &&
            !needs_first_run(g)) {
            ImGui::TextWrapped("This launch still uses %s. Your selection changes the saved mode.",
                               AcTitle::cache_modes[g_launch_cache].label);
        }
        if (g==2) note(g_common.mission_cache == 3 ?
            "Prepare shared combat code from Disc 1 for missions and both Arena discs." :
            g_common.mission_cache == 2 ?
            "Build missing code on combat loads. First visits may take several minutes." :
            g_common.mission_cache == 1 ?
            "Prepare all mapped Master of Arena modules from Disc 1 for both discs." :
            "Read map data ahead and reuse existing modules on both discs.");
        else if (g==1) note(g_common.mission_cache == 3 ?
            "Prepare the common A.C. Test, mission and Arena code during setup." :
            g_common.mission_cache == 2 ?
            "Build missing code on combat loads. First visits may take several minutes." :
            g_common.mission_cache == 1 ?
            "Prepare all mapped Project Phantasma combat modules during setup." :
            "Read map data ahead and reuse existing modules. Skip the setup build.");
        else note(g_common.mission_cache == 3 ?
            "Prepare common combat code at setup. US 1.0 covers missions. US 1.1 covers the pilot test." :
            g_common.mission_cache == 2 ?
            "Build missing code at load time for US 1.0 missions or the US 1.1 pilot test." :
            g_common.mission_cache == 1 ?
            "Build the pilot test at setup for either US disc, plus all US 1.0 missions." :
            "Reuse cached code without waiting for builds. US 1.1 covers the pilot test only.");
    }
#endif
    if (g == 0) undub_disc_status();
    if (g_undub[g]) note("For live Undub, select an original US disc and import Xdelta under System > General & Undub. Already patched images work with Undub off.");
    // Keep Local Mods in the same place when the title is already open.
    constexpr auto open_title = "Open this game's own launcher";
    const float button_width = std::min(ImGui::GetContentRegionAvail().x,
        ImGui::CalcTextSize(open_title).x + 2 * ImGui::GetStyle().FramePadding.x);
    if (ImGui::Button(single_title ? "Disc & memory card tools" : open_title,
                      ImVec2(button_width, 0)) && undub_ready(g)) {
        g_launch = g;
        g_own_launcher = true;
    }
    if (single_title && ImGui::IsItemHovered())
        tooltip("Open disc verification, setup and memory card settings.");
}

static void sync_selected_game_sidecars(int g, bool update) {
    const fs::path selected_dir = config_dir(g);
    const char* names[] = {"settings.toml", "keybinds.ini", "input.ini"};
    for (const char* name : names) {
        std::error_code ec;
        if (!update && fs::exists(g_exe_dir / name, ec)) continue;
        const fs::path source = selected_dir / name;
        if (!fs::exists(source, ec) || ec) continue;
#ifdef _WIN32
        // Wine on ntfs3 can block in CopyFile when overwriting these files.
        // Read the small sidecar completely before opening the destination.
        std::ifstream input(source, std::ios::binary);
        if (!input) continue;
        const std::string data((std::istreambuf_iterator<char>(input)), {});
        if (input.bad() || data.empty()) continue;
        std::ofstream output(g_exe_dir / name, std::ios::binary | std::ios::trunc);
        output.write(data.data(), data.size());
#else
        fs::copy_file(source, g_exe_dir / name,
                      fs::copy_options::overwrite_existing, ec);
#endif
    }
}

static bool needs_first_run(int g) {
    std::error_code ec;
    if (!fs::is_regular_file(g_exe_dir / "setup-files.json", ec)) return false;
    auto game = g_exe_dir / "build-release" / kGames[g].exe;
#ifdef _WIN32
    game += ".exe";
#endif
    return !fs::is_regular_file(game, ec);
}

// A fixed slot keeps the tabs and action buttons stationary when the compiler
// reports a new path. Only draw a completion percentage supplied by the worker.
static void setup_progress(const AcTitleSetup& job) {
    const auto p = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const float height = ImGui::GetTextLineHeight();
    auto* draw = ImGui::GetWindowDrawList();
    const bool failed = job.error && job.error[0];
    const char* text = failed ? job.error : job.status && job.status[0] ? job.status : "Preparing game files...";
    const auto color = failed ? kBad : kAmber;
    const char* mode = AcTitle::cache_modes[g_common.mission_cache].label;
    char heading[112];
    std::snprintf(heading, sizeof(heading), "%s   /   %s", failed ? "SETUP PAUSED" : "GENERATE & REBUILD", mode);
    draw->AddText(p, u32(color), heading);
    const float line = p.y + height + 4 * g_ui;
    const ImVec2 start(p.x, line), end(p.x + width, line + height);
    ImGui::RenderTextEllipsis(draw, start, end, end.x, end.x, text, text + std::strlen(text), nullptr);
    const float y = end.y + 6 * g_ui;
    if (!failed) {
        const float h = 5 * g_ui;
        draw->AddRectFilled({p.x, y}, {end.x, y + h}, u32(kBorder));
        if (job.fraction >= 0) {
            const float value = std::min(1.f, job.fraction);
            draw->AddRectFilled({p.x, y}, {p.x + width * value, y + h}, u32(kCyan));
            char percent[16];
            std::snprintf(percent, sizeof(percent), "%.0f%%", 100.f * value);
            draw->AddText({end.x - ImGui::CalcTextSize(percent).x, p.y}, u32(kCyan), percent);
        } else {
            const float x = float(0.4 + 0.4 * std::sin(3.0 * ImGui::GetTime()));
            draw->AddRectFilled({p.x + width * x, y}, {p.x + width * (x + .2f), y + h}, u32(kCyan));
        }
    }
    ImGui::Dummy({width, 55 * g_ui});
    if (ImGui::IsItemHovered()) tooltip(text);
}

// Use the title column for the actual selection rather than offering games
// this executable cannot launch. All readouts come from the existing controls.
static void title_summary(int game, bool setup) {
    // Keep the title row in view on short desktops. Drop whole readouts
    // when the space below it runs out, starting with the video summary.
    const float line = ImGui::GetTextLineHeightWithSpacing();
    const float gap = ImGui::GetStyle().ItemSpacing.y;
    if (ImGui::GetContentRegionAvail().y < 3 * gap + 1 + 2 * line) return;
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    ImGui::TextColored(kMuted, "INSTALLATION");
    ImGui::TextColored(setup ? kAmber : kGood, "%s",
                       g_setup_busy ? "Setup in progress" : setup ? "Setup required" : "Game built");

    const auto& state = g_state[game];
    if (ImGui::GetContentRegionAvail().y < gap + (state.multi() ? 3 : 2) * line) return;
    ImGui::Spacing();
    ImGui::TextColored(kMuted, "START DISC");
    if (state.multi())
        ImGui::Text("Disc %d of %d", state.boot, int(state.edit.size()));
    const int slot = state.boot - 1;
    const char* path = slot >= 0 && slot < int(state.edit.size()) ? state.edit[slot].data() : "";
    if (*path) {
        const char* name = path;
        for (const char* c = path; *c; ++c)
            if (*c == '/' || *c == '\\') name = c + 1;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        const ImVec2 extent(p.x + width, p.y + ImGui::GetTextLineHeight());
        ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), p, extent, extent.x, extent.x,
                                  name, name + std::strlen(name), nullptr);
        ImGui::Dummy(ImVec2(width, extent.y - p.y));
        if (ImGui::IsItemHovered()) tooltip(path);
    } else note("Choose a disc in Game.");

    const ImVec2 available = ImGui::GetContentRegionAvail();
    if (available.y < gap + 4 * line) return;
    const char* resolution = kResNames[g_common.res];
    if (auto* feature = find_feature("internal-resolution")) {
        if (!feature->enabled) resolution = "Native";
        else if (auto* option = feature->option("resolution")) {
            for (const auto& choice : option->choices)
                if (choice.value == option->value) resolution = choice.label.c_str();
        }
    }
    const float height = ImGui::CalcTextSize(resolution, nullptr, false, available.x).y;
    if (available.y < 2 * gap + 3 * line + height) return;
    ImGui::Spacing();
    ImGui::TextColored(kMuted, "VIDEO SETTINGS");
    ImGui::TextUnformatted(kRendererNames[g_common.renderer]);
    ImGui::TextWrapped("%s", resolution);
    ImGui::TextUnformatted(g_common.lock_30fps ? "30 FPS lock on" : "30 FPS lock off");
}

static bool remove_build_cache_path(const fs::path& path, std::string& error) {
    std::error_code ec;
    fs::remove_all(path, ec);
    if (!ec) return true;
    error = "Could not remove " + path.string() + ": " + ec.message();
    return false;
}

static bool invalidate_build_cache(int g, std::string& error) {
    static const char* const build_env[] = {
        "AC1_BUILD_DIR", "ACPP_BUILD_DIR", "ACMOA_BUILD_DIR"
    };
    fs::path build_dir;
    if (const char* custom = std::getenv(build_env[g]); custom && *custom) {
        build_dir = custom;
        if (build_dir.is_relative()) build_dir = g_root / build_dir;
    } else {
        std::error_code ec;
        const bool packaged = fs::is_regular_file(g_exe_dir / "setup-files.json", ec);
        build_dir = packaged ? g_root / "build-release" : g_exe_dir;
    }
    fs::path overlay_root = build_dir / "cache";
    if (const char* configured = std::getenv("PSX_OVERLAY_CACHE_DIR");
        configured && *configured) {
        overlay_root = configured;
        if (overlay_root.is_relative()) overlay_root = g_root / overlay_root;
    }
    if (!remove_build_cache_path(g_root / kGames[g].config_rel / "generated", error) ||
        !remove_build_cache_path(overlay_root / kGames[g].overlay_id, error))
        return false;

    std::error_code ec;
    fs::remove(g_root / ".psxrecomp_last_generate", ec);
    if (ec) {
        error = "Could not clear the generate marker: " + ec.message();
        return false;
    }
    return true;
}

static void draw_invalidate_build_modal() {
    if (g_invalidate_game < 0) return;
    const int game = g_invalidate_game;
    ImGui::OpenPopup("Invalidate Build Cache?");
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("Invalidate Build Cache?", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize))
        return;
    ImGui::TextWrapped(
        "This deletes generated game C and compiled overlay caches for %s, "
        "then opens that title's Generate & rebuild setup.", kGames[game].title);
    ImGui::Spacing();
    ImGui::TextColored(kMuted,
                       "Disc images, saves, settings and the portable compiler are preserved.");
    if (!g_invalidate_error.empty()) {
        ImGui::Spacing();
        ImGui::TextColored(kBad, "%s", g_invalidate_error.c_str());
    }
    ImGui::Spacing();
    if (ImGui::Button("Invalidate & rebuild")) {
        std::string error;
        if (invalidate_build_cache(game, error)) {
            g_invalidate_game = -1;
            g_launch = game;
            g_own_launcher = true;
            g_rebuild_requested = true;
            ImGui::CloseCurrentPopup();
        } else {
            g_invalidate_error = error;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
        g_invalidate_game = -1;
        g_invalidate_error.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// Draw both symbols at the UI scale without relying on icon fonts.
static void launch_icon(ImDrawList* draw, ImVec2 c, bool setup) {
    const ImU32 ink = ImGui::GetColorU32(ImGuiCol_Text);
    const float r = 10.0f * g_ui;
    if (!setup) {
        draw->AddTriangleFilled({c.x - .65f*r, c.y - r}, {c.x + r, c.y},
                                {c.x - .65f*r, c.y + r}, ink);
        return;
    }
    draw->AddCircle(c, .54f*r, ink, 24, .46f*r);
    for (int i = 0; i < 8; ++i) {
        const float angle = i * .78539816f;
        const float x = r * std::cos(angle), y = r * std::sin(angle);
        draw->AddLine({c.x + .64f*x, c.y + .64f*y}, {c.x + x, c.y + y}, ink, .34f*r);
    }
}

// One-use markers carry only the selected title. A child never accepts an
// executable path from its caller and Play cannot inherit a return request.
static bool set_launch_marker(const char* name, const char* value) {
#ifdef _WIN32
    return _putenv_s(name, value ? value : "") == 0;
#else
    return (value ? setenv(name, value, 1) : unsetenv(name)) == 0;
#endif
}

static std::string take_launch_marker(const char* name) {
    const auto* value = std::getenv(name);
    if (!value) return {};
    std::string id = value;
    set_launch_marker(name, nullptr);
    return id;
}

static bool start_sibling(const char* name, std::vector<std::string> args) {
    auto exe = AcPacks::user_dir(g_exe_dir) / name;
#ifdef _WIN32
    exe += ".exe";
#endif
    const std::string e = exe.u8string();
    args.insert(args.begin(), e);
    std::vector<char*> child;
    for (auto& arg : args) child.push_back(arg.data());
    child.push_back(nullptr);
#ifdef _WIN32
    // SDL quotes each Windows argument, including paths with spaces.
    SDL_Process* process = SDL_CreateProcess(child.data(), false);
    if (!process) return false;
    SDL_DestroyProcess(process);
    return true;
#else
    execv(e.c_str(), child.data());
    return false;
#endif
}

static bool launch_game(int g, bool own_launcher, bool update) {
    const bool open_title = own_launcher && !single_title && !g_rebuild_requested;
    if (update || !open_title) sync_selected_game_sidecars(g, update);
    // Only the selected single-player child inherits this setting.
    const auto& profile = AcCheats::profiles[g];
    const unsigned mask = (g_cheats[g] & AcCheats::Enabled) ? g_cheats[g] & profile.allowed : 0;
    const auto music = std::to_string(g) + "|" + hub_ini().u8string();
    const auto undub = g_undub[g] ? undub_dir().u8string() : std::string();
    const auto camera = std::to_string(g == 0 ? g_common.camera_step : 0);
    const bool analog = g_common.dual && g_common.native_analog;
    const bool hard_lock = g_common.hard_lock != 0;
    const auto pack = game_pack_folder(g);
    const auto soundtrack = (pack / "music").u8string();
    const auto choice = std::string(profile.serial) + ":" + std::to_string(mask);
    // An external launcher can already have supplied these settings. Avoid
    // seeding stale defaults when the hub is opening an editable title UI.
    const auto set_default = [open_title](const char* name, const char* value) {
        if (open_title || std::getenv(name)) return true;
#ifdef _WIN32
        return _putenv_s(name, value) == 0;
#else
        return setenv(name, value, 0) == 0;
#endif
    };
    const auto* mode = AcTitle::cache_modes[g_common.mission_cache].value;
    // A deliberate choice before Set Up wins for this build. Otherwise
    // preserve the caller's environment, including ordinary Play and tools.
    if (g_setup_once && g_cache_chosen && !set_launch_marker("AC1_MISSION_CACHE", mode)) return false;
    if (!set_default("AC1_MISSION_CACHE", mode) ||
        !set_default("AC1_LOCK_30FPS", g_common.lock_30fps ? "1" : "0") ||
        !set_default("AC1_CAMERA_STEP", camera.c_str()) ||
        !set_default("AC1_NATIVE_ANALOG", analog ? "1" : "0") ||
        !set_default("AC1_HARD_LOCK", hard_lock ? "1" : "0") ||
        !set_default("AC1_MUSIC_DIR", soundtrack.c_str()) ||
        !set_default("AC1_MUSIC", music.c_str()) ||
        !set_default("AC1_UNDUB", undub.c_str()) ||
        !set_default("AC1_CHEATS", choice.c_str())) return false;
    const fs::path game_config = config_dir(g) / "game.toml";
    const std::string game_arg = game_config.string();
    GameState& state = g_state[g];
    const int selected = state.edit.empty()
        ? 0 : std::clamp(state.boot, 1, (int)state.edit.size()) - 1;
    const std::string disc_arg = selected < (int)state.edit.size()
        ? std::string(state.edit[(size_t)selected].data()) : std::string();
    // The runtime settings parser accepts only 1x through 5x. Higher
    // requests use its process-local override, respecting an explicit one.
    if (g_common.ff_speed > 5 &&
        !set_default("PSX_FAST_FORWARD_SPEED", std::to_string(g_common.ff_speed).c_str())) return false;
    // Keep project discovery and relative output inside the selected package.
    std::error_code ec;
    if (fs::is_regular_file(g_exe_dir / "setup-files.json", ec)) {
        fs::current_path(g_exe_dir, ec);
        if (ec) return false;
    }
    // Generated players also have an older, separately seeded profile.
    // An unchanged direct start there should keep using that profile.
    if (!own_launcher && (update || !g_product_profile) &&
        fs::is_regular_file(g_exe_dir / "settings.toml", ec) &&
        !set_default("AC1_ACTIVE_PROFILE", "1")) return false;
    // Explicit tools and rebuilds must not open the same title UI again.
    if (own_launcher && (single_title || g_rebuild_requested) &&
        !set_default("AC1_DISC_TOOLS", "1")) return false;

    // The yellow Set Up action alone requests automatic generation. Opening
    // a game's launcher or its disc tools must always leave the user in control.
    if (g_setup_once && !own_launcher && !disc_arg.empty() && needs_first_run(g)) {
        if (!set_launch_marker("AC1_SETUP_ONCE", kGames[g].id)) return false;
    }
    if ((open_title || (g_setup_once && (!single_title || g_back_to_hub))) &&
        !set_launch_marker("AC1_RETURN_TO_HUB", kGames[g].id)) return false;
    return start_sibling(kGames[g].exe, g_title_launch.child(own_launcher, game_arg, disc_arg));
}

static void apply_style(bool light) {
    set_palette(light);
    ImGuiStyle& st = ImGui::GetStyle();
    st = ImGuiStyle();
    if (light) ImGui::StyleColorsLight(&st);
    st.WindowRounding = st.ChildRounding = st.FrameRounding = st.GrabRounding = 0;
    st.PopupRounding = st.TabRounding = st.ScrollbarRounding = 0;
    st.FrameBorderSize = 1;
    st.ChildBorderSize = 1;
    st.PopupBorderSize = 1;
    st.WindowPadding = ImVec2(24, 24);
    st.FramePadding = ImVec2(16, 8);
    st.ItemSpacing = ImVec2(16, 8);
    st.ItemInnerSpacing = ImVec2(10, 6);
    st.ScrollbarSize = 12;
    st.GrabMinSize = 14;
    st.TabBarBorderSize = 1;
    st.ButtonTextAlign = ImVec2(0.5f, 0.5f);
    st.SelectableTextAlign = ImVec2(0.06f, 0.5f);
    st.ScaleAllSizes(g_ui);
    ImVec4* col = st.Colors;
    col[ImGuiCol_Text] = kText;
    col[ImGuiCol_TextDisabled] = kMuted;
    col[ImGuiCol_WindowBg] = ImVec4(0, 0, 0, 0);
    col[ImGuiCol_ChildBg] = kPanel;
    col[ImGuiCol_PopupBg] = kPanel;
    col[ImGuiCol_Border] = kBorder;
    col[ImGuiCol_FrameBg] = kControl;
    col[ImGuiCol_FrameBgHovered] = kControlHot;
    col[ImGuiCol_FrameBgActive] = kControlHot;
    col[ImGuiCol_Button] = kControl;
    col[ImGuiCol_ButtonHovered] = kControlHot;
    col[ImGuiCol_ButtonActive] = light ? rgb(0xFFC563) : kAmberDim;
    col[ImGuiCol_Header] = kPanelHot;
    col[ImGuiCol_HeaderHovered] = kControlHot;
    col[ImGuiCol_HeaderActive] = kControlHot;
    col[ImGuiCol_CheckMark] = kAmber;
    col[ImGuiCol_SliderGrab] = kAmber;
    col[ImGuiCol_SliderGrabActive] = kAmberDim;
    col[ImGuiCol_Separator] = kBorder;
    col[ImGuiCol_Tab] = kControl;
    col[ImGuiCol_TabHovered] = kControlHot;
    col[ImGuiCol_TabSelected] = kControlHot;
    col[ImGuiCol_TabSelectedOverline] = kAmber;
    col[ImGuiCol_TabDimmed] = kControl;
    col[ImGuiCol_TabDimmedSelected] = kControlHot;
    col[ImGuiCol_ScrollbarBg] = kBg;
    col[ImGuiCol_ScrollbarGrab] = kBorder;
    col[ImGuiCol_NavCursor] = kAmber;
}

static GLuint load_texture(const fs::path& p, int* w_out, int* h_out) {
    int w = 0, h = 0, n = 0;
    unsigned char* px = stbi_load(p.string().c_str(), &w, &h, &n, 4);
    if (!px) return 0;
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    stbi_image_free(px);
    *w_out = w;
    *h_out = h;
    return tex;
}

static void set_window_icon(SDL_Window* win) {
    const std::string path = (g_exe_dir / "assets/ac1.png").string();
    int w = 0, h = 0, n = 0;
    unsigned char* px = stbi_load(path.c_str(), &w, &h, &n, 4);
    if (!px) return;
    if (SDL_Surface* s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, px, w * 4)) {
        SDL_SetWindowIcon(win, s);
        SDL_DestroySurface(s);
    }
    stbi_image_free(px);
}

static void load_launcher_settings() {
    std::error_code ec;
    for (const auto& dir : {AcPacks::user_dir(g_exe_dir) / "mods/installed",
                            AcPacks::user_dir(g_exe_dir) / "saves", g_exe_dir / "undub"}) {
        fs::create_directories(dir, ec);
        if (ec) std::fprintf(stderr, "Could not create %s: %s\n", dir.u8string().c_str(), ec.message().c_str());
    }
    ensure_music_guides();
    g_root = find_root();
    for (const auto* serial : {"SCUS-94182", "SLUS-01323", "SLUS-00670", "SLUS-01030"}) {
        const auto pack = AcPacks::media(g_exe_dir) / AcPacks::name(serial);
        for (const auto* subdir : {"dump/fmv", "dump/textures", "dump/music"}) {
            std::error_code ec;
            fs::create_directories(pack / subdir, ec);
            if (ec) std::fprintf(stderr, "Could not create %s: %s\n",
                                 (pack / subdir).u8string().c_str(), ec.message().c_str());
        }
    }
    for (int g = 0; g < kGameCount; ++g) {
        GameState& s = g_state[g];
        s.default_roster = read_roster(g);
        const size_t n = std::max<size_t>(1, s.default_roster.size());
        s.edit.resize(n);
        for (size_t i = 0; i < n; ++i) {
            s.edit[i].fill(0);
            if (i < s.default_roster.size()) set_buf(s.edit[i].data(), s.default_roster[i]);
        }
    }
    set_buf(g_common.memcard_dir, (AcPacks::user_dir(g_root) / "saves").string());
    init_fields();
    reset_binds(0);
    reset_binds(1);
    reset_padmap();
    reset_hotkeys();
    load_hub();
    last_hub_state = hub_state();
    load_mod_features();
}

// Run-specific overrides should be visible without making them permanent
// preferences when the user saves an unrelated change.
static void show_title_options(int selected) {
    const auto renderer = g_title_launch.option("--renderer");
    if (renderer == "software") g_common.renderer = 0;
    else if (renderer == "opengl") g_common.renderer = 1;
    else if (renderer == "vulkan") g_common.renderer = 2;
    if (const char* cap = std::getenv("AC1_LOCK_30FPS")) {
        if (!std::strcmp(cap, "0")) g_common.lock_30fps = 0;
        if (!std::strcmp(cap, "1")) g_common.lock_30fps = 1;
    }
    if (const char* speed = std::getenv("PSX_FAST_FORWARD_SPEED")) {
        // A valid override produces the same result for any saved preference.
        const double value = psx_fast_forward_target(1.0, speed);
        if (value == psx_fast_forward_target(5.0, speed)) g_launch_speed = value;
    }
    if (const char* lock = std::getenv("AC1_HARD_LOCK"); lock && *lock)
        g_common.hard_lock = !std::strcmp(lock, "1");
    if (const char* analog = std::getenv("AC1_NATIVE_ANALOG")) {
        g_launch_analog = !std::strcmp(analog, "1");
        g_common.native_analog = g_launch_analog;
    }
    if (const char* step = std::getenv("AC1_CAMERA_STEP"); selected == 0 && step)
        g_common.camera_step = *step >= '0' && *step <= '4' && !step[1] ? *step - '0' : 0;
    if (const char* low = std::getenv("PSX_LOW_LATENCY_INPUT")) g_common.lowlat = std::atoi(low) != 0;
    if (const char* sync = std::getenv("PSX_VSYNC")) {
        const int interval = std::atoi(sync);
        if (interval >= -1 && interval <= 1) g_common.vsync = interval == -1 ? 2 : interval;
    }
    if (const char* cheats = std::getenv("AC1_CHEATS")) {
        const auto* id = AcCheats::profiles[selected].serial;
        AcCheats::Session request;
        request.start(id, id, cheats, false);
        g_cheats[selected] = request.flags ? request.flags | AcCheats::Enabled : 0;
    }
    const auto bios = g_title_launch.option("--bios");
    const auto cards = g_title_launch.option("--memcard-dir");
    if (!bios.empty()) set_buf(g_common.bios, bios);
    if (!cards.empty()) set_buf(g_common.memcard_dir, cards);
    if (!g_title_launch.disc.empty()) {
        std::error_code ec;
        auto& game = g_state[selected];
        int slot = std::clamp(game.boot, 1, (int)game.edit.size()) - 1;
        for (size_t j = 0; j < game.edit.size(); ++j)
            if (fs::equivalent(g_title_launch.disc, game.edit[j].data(), ec)) slot = (int)j;
        game.boot = slot + 1;
        set_buf(game.edit[slot].data(), g_title_launch.disc);
    }
}

// RecompLauncher owns updates and the process lifetime. Run the packaged
// adapter directly without initializing a window or using a command shell.
static int managed_main(int argc, char** argv) {
#ifdef _WIN32
    const char* python = "overlay_toolchain/python/python.exe";
#else
    const char* python = "overlay_toolchain/python/bin/python3";
#endif
    const std::string interpreter = (g_exe_dir / python).u8string();
    const std::string adapter = (g_exe_dir / "scripts/recomplauncher.py").u8string();
    std::vector<const char*> args{interpreter.c_str(), "-I", "-B", "-u", adapter.c_str()};
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
    args.push_back(nullptr);
    SDL_Process* child = SDL_CreateProcess(args.data(), false);
    if (!child) {
        std::fprintf(stderr, "Cannot start setup adapter: %s\n", SDL_GetError());
        return 1;
    }
    int result = 1;
    const bool waited = SDL_WaitProcess(child, true, &result);
    SDL_DestroyProcess(child);
    return waited ? result : 1;
}

// One window and one set of panels for the hub, a standalone title and
// generation. The setup host supplies a poller instead of opening a dashboard.
static int run_launcher(int argc, char** argv, int selected, AcTitleSetup* job);

#ifdef AC1_TITLE_LAUNCHER
static fs::path title_bin;
static int setup_game = -1;

// An outside profile may have no launcher.ini at all. Use the runtime's
// own parser and only overlay fields that the caller actually specified.
static void load_player_preferences(const PSXRecompV4::UserSettings& us) {
    auto& c = g_common;
    if (us.has_renderer) c.renderer = std::clamp(us.renderer, 0, 2);
    if (us.has_window_width) {
        for (int i = 0; i < (int)std::size(kWindowW); ++i)
            if (us.window_width == kWindowW[i]) c.window = i;
    }
    if (us.has_fullscreen) c.fullscreen = std::clamp(us.fullscreen, 0, 2);
    if (us.has_aspect_ratio) {
        if (us.aspect_num == 4 && us.aspect_den == 3) c.aspect = 0;
        if (us.aspect_num == 16 && us.aspect_den == 9) c.aspect = 1;
        if (us.aspect_num == 21 && us.aspect_den == 9) c.aspect = 2;
    }
    if (us.has_vsync) c.vsync = us.vsync == -1 ? 2 : std::clamp(us.vsync, 0, 2);
    if (us.has_frame_interpolation) c.interp = us.frame_interpolation;
    if (us.has_dynamic_frame_skip) c.dynamic_frame_skip = us.dynamic_frame_skip;
    if (us.has_low_latency_input) c.lowlat = us.low_latency_input;
    if (us.has_volume) c.volume = std::clamp(us.volume, 0, 100);
    if (us.has_fast_forward_audio) c.ff_audio = us.fast_forward_audio;
    if (us.has_fast_boot) c.fastboot = us.fast_boot;
    if (us.has_auto_skip_fmv) c.skipfmv = us.auto_skip_fmv;
    if (us.has_bios_hle) c.bioshle = us.bios_hle;
    if (us.has_bios_path) set_buf(c.bios, us.bios_path.string());
    if (us.has_memcard_dir) set_buf(c.memcard_dir, us.memcard_dir.string());
    if (us.has_memcard1_enabled) c.card1 = us.memcard1_enabled;
    if (us.has_memcard2_enabled) c.card2 = us.memcard2_enabled;
    if (us.has_hard_lock) c.hard_lock = us.hard_lock;
    if (us.has_dual_analog_buttons) c.dual = us.dual_analog_buttons;
    if (us.has_dual_analog_duplicate_face) c.dual_dup = us.dual_analog_duplicate_face;
}

// Validate the actual setup input before considering a remembered image
// or the runtime's normalized mount path (a BIN can have a companion CUE).
extern "C" const char* ac_title_setup_image() {
    return g_setup_once ? g_title_launch.disc.c_str() : nullptr;
}

// Consume once even on failure. Null means manual, empty means invalid.
extern "C" const char* ac_title_take_setup_request(const char* initial, const char* selected) {
    if (!g_setup_once) return nullptr;
    g_setup_once = false;
    if (!g_title_launch.matches_setup_disc(initial, selected)) return "";
    const char* mode = std::getenv("AC1_MISSION_CACHE");
    return AcTitle::cache_modes[mode ? AcTitle::cache_mode(mode) : 3].label;
}

int ac_title_launcher(int argc, char** argv, const char* game_config, const fs::path& bin) {
    const auto setup = take_launch_marker("AC1_SETUP_ONCE");
    // Bind identity to the compiled target, even for renamed executables.
    const auto config = fs::path(game_config);
    int selected = 0;
    while (selected < kGameCount && config.parent_path() != kGames[selected].config_rel) ++selected;
    if (selected == kGameCount) return -1;
    title_bin = bin;
    const char* force = std::getenv(selected == 0 ? "AC1_FORCE_SETUP" :
                                    selected == 1 ? "ACPP_FORCE_SETUP" : "ACMOA_FORCE_SETUP");
    if (force && *force && *force != '0') return -1;
    if (!g_title_launch.parse(argc, argv, AcPacks::project(bin) / config)) {
        // Only a hub-style --no-launcher invocation with a named disc can
        // request the first-run worker. Managed launches have their own setup.
        g_setup_once = setup == kGames[selected].id && argc > 1 &&
                       !std::strcmp(argv[1], "--no-launcher") &&
                       !g_title_launch.disc.empty() && !std::getenv("RECOMPLAUNCHER") &&
                       !std::getenv("RECOMPLAUNCHER_DATA");
        if (g_setup_once) setup_game = selected;
        return -1;
    }
    if (g_title_launch.disc.size() >= kPathCap) return -1;
    return run_launcher(argc, argv, selected, nullptr);
}

extern "C" void ac_title_run_setup(AcTitleSetup* job) {
    if (setup_game < 0 || !job || !job->poll) return;
    const int game = setup_game;
    setup_game = -1;
    run_launcher(0, nullptr, game, job);
}
#else
int main(int argc, char** argv) {
    take_launch_marker("AC1_SETUP_ONCE");  // An inherited request cannot turn Play into setup.
    return run_launcher(argc, argv, 0, nullptr);
}
#endif

static int run_launcher(int argc, char** argv, int selected, AcTitleSetup* job) {
#ifdef AC1_TITLE_LAUNCHER
    std::error_code profile_error;
    g_product_profile = title_bin.filename() == "build-release" &&
                        fs::is_regular_file(title_bin / "settings.toml", profile_error);
    const auto settings = PSXRecompV4::load_user_settings(title_bin / "settings.toml");
    if (!job && !g_title_launch.explicit_launcher && settings.has_skip_launcher && settings.skip_launcher)
        return -1;
#endif
    const char* base = SDL_GetBasePath();
    g_exe_dir = base ? fs::path(base) : fs::current_path();
    if (g_exe_dir.filename().empty()) g_exe_dir = g_exe_dir.parent_path();
    g_exe_dir = AcPacks::project(g_exe_dir);
#ifdef __linux__
    if (g_exe_dir.filename() == "runtime") ac_linux_toolchain(g_exe_dir);
#endif
    g_back_to_hub = single_title &&
        take_launch_marker("AC1_RETURN_TO_HUB") == kGames[selected].id;
    bool returned = false;
    if (!single_title && argc == 1) {
        auto previous = take_launch_marker("AC1_HUB_SELECTED");
        // Both Unity players supply these two values on Return to launcher.
        // A direct hub invocation should ignore an unrelated AC1_TITLE.
        if (!take_launch_marker("AC1_RETURN_FILE").empty()) {
            auto played = take_launch_marker("AC1_TITLE");
            if (previous.empty()) previous = played;
        }
        for (int game = 0; game < kGameCount; ++game) {
            if (previous != kGames[game].id) continue;
            selected = game;
            returned = true;
            break;
        }
    }
    const char* managed = std::getenv("RECOMPLAUNCHER_DATA");
    const bool local_editor = !single_title && argc == 3 && !std::strcmp(argv[1], "--edit-local-mods");
    if (!single_title && managed && *managed && !local_editor) return managed_main(argc, argv);
    if (local_editor) {
        while (selected < kGameCount && std::strcmp(kGames[selected].id, argv[2])) ++selected;
        if (selected == kGameCount) return 1;
        g_root = managed && *managed ? fs::u8path(managed) : AcPacks::user_dir(g_exe_dir);
        if (!g_root.is_absolute()) return 1;
    } else {
        load_launcher_settings();
#ifdef AC1_TITLE_LAUNCHER
        const auto title = PSXRecompV4::load_user_settings(settings_path(selected));
        load_player_preferences(title);
        load_player_preferences(settings);
        // A shared profile may have another game's disc. Accept its path
        // only if it matches this roster. A stored disc index wins over a path.
        auto& game = g_state[selected];
        const auto& disc = title.has_disc_index || title.has_disc_path ? title : settings;
        if (disc.has_disc_index && disc.disc_index > 0 && disc.disc_index <= (int)game.edit.size())
            game.boot = disc.disc_index;
        if (disc.has_disc_path && !disc.disc_path.empty()) {
            const auto path = disc.disc_path.is_absolute() ? disc.disc_path : g_exe_dir / disc.disc_path;
            if (!disc.has_disc_index) {
                for (size_t i = 0; i < game.edit.size(); ++i)
                    if (fs::equivalent(path, game.edit[i].data(), profile_error)) game.boot = int(i) + 1;
            }
            const int slot = std::clamp(game.boot, 1, int(game.edit.size())) - 1;
            if (title.has_disc_path && (!game.multi() || !game.edit[slot][0]))
                set_buf(game.edit[slot].data(), path.string());
        }
#endif
    }

#if defined(__linux__) || defined(_WIN32)
    link_pad_drivers();
#endif
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        std::fprintf(stderr, "launcher: SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    const auto caption = std::string(single_title || local_editor ? kGames[selected].title : "Armored Core") +
                         (local_editor ? " - Local Mods" : " - Launcher");
    // Keep the Set Up footer and title reachable on a 720p desktop. Fit
    // each axis independently so a short display still gets a wide form.
    int initial_width = 1180, initial_height = 800;
    const SDL_DisplayID display = SDL_GetPrimaryDisplay();
    SDL_Rect usable{};
    if (display && (SDL_GetDisplayUsableBounds(display, &usable) ||
                    SDL_GetDisplayBounds(display, &usable))) {
        if (usable.w > 32) initial_width = std::min(initial_width, usable.w - 32);
        if (usable.h > 64) initial_height = std::min(initial_height, usable.h - 64);
    }
    SDL_Window* win = SDL_CreateWindow(caption.c_str(), initial_width, initial_height,
                                       SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    SDL_GLContext gl = win ? SDL_GL_CreateContext(win) : nullptr;
    if (!win || !gl) {
        std::fprintf(stderr, "launcher: window/GL failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_MakeCurrent(win, gl);
    SDL_GL_SetSwapInterval(1);
    set_window_icon(win);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    io.ConfigNavEscapeClearFocusItem = false;
    g_ui = std::max(1.0f, SDL_GetWindowDisplayScale(win));
    ImFont* title = nullptr;
    const std::string regular = (g_exe_dir / "assets/fonts/LatoLatin-Regular.ttf").string();
    const std::string bold = (g_exe_dir / "assets/fonts/LatoLatin-Bold.ttf").string();
    ImFont* body = exists(regular.c_str()) ? io.Fonts->AddFontFromFileTTF(regular.c_str(), 18.0f * g_ui) : nullptr;
    if (exists(bold.c_str())) title = io.Fonts->AddFontFromFileTTF(bold.c_str(), 30.0f * g_ui);
    if (!body) {
        io.Fonts->AddFontDefault();
        io.FontGlobalScale = g_ui * 1.25f;
    }
    // A manual choice lasts until the hub closes. Keep the original dark
    // palette when the desktop does not advertise a preference.
    bool light = SDL_GetSystemTheme() == SDL_SYSTEM_THEME_LIGHT;
    bool follow_system = true;
    bool toggle_theme = false;
    apply_style(light);
    ImGui_ImplSDL3_InitForOpenGL(win, gl);
    ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_Manual, nullptr, 0);
    ImGui_ImplOpenGL3_Init("#version 330");

    int brand_w = 0, brand_h = 0;
    const GLuint brand = load_texture(g_exe_dir / "assets/ac1.png", &brand_w, &brand_h);

    const auto preferences = g_common;
    const auto roster = g_state[selected];
    const auto saved_cheats = g_cheats[selected];
    if (single_title) show_title_options(selected);
    if (const char* mode = std::getenv("AC1_MISSION_CACHE"))
        g_common.mission_cache = g_launch_cache = AcTitle::cache_mode(mode);
    const auto shown_cheats = g_cheats[selected];
    const auto shown = g_common;
    const auto shown_roster = g_state[selected];
    const auto initial_settings = local_editor ? std::string() : hub_state();
    const auto feature_values = [] {
        std::vector<std::string> values;
        for (const auto& f : g_mod_features) {
            values.push_back(f.enabled ? "1" : "0");
            for (const auto& opt : f.options) values.push_back(opt.value);
            for (const auto& res : f.resources) values.push_back(res.path);
        }
        return values;
    };
    const auto initial_features = feature_values();
    bool update_sidecars = false;
    const auto apply_settings = [&] {
        update_sidecars = true;
        if (!single_title) {
            const int active = g_common.mission_cache;
            if (!g_cache_chosen) g_common.mission_cache = preferences.mission_cache;
            save_hub();
            g_common.mission_cache = active;
            for (int g = 0; g < kGameCount; ++g) apply_to_game(g);
            return;
        }
        const auto current = g_common;
        auto& game = g_state[selected];
        const auto current_game = game;
        const auto current_cheats = g_cheats[selected];
        if (current_cheats == shown_cheats) g_cheats[selected] = saved_cheats;
        for (auto field : {&CommonSettings::renderer, &CommonSettings::lock_30fps,
                           &CommonSettings::mission_cache, &CommonSettings::hard_lock,
                           &CommonSettings::native_analog, &CommonSettings::camera_step,
                           &CommonSettings::lowlat, &CommonSettings::vsync})
            if (current.*field == shown.*field) g_common.*field = preferences.*field;
        if (!std::strcmp(current.bios, shown.bios)) set_buf(g_common.bios, preferences.bios);
        if (!std::strcmp(current.memcard_dir, shown.memcard_dir))
            set_buf(g_common.memcard_dir, preferences.memcard_dir);
        if (game.boot == shown_roster.boot) game.boot = roster.boot;
        for (size_t i = 0; i < game.edit.size(); ++i)
            if (game.edit[i] == shown_roster.edit[i]) game.edit[i] = roster.edit[i];
        save_hub();
        apply_to_game(selected);
        g_cheats[selected] = current_cheats;
        g_common = current;
        game = current_game;
    };
    // Keep AC_HUB_TAB values stable, including optional platform tabs.
    constexpr int tab_count = 9;
    int mod_list_game = -1;
    int active_tab = 0;
    int first_tab = std::getenv("AC_HUB_TAB") ? std::atoi(std::getenv("AC_HUB_TAB")) : -1;
    if (returned) first_tab = 0;
    bool initial_focus = true;
    bool running = true;
    LocalModMenu local_mods;
    local_mods.managed = managed && *managed;
    local_mods.can_play = local_editor && local_mods.managed;
    local_mods.runtime = local_mods.can_play ? g_root / "runtime" : g_exe_dir;
    bool editing_mods = local_editor;
    ModEntry mod_return = ModEntry::None;
    auto open_local_mods = [&] {
        local_mods.store.message.clear();
        local_mods.load(selected);
        editing_mods = true;
    };
    if (editing_mods) open_local_mods();
    auto local_result = LocalModMenu::Result::Cancel;
    refresh_pads();
    while (running && g_launch < 0) {
        if (job) {
            // Load the roster and open the real window first. The worker
            // rewrites game.toml, so never re-read it on a progress frame.
            if (job->initial)
                std::fprintf(stderr, "[launcher] Tabbed setup for %s\n", kGames[selected].id);
            job->poll(job);
            g_setup_busy = job->busy != 0;
            if (job->ready) break;
        }
#ifdef AC1_RETROACHIEVEMENTS
        Achievements::pump();
#endif
        bool keyboard_visible = false, pad_visible = false, hotkeys_visible = false;
        bool linking = false;
#if defined(__linux__) || defined(_WIN32)
        LinkVS::update(LinkVS::lookup);
        LinkVS::update(LinkVS::session);
        linking = LinkVS::session.process != nullptr;
#endif
        SDL_Event ev;
        bool pads_changed = false;
        const bool was_capturing = capturing_binding();
        while (SDL_PollEvent(&ev)) {
            if (g_wizard.open && ev.type == SDL_EVENT_KEY_DOWN) {
                if (!ev.key.repeat) g_wizard.press(ev.key.scancode);
                continue;
            }
            if (g_wizard.open && ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
                ev.gbutton.button == SDL_GAMEPAD_BUTTON_EAST) {
                g_wizard.cancel = true;
                continue;
            }
            if (ev.type == SDL_EVENT_GAMEPAD_ADDED || ev.type == SDL_EVENT_GAMEPAD_REMOVED) pads_changed = true;
            if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) identify_pad(ev.gbutton.which);
            if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && ev.gbutton.button == SDL_GAMEPAD_BUTTON_EAST &&
                (g_capture >= 0 || (g_hot_capture >= 0 && g_hot_col == 0))) {
                g_capture = g_hot_capture = -1;
                continue;
            }
            if (g_pad_capture >= 0) {
                std::string src;
                if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                    const char* n = SDL_GetGamepadStringForButton((SDL_GamepadButton)ev.gbutton.button);
                    if (n) src = n;
                } else if (ev.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && std::abs((int)ev.gaxis.value) > 20000) {
                    const SDL_GamepadAxis ax = (SDL_GamepadAxis)ev.gaxis.axis;
                    const char* n = SDL_GetGamepadStringForAxis(ax);
                    if (n) {
                        src = n;
                        if (ax != SDL_GAMEPAD_AXIS_LEFT_TRIGGER && ax != SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)
                            src += ev.gaxis.value > 0 ? "+" : "-";
                    }
                } else if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat) {
                    if (ev.key.key == SDLK_DELETE || ev.key.key == SDLK_BACKSPACE) src = "none";
                    else if (ev.key.key == SDLK_ESCAPE) g_pad_capture = -1;
                    if (src.empty()) continue;
                }
                if (!src.empty()) {
                    g_padmap[g_pad_capture] = src;
                    g_pad_capture = -1;
                }
                if (ev.type == SDL_EVENT_KEY_DOWN || ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ||
                    ev.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) continue;
            }
            if (g_hot_capture >= 0) {
                if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat) {
                    const SDL_Keycode k = ev.key.key;
                    const bool modifier = k == SDLK_LCTRL || k == SDLK_RCTRL || k == SDLK_LSHIFT || k == SDLK_RSHIFT ||
                                          k == SDLK_LALT || k == SDLK_RALT || k == SDLK_LGUI || k == SDLK_RGUI;
                    if (k == SDLK_ESCAPE) {
                        g_hot_capture = -1;
                    } else if (g_hot_col == 0 && !modifier) {
                        if (k == SDLK_DELETE || k == SDLK_BACKSPACE) {
                            g_hot[g_hot_capture].clear();
                        } else {
                            std::string s;
                            if (ev.key.mod & SDL_KMOD_CTRL) s += "Ctrl+";
                            if (ev.key.mod & SDL_KMOD_ALT) s += "Alt+";
                            if (ev.key.mod & SDL_KMOD_SHIFT) s += "Shift+";
                            g_hot[g_hot_capture] = s + SDL_GetKeyName(k);
                        }
                        g_hot_capture = -1;
                    }
                    continue;
                }
                if (g_hot_col == 1) {
                    // Controller shortcuts: whatever is held together at the same time becomes the chord.
                    if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && ev.gbutton.button < 32) {
                        g_hot_held |= 1u << ev.gbutton.button;
                        if (__builtin_popcount(g_hot_held) >= __builtin_popcount(g_hot_best)) g_hot_best = g_hot_held;
                        continue;
                    }
                    if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_UP && ev.gbutton.button < 32) {
                        g_hot_held &= ~(1u << ev.gbutton.button);
                        continue;
                    }
                    if (ev.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && !g_hot_axis && std::abs((int)ev.gaxis.value) > 12000) {
                        g_hot_axis = 100 + ev.gaxis.axis * 2 + (ev.gaxis.value > 0 ? 1 : 0);
                        continue;
                    }
                }
            }
            if (g_capture >= 0 && ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat) {
                const SDL_Scancode sc = ev.key.scancode;
                const bool clear = sc == SDL_SCANCODE_DELETE || sc == SDL_SCANCODE_BACKSPACE;
                if (!clear && sc != SDL_SCANCODE_ESCAPE && !playable_key(sc)) {
                    g_unsupported_key = true;
                    continue;
                }
                if (sc != SDL_SCANCODE_ESCAPE)
                    bind_key(g_binds[g_capture_layout], g_capture, clear ? SDL_SCANCODE_UNKNOWN : sc);
                g_capture = -1;
                continue;
            }
            ImGui_ImplSDL3_ProcessEvent(&ev);
            if (ev.type == SDL_EVENT_QUIT || ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                // The preparation thread owns a borrowed model through the
                // chained rebuild. Never unwind that stack while it is live.
                if (g_setup_busy) continue;
                running = false;
                break;
            }
        }
        if (!running) break;
        if (pads_changed) refresh_pads();
        if (g_hot_capture >= 0 && SDL_GetTicks() / 1000.0 - g_hot_t0 >= kCaptureSecs) {
            if (g_hot_col == 1) {
                // The binding format has no chord with a trigger; a trigger fires with Select held.
                if (g_hot_axis) g_hotpad[g_hot_capture] = g_hot_axis;
                else if (g_hot_best) g_hotpad[g_hot_capture] = 1000 + (int)g_hot_best;
            }
            g_hot_capture = -1;
        }
        // Apply between frames so pushed style colors and fonts stay balanced.
        const bool desktop_light = SDL_GetSystemTheme() == SDL_SYSTEM_THEME_LIGHT;
        if (toggle_theme || (follow_system && light != desktop_light)) {
            light = toggle_theme ? !light : desktop_light;
            follow_system = light == desktop_light;
            toggle_theme = false;
            apply_style(light);
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        const bool blocked = was_capturing || capturing_binding() ||
                             !(SDL_GetWindowFlags(win) & SDL_WINDOW_INPUT_FOCUS);
        menu_gamepad_input(io, blocked);
        const bool shortcuts = !blocked && !io.WantTextInput && !ImGui::IsAnyItemActive() &&
                               !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
        ImGui::NewFrame();
        auto pressed = [&](ImGuiKey key, ImGuiKey button) {
            return shortcuts && (ImGui::IsKeyPressed(key, false) || ImGui::IsKeyPressed(button, false));
        };
        const bool back = pressed(ImGuiKey_Escape, ImGuiKey_GamepadFaceRight);
        const bool focus_play = pressed(ImGuiKey_F5, ImGuiKey_GamepadStart);
        const int step = int(pressed(ImGuiKey_F2, ImGuiKey_GamepadR1)) -
                         int(pressed(ImGuiKey_F1, ImGuiKey_GamepadL1));
        if (step && !editing_mods) {
            do {
                active_tab = (active_tab + step + tab_count) % tab_count;
#if !defined(__linux__) && !defined(_WIN32)
                if (active_tab == 6) continue;
#endif
#ifndef AC1_RETROACHIEVEMENTS
                if (active_tab == 7) continue;
#endif
                break;
            } while (true);
            first_tab = active_tab;
        }
        const bool down = pressed(ImGuiKey_DownArrow, ImGuiKey_GamepadDpadDown);

        ImDrawList* bgl = ImGui::GetBackgroundDrawList();
        bgl->AddRectFilledMultiColor(ImVec2(0, 0), io.DisplaySize, u32(kBg2), u32(kBg2), u32(kBg), u32(kBg));
        // Faint amber haze behind the header.
        bgl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(io.DisplaySize.x, 110 * g_ui), u32(rgb(0xFF9E00, 0.10f)),
                                     u32(rgb(0xFF9E00, 0.10f)), u32(rgb(0xFF9E00, 0.0f)), u32(rgb(0xFF9E00, 0.0f)));

        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("##root", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoBackground);

        if (editing_mods) {
            const bool cancel = !running || (back && !local_mods.store.back());
            local_result = cancel ? LocalModMenu::Result::Cancel : local_mods.draw(selected);
            if (local_result != LocalModMenu::Result::Editing) {
                if (local_editor) running = false;
                else {
                    editing_mods = false;
                    mod_list_game = -1;  // Drop cancelled edits and pick up any new installations.
                    first_tab = active_tab;
                }
            }
            ImGui::End();
            ImGui::Render();
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            SDL_GL_SwapWindow(win);
            if (!(SDL_GetWindowFlags(win) & SDL_WINDOW_INPUT_FOCUS)) SDL_Delay(45);
            continue;
        }

        // Let a narrow single-game window use the full width for its settings.
        const float games_width = 230.0f * g_ui;
        const bool show_games = !single_title ||
            ImGui::GetContentRegionAvail().x >= games_width + ImGui::GetStyle().ItemSpacing.x + kTwoPanelWidth * g_ui;
        const int header_game = selected;
        const bool title_setup = job || needs_first_run(header_game);

        // Header: brand mark, title, subtitle, cyan rule.
        {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float bh = 44 * g_ui;
            float tx = p.x;
            if (brand) {
                const float bw = bh * (float)brand_w / (float)std::max(1, brand_h);
                ImGui::GetWindowDrawList()->AddImage((ImTextureID)(intptr_t)brand, p, ImVec2(p.x + bw, p.y + bh));
                tx += bw + 14 * g_ui;
            }
            ImGui::SetCursorScreenPos(ImVec2(tx, p.y - 2 * g_ui));
            if (title) ImGui::PushFont(title);
            const float right = tx + ImGui::GetContentRegionAvail().x;
            const float toggle_width = 132 * g_ui;
            const float left = right - toggle_width;
            ImGui::PushClipRect(p, ImVec2(std::max(tx, left - 8 * g_ui), p.y + bh), true);
            ImGui::TextUnformatted(kGames[selected].title);
            if (title) ImGui::PopFont();
            ImGui::SetCursorScreenPos(ImVec2(tx, p.y + 28 * g_ui));
            ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
            ImGui::TextUnformatted("PLAYSTATION");
            char hints[128];
            if (g_setup_busy)
                std::snprintf(hints, sizeof(hints), "F1/F2 or LB/RB  Tabs     Setup in progress");
            else
                std::snprintf(hints, sizeof(hints),
                              "F1/F2 or LB/RB  Tabs     Esc or B  %s     F5 or Start  Focus %s",
                              !show_games ? "Back to tabs" : single_title ? "Game" : "Games",
                              title_setup ? "Set Up" : "Play");
            const float hint_x = left - ImGui::CalcTextSize(hints).x - ImGui::GetStyle().ItemSpacing.x;
            if (hint_x > tx + 160 * g_ui) {
                ImGui::SameLine(hint_x);
                ImGui::TextUnformatted(hints);
            }
            ImGui::PopStyleColor();
            ImGui::PopClipRect();
            ImGui::SetCursorScreenPos(ImVec2(left, p.y + (bh - ImGui::GetFrameHeight()) * .5f));
            // Leave initial navigation on the game list. The stable ID keeps
            // keyboard and controller focus on the button after switching.
            const char* label = light ? "Dark mode###theme" : "Light mode###theme";
            ImGui::PushItemFlag(ImGuiItemFlags_NoNav, initial_focus);
            ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.72f, 0.5f));
            toggle_theme = ImGui::Button(label, ImVec2(toggle_width, 0));
            ImGui::PopStyleVar();
            ImGui::PopItemFlag();
            const ImVec2 center(left + 21 * g_ui, p.y + bh * .5f);
            ImDrawList* draw = ImGui::GetWindowDrawList();
            if (light) {
                // Crescent, cut out with the actual button color.
                const auto fill = ImGui::IsItemActive() ? ImGuiCol_ButtonActive :
                                  ImGui::IsItemHovered() ? ImGuiCol_ButtonHovered : ImGuiCol_Button;
                draw->AddCircleFilled(center, 8 * g_ui, u32(kCyan));
                draw->AddCircleFilled({center.x + 4 * g_ui, center.y - 3 * g_ui}, 7 * g_ui,
                                      ImGui::GetColorU32(fill));
            } else {
                draw->AddCircleFilled(center, 4 * g_ui, u32(kAmber));
                for (int i = 0; i < 8; ++i) {
                    const float x = std::cos(i * 0.78539816f) * g_ui;
                    const float y = std::sin(i * 0.78539816f) * g_ui;
                    draw->AddLine({center.x + 6*x, center.y + 6*y},
                                  {center.x + 9*x, center.y + 9*y}, u32(kAmber), 1.6f * g_ui);
                }
            }
            if (ImGui::IsItemHovered())
                tooltip("Switch the launcher theme. Each launch starts with your system theme.");
            ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + bh + 10 * g_ui));
            const float w = ImGui::GetContentRegionAvail().x;
            const ImVec2 r = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddLine(r, ImVec2(r.x + w, r.y), u32(ImVec4(kCyan.x, kCyan.y, kCyan.z, 0.55f)), 2 * g_ui);
            ImGui::GetWindowDrawList()->AddLine(r, ImVec2(r.x + w * 0.45f, r.y), u32(kCyan), 2 * g_ui);
            ImGui::Dummy(ImVec2(0, 12 * g_ui));
        }

        const float footer = (job ? 139.0f : 76.0f) * g_ui;
        bool focus_tab = back || (initial_focus && first_tab < 0);
        if (show_games) {
            ImGui::BeginChild("games", ImVec2(games_width, -footer), ImGuiChildFlags_NavFlattened);
            ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
            focus_tab = ImGui::IsWindowFocused() &&
                                   pressed(ImGuiKey_RightArrow, ImGuiKey_GamepadDpadRight);
            ImGui::TextUnformatted(single_title ? "CURRENT GAME" : "SELECT GAME");
            ImGui::PopStyleColor();
            ImGui::Spacing();
            for (int g = 0; g < kGameCount; ++g) {
                if (single_title && g != selected) continue;
                const ImVec2 p = ImGui::GetCursorScreenPos();
                const float h = ImGui::GetFrameHeight() * 1.6f;
                // Keep the focus rectangle inside the child. ImGui clears gamepad
                // focus on movement if a full-width selectable extends past its edge.
                if (ImGui::Selectable(kGames[g].title, selected == g,
                                      ImGuiSelectableFlags_NoPadWithHalfSpacing, ImVec2(0, h))) {
                    if (single_title) first_tab = 0;
                    else selected = g;
                }
                if (g == selected && (initial_focus || back)) {
                    // Override ImGui's pending first-row selection before moving
                    // focus into the child, so Enter keeps the returning title.
                    if (initial_focus) ImGui::SetItemDefaultFocus();
                    focus_menu_item();
                }
                if (selected == g)
                    ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + 3 * g_ui, p.y + h), u32(kAmber));
            }
            if (single_title) title_summary(selected, title_setup);
            ImGui::EndChild();

            ImGui::SameLine();
        }
        initial_focus = false;
        ImGui::BeginChild("detail", ImVec2(0, -footer), ImGuiChildFlags_NavFlattened);
        bool link_tab = false;
        if (ImGui::BeginTabBar("tabs")) {
            auto tab = [&](const char* label, int i) {
                const bool open = ImGui::BeginTabItem(label, nullptr,
                    first_tab == i ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None);
                if ((first_tab == i && (step || single_title)) || (focus_tab && open)) focus_menu_item();
                if (open) {
                    active_tab = i;
                    enter_menu_panel(down);
                }
                return open;
            };
            if (tab("Game", 0)) {
                ImGui::BeginChild("tab_game", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened);
                g_row_x = ImGui::GetContentRegionAvail().x * 0.48f;
                ImGui::BeginDisabled(linking || g_setup_busy);
                panel_game(selected);
                const float mod_width = ImGui::CalcTextSize("Local Mods").x + 2 * ImGui::GetStyle().FramePadding.x;
                if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + mod_width <=
                    ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x)
                    ImGui::SameLine();
                if (mod_entry_button("Local Mods", ModEntry::Game, mod_return)) open_local_mods();
                if (ImGui::IsItemHovered())
                    tooltip("Open the mods folder and configure installed add-ons for this game.");
                ImGui::EndDisabled();
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
            if (tab("Video", 1)) {
                const char* movie_tab = ImGui::GetContentRegionAvail().x < 700 * g_ui
                    ? "FMVs###video_fmvs" : "Custom FMVs###video_fmvs";
                if (ImGui::BeginTabBar("video", ImGuiTabBarFlags_FittingPolicyScroll)) {
                    if (ImGui::BeginTabItem("Display")) {
                        enter_menu_panel(down);
                        two_panels([&] { panel_display(selected); }, panel_pacing);
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem("Resolution & PGXP")) {
                        enter_menu_panel(down);
                        two_panels(panel_resolution, panel_graphics);
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem("Filters & CRT")) {
                        enter_menu_panel(down);
                        two_panels(panel_filtering, panel_effects);
                        ImGui::EndTabItem();
                    }
                    auto media_tab = [&](const char* label, ModEntry entry) {
                        return ImGui::BeginTabItem(label, nullptr, mod_return == entry
                            ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None);
                    };
                    if (media_tab("Textures & Bezels", ModEntry::Textures)) {
                        enter_menu_panel(down);
                        ImGui::BeginDisabled(g_setup_busy);
                        two_panels([&] { if (texture_controls(selected, mod_return)) open_local_mods(); }, bezel_controls);
                        ImGui::EndDisabled();
                        ImGui::EndTabItem();
                    }
                    if (media_tab(movie_tab, ModEntry::Movies)) {
                        enter_menu_panel(down);
                        ImGui::BeginDisabled(g_setup_busy);
                        two_panels([&] { if (fmv_controls(selected, mod_return)) open_local_mods(); }, [&] { fmv_dump_controls(selected); });
                        ImGui::EndDisabled();
                        ImGui::EndTabItem();
                    }
                    ImGui::EndTabBar();
                }
                ImGui::EndTabItem();
            }
            if (tab("Audio", 2)) {
                two_panels(panel_audio, [&] { music_controls(selected); });
                ImGui::EndTabItem();
            }
            if (tab("Controls", 3)) {
                if (ImGui::BeginTabBar("controls")) {
                    static int first_sub = std::getenv("AC_HUB_SUB") ? std::atoi(std::getenv("AC_HUB_SUB")) : -1;
                    auto sub = [&](int i) { return first_sub == i ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None; };
                    const float fw = ImGui::GetContentRegionAvail().x;
                    if (ImGui::BeginTabItem("Scheme", nullptr, sub(0))) {
                        enter_menu_panel(down);
                        panel_begin("p_dev", fw);
                        panel_device();
                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem("Keyboard", nullptr, sub(1))) {
                        enter_menu_panel(down);
                        panel_begin("p_kbd", fw);
                        keyboard_visible = true;
                        panel_input(0);
                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem("Keyboard + Mouse", nullptr, sub(4))) {
                        enter_menu_panel(down);
                        panel_begin("p_mouse", fw);
                        keyboard_visible = true;
                        panel_input(1);
                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem("Controller", nullptr, sub(2))) {
                        enter_menu_panel(down);
                        panel_begin("p_pad", fw);
                        pad_visible = true;
                        panel_padmap();
                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem("Hotkeys", nullptr, sub(3))) {
                        enter_menu_panel(down);
                        panel_begin("p_hot", fw);
                        hotkeys_visible = true;
                        panel_hotkeys();
                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }
                    ImGui::EndTabBar();
                    first_sub = -1;
                }
                ImGui::EndTabItem();
            }
            if (tab("Cheats", 4)) {
                two_panels([&] { cheat_controls(selected); }, [&] { cheat_options(selected); });
                ImGui::EndTabItem();
            }
            if (tab("System", 5)) {
                if (ImGui::BeginTabBar("system", ImGuiTabBarFlags_FittingPolicyScroll)) {
                    if (ImGui::BeginTabItem("General & Undub")) {
                        enter_menu_panel(down);
                        two_panels([&] { panel_system(selected); }, [&] {
                            ImGui::BeginDisabled(g_setup_busy);
                            undub_controls(selected);
                            ImGui::EndDisabled();
                        });
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem("Saves & Speed")) {
                        enter_menu_panel(down);
                        two_panels(panel_saves, panel_speed);
                        ImGui::EndTabItem();
                    }
                    ImGui::EndTabBar();
                }
                ImGui::EndTabItem();
            }
#if defined(__linux__) || defined(_WIN32)
            if (tab("Link VS", 6)) {
                link_tab = true;
                panel_begin("p_link", ImGui::GetContentRegionAvail().x);
                ImGui::BeginDisabled(g_setup_busy);
                LinkVS::panel(selected, [&] {
                    save_mod_features();
                    if (single_title) apply_settings();
                    else {
                        apply_to_game(selected);
                        save_hub();
                    }
                    // CLI overrides stay private to this run, even after
                    // apply_settings restores the saved profile on disk.
                    return single_title && !g_title_launch.option("--memcard-dir").empty() &&
                        !std::strcmp(g_common.memcard_dir, shown.memcard_dir)
                        ? std::string(g_common.memcard_dir) : std::string();
                });
                ImGui::EndDisabled();
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
#endif
#ifdef AC1_RETROACHIEVEMENTS
            if (tab("Achievements", 7)) {
                panel_begin("p_achievements", ImGui::GetContentRegionAvail().x);
                AchievementPanel::draw();
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
#endif
            if (tab("Mods", 8)) {
                // No filesystem polling or store requests while the tab is idle.
                if (mod_list_game != selected) {
                    local_mods.load(selected);
                    mod_list_game = selected;
                }
                ImGui::BeginDisabled(linking || g_setup_busy);
                two_panels([&] {
                    heading("MOD", "MANAGE MODS");
                    ImGui::TextWrapped("%s", kGames[selected].title);
                    if (mod_entry_button("Local Mods", ModEntry::Manage, mod_return)) open_local_mods();
                    ImGui::SameLine();
                    if (ImGui::Button("Refresh")) local_mods.load(selected);
                    if (local_mods.managed) {
                        note("Use RecompLauncher to install, update or remove mods.");
                    } else {
                        ImGui::Spacing();
                        if (mod_entry_button("GameBanana", ModEntry::Catalog, mod_return)) {
                            open_local_mods();
                            local_mods.store.catalog(1);
                        }
                        if (ImGui::GetContentRegionAvail().x > 285 * g_ui) ImGui::SameLine();
                        if (mod_entry_button("Install ZIP...", ModEntry::Install, mod_return)) {
                            local_mods.store.message.clear();
                            local_mods.store.local(local_mods.folder(), AcCheats::profiles[selected].serial);
                            if (local_mods.store.process || !local_mods.store.message.empty())
                                editing_mods = true;
                        }
                        note("Browse online or install a ZIP offline. Enable the mod after installing.");
                    }
                    ImGui::Spacing();
                    folder_button("Open Mods Folder", local_mods.folder());
                    note("mods/installed");
                }, [&] { local_mods.installed(); });
                ImGui::EndDisabled();
                ImGui::EndTabItem();
            } else {
                mod_list_game = -1;
            }
            ImGui::EndTabBar();
            first_tab = -1;
        }
        ImGui::EndChild();

        // Switching tabs with the pointer cancels a pending capture. Never
        // let a hidden field consume a key intended for the new panel.
        if (!keyboard_visible) g_capture = -1;
        if (!pad_visible) g_pad_capture = -1;
        if (!hotkeys_visible) g_hot_capture = -1;

        if (job) setup_progress(*job);

        // Footer rule, Quit, and the amber PLAY button with a glow.
        {
            const ImVec2 r = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddLine(r, ImVec2(r.x + ImGui::GetContentRegionAvail().x, r.y),
                                                u32(ImVec4(kCyan.x, kCyan.y, kCyan.z, 0.55f)), 2 * g_ui);
            ImGui::Dummy(ImVec2(0, 8 * g_ui));
            const bool compact = ImGui::GetWindowWidth() < 780 * g_ui;
            ImGui::BeginDisabled(g_setup_busy);
            const char* close = g_back_to_hub ? (compact ? "Back###close" : "Back to launcher###close") : "Quit";
            if (ImGui::Button(close)) running = false;
            ImGui::SameLine();
            if (ImGui::Button(single_title ? "Save settings" : "Sync settings to games")) {
                const bool saved = save_mod_features();
                apply_settings();
                if (saved) g_synced_until = SDL_GetTicks() / 1000.0 + 3.0;
            }
            if (ImGui::IsItemHovered())
                tooltip(single_title ? "Save shared launcher preferences and apply them to this game." :
                        "Writes these settings, controls and hotkeys into every game's own launcher settings now.");
            ImGui::EndDisabled();
            if (g_setup_busy && !compact) {
                ImGui::SameLine();
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(kMuted, "Edits apply when setup finishes.");
            }
            if (!compact && SDL_GetTicks() / 1000.0 < g_synced_until) {
                ImGui::SameLine();
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(kGood, "%s", single_title ? "Settings saved" : "Settings synced to all games");
            }
            ImGui::SameLine();
            const float bw = 260 * g_ui, bh = 48 * g_ui;
            ImGui::SetCursorPosX(ImGui::GetWindowWidth() - bw - ImGui::GetStyle().WindowPadding.x);
            const ImVec2 b = ImGui::GetCursorScreenPos();
            for (int i = 1; i <= 4; ++i)
                ImGui::GetWindowDrawList()->AddRect(ImVec2(b.x - i * 2 * g_ui, b.y - i * 2 * g_ui),
                                                    ImVec2(b.x + bw + i * 2 * g_ui, b.y + bh + i * 2 * g_ui),
                                                    u32(rgb(0xFF9E00, 0.22f / (float)i)), 0, 0, 2 * g_ui);
            ImGui::PushStyleColor(ImGuiCol_Button, rgb(0xFF9E00));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, rgb(0xFFB333));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, rgb(0xBF7300));
            ImGui::PushStyleColor(ImGuiCol_Text, rgb(0x000000));
            ImGui::BeginDisabled(g_setup_busy || linking || link_tab);
            const bool show_icon = !g_setup_busy && !linking && !link_tab;
            const bool setup = show_icon && (selected == header_game ? title_setup : needs_first_run(selected));
            const char* label = g_setup_busy ? "BUILDING" : linking ? "LINK ACTIVE" : link_tab ? "LINK VS" : setup ? "SET UP" : "PLAY";
            const float text_width = ImGui::CalcTextSize(label).x;
            const float offset = show_icon ? 15 * g_ui : 0;
            ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign,
                                ImVec2(.5f + offset / (bw - text_width), .5f));
            ImGui::PushStyleColor(ImGuiCol_NavCursor, kCyan);
            if (ImGui::Button(label, ImVec2(bw, bh)) && undub_ready(selected)) {
                if (setup && !setup_images_present(g_state[selected])) {
                    first_tab = 0;
                    g_setup_missing = selected;
                } else {
                    // The setup host changes to runtime/ before resolving its arguments.
                    if (setup) {
                        for (auto& path : g_state[selected].edit) {
                            std::error_code ec;
                            const auto absolute = fs::absolute(path.data(), ec);
                            if (!ec) set_buf(path.data(), absolute.string());
                        }
                    }
                    g_launch = selected;
                    g_own_launcher = false;
                    g_setup_once = setup;
                }
            }
            if (focus_play && show_icon) focus_menu_item();
            ImGui::PopStyleVar();
            if (show_icon)
                launch_icon(ImGui::GetWindowDrawList(),
                            {b.x + (bw - text_width) * .5f - 6 * g_ui, b.y + bh * .5f}, setup);
            ImGui::EndDisabled();
            ImGui::PopStyleColor(5);
        }
        ImGui::End();

        draw_invalidate_build_modal();

        // Keep the CRT overlay on the dark theme only.
        if (!light) {
            ImDrawList* fg = ImGui::GetForegroundDrawList();
            const ImU32 sl = u32(ImVec4(0, 0, 0, 0.18f));
            const float step = std::max(2.0f, 3.0f * g_ui);
            for (float y = 0; y < io.DisplaySize.y; y += step)
                fg->AddLine(ImVec2(0, y), ImVec2(io.DisplaySize.x, y), sl, std::max(1.0f, g_ui));
        }
        if (music_stream && SDL_GetAudioStreamQueued(music_stream) <= 0) music_stop();
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(win);
        // Leave the GPU and CPU to the game while the hub monitors the link.
        if (!(SDL_GetWindowFlags(win) & SDL_WINDOW_INPUT_FOCUS))
            SDL_Delay(linking ? 120 : 45);
    }

#ifdef AC1_RETROACHIEVEMENTS
    Achievements::shutdown();
#endif
    if (!local_editor) {
        // Moving between launchers or closing an unchanged window must not
        // rewrite outside preferences. The hub stages its settings for Play,
        // and a first-run title seeds defaults only if it has no profile.
        const bool edited = initial_settings != hub_state();
        const bool play = g_launch >= 0 && !g_own_launcher;
        std::error_code ec;
        const bool fresh = play && single_title && !g_product_profile &&
                           !fs::exists(settings_path(selected), ec) && !ec &&
                           !fs::exists(g_exe_dir / "settings.toml", ec) && !ec;
        if (edited || play || feature_values() != initial_features) save_mod_features();
        if (edited || fresh || (play && !single_title)) apply_settings();
        if (job && job->ready && update_sidecars)
            sync_selected_game_sidecars(selected, true);
    }

#if defined(__linux__) || defined(_WIN32)
    LinkVS::lookup.close();
    LinkVS::session.close();
#endif
    clear_bezel_preview();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_GL_DestroyContext(gl);
    SDL_DestroyWindow(win);
    music_stop();
    if (undub_import) SDL_DestroyProcess(undub_import);
    local_mods.store.close();
    if (fmv_dump) SDL_DestroyProcess(fmv_dump);
    SDL_Quit();

    if (local_editor) {
        // A managed launch proceeds only on Save & Play. Saving in the
        // standalone command-line editor is also a successful operation.
        const bool saved = local_result == LocalModMenu::Result::Saved && !local_mods.can_play;
        return saved || local_result == LocalModMenu::Result::Play ? 0 : 2;
    }
    // Successful setup hands control to the existing native relaunch once.
    if (job && job->ready) return 0;
    if (g_launch < 0 && g_back_to_hub) {
        if (set_launch_marker("AC1_HUB_SELECTED", kGames[selected].id) &&
            start_sibling("ArmoredCoreLauncher", {})) return 0;
        std::fprintf(stderr, "launcher: could not return to ArmoredCoreLauncher\n");
        return 1;
    }
    if (g_launch >= 0 && !launch_game(g_launch, g_own_launcher, update_sidecars)) {
        std::fprintf(stderr, "launcher: could not start %s in %s\n", kGames[g_launch].exe,
                     g_exe_dir.string().c_str());
        return 1;
    }
    return 0;
}
