#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace AcHardLock {

// Per-title struct field offsets relative to `Layout::state` and `actor_base`.
struct StructOffsets {
    uint32_t input;           // active pad word (u32 in AC1/PP, u16 in MoA)
    bool     input_is_u16;    // true when input is 16-bit (prev pad sits at input+2)
    uint32_t fcs_ptr;         // pointer to FCS target-actor pointer slot
    uint32_t pitch;           // signed 16-bit AC vertical aim pitch
    uint32_t elev;            // signed 16-bit AC pitch velocity
    uint32_t recenter;        // signed 16-bit vertical auto-recenter cooldown
    uint32_t radar;           // unsigned 16-bit equipped radar range
    uint32_t alive;           // unsigned 16-bit non-zero while player AC is active (max AP)
    uint32_t excl;            // unsigned 16-bit target-exclusion flags mask
    uint32_t bindings;        // 12x uint16_t action button masks
    uint32_t wcnt;            // uint8_t equipped weapon count
    uint32_t wtab;            // weapon stat array base (+20 = s16 lock range)
    uint32_t wtab_stride;     // bytes per weapon entry (60 in AC1, 62 in PP/MoA)
    uint32_t actor_ctrl;      // actor controller callback pointer (+0x54 AC1/PP, +0x5c MoA)
    uint32_t actor_height;    // actor u16 height (+0x6c AC1/PP, +0x74 MoA)
    uint32_t actor_pivot_vel; // actor s16 standing-pivot velocity (+0xcc AC1/PP, +0xd4 MoA)
    uint32_t actor_ap;        // actor u16 current AP, +2 = max AP (+0x160 AC1/PP, +0x168 MoA)
};

constexpr StructOffsets ac1_offsets = {
    8, false, 128, 544, 546, 548, 624, 626, 0x286, 0x290, 728, 730, 60,
    0x54, 0x6c, 0xcc, 0x160,
};

constexpr StructOffsets pp_offsets = {
    8, false, 128, 544, 546, 548, 630, 632, 0x28c, 0x296, 734, 736, 62,
    0x54, 0x6c, 0xcc, 0x160,
};

constexpr StructOffsets moa_offsets = {
    4, true, 120, 536, 538, 540, 622, 624, 0x284, 0x28e, 727, 728, 62,
    0x5c, 0x74, 0xd4, 0x168,
};

// Verified single-player overlay layouts for AC6-style Target Assist (Hard Lock).
// Offsets refer to guest RAM (0x000000..0x1FFFFF), never host process addresses.
struct Layout {
    StructOffsets off;
    uint32_t state;              // global player state struct
    uint32_t active_state_ptr;   // 0 if single-player struct only, else ptr checked == 0x80000000|state
    uint32_t lock_flags;         // bit 0x400 = input locked (cutscene/intro/end), 0x2000 = cam frozen
    uint32_t replay_flag;        // 0 or byte address that is non-zero during replay playback
    uint32_t cam_mode_addr;      // 0 or word address that is 0 during normal player 3P/1P camera
    uint32_t actor_base;         // actor array base (slot 0 = player AC)
    uint32_t actor_count;        // total actor slots
    uint32_t actor_stride;       // bytes per actor slot
    uint32_t controller_pc;      // expected player actor+actor_ctrl callback (lower 21 bits)
    uint32_t vis_mask;           // 0 or room visibility bitmask array
    uint32_t cam_struct;         // camera state struct (+44 pitch offset, +46 yaw offset)
    uint32_t tick_pc;            // once-per-frame active gameplay tick (after pad read & pause check)
    uint32_t tick_insn;
    uint32_t pitch_add_pc;       // right before ac_pitch += elev_speed
    uint32_t pitch_add_insn;
    uint32_t turn_add_pc;        // right before ac_yaw += turn_vel (moving/boosting/air)
    uint32_t turn_add_insn;
    uint32_t pivot_l_pc;         // right before ac_yaw += pivot_vel (standing pivot left)
    uint32_t pivot_l_insn;
    uint32_t pivot_r_pc;         // right before ac_yaw += pivot_vel (standing pivot right)
    uint32_t pivot_r_insn;
    uint32_t cam3p_pc;           // right after game soft-lock cam offset update, before 3P cam read
    uint32_t cam3p_insn;
    uint32_t cam1p_pc;           // right after game soft-lock cam offset update, before 1P cam read
    uint32_t cam1p_insn;
    uint32_t raycast_pc;         // native 3D level collision raycast(seg_ptr, hit_out, mask)
    uint32_t raycast_insn;
    uint32_t raycast_cursor;     // 20-byte bitset traversal scratch written by raycast_pc
    uint32_t raycast_hit_buf;    // 8-byte static hit record written by raycast_pc on collision
    uint32_t raycast_mask;       // collision layer mask passed in a2 (7 in AC1/PP, 5 in MoA)
    uint32_t replay_init_pc;     // 0 or Arena replay buffer init entry (runs live & replay start)
    uint32_t replay_init_insn;
    uint32_t replay_record_pc;   // 0 or Arena RLE record entry (a1 = pad & replay_record_mask)
    uint32_t replay_record_insn;
    uint32_t replay_record_mask; // button mask applied to a1 before RLE recording
    uint32_t replay_play_pc;     // 0 or Arena RLE playback entry (replay only)
    uint32_t replay_play_insn;
    uint32_t reticle_color_addr; // 4-byte [R,G,B,0] entry for the octagonal HUD targeting frame
    uint32_t reticle_pre_pc;     // basic block right before draw_polyline for targeting frame
    uint32_t reticle_pre_insn;
    uint32_t reticle_post_pc;    // basic block immediately after draw_polyline returns
    uint32_t reticle_post_insn;
    bool     reticle_redirect_a1;// true if a1 already holds red/green ptr at reticle_pre_pc (MoA)
};

// Armored Core (SCUS-94182 / SLUS-01323 US v1.1) — Mission & AC Test overlay.
constexpr Layout ac1_mission = {
    ac1_offsets,
    0x40fa0, 0,       0x19f524, 0,       0,
    0x1a26b8, 16,     0x170,    0x8080c, 0x1a5dd8, 0x1987d0,
    0x79610, 0x0c01e4dcu,
    0x794c0, 0x3c048004u,
    0x7985c, 0x94e20010u,
    0x79d58, 0x96020012u,
    0x79e64, 0x26060008u,
    0x82ed4, 0x96230000u,
    0x830f4, 0x3c058004u,
    0x705d8, 0x27bdffd8u, 0x908d8, 0x1e8b74, 7u,
    0,       0,
    0,       0,       0,
    0,       0,
    0x8da44, 0x51768, 0x8ba2006bu, 0x5179c, 0x9262000cu, false,
};

// Armored Core: Project Phantasma (SLUS-00670) — Mission & AC Test overlay.
constexpr Layout pp_mission = {
    pp_offsets,
    0x424e8, 0,       0x97a24, 0,       0,
    0x1e2de0, 16,     0x170,   0x7e2d0, 0x1e6500, 0x1e6540,
    0x7734c, 0x0c01dc30u,
    0x771ec, 0x244424e8u,
    0x7757c, 0x94e20010u,
    0x77a9c, 0x96020012u,
    0x77ba0, 0x96020012u,
    0x8092c, 0x3c02801eu,
    0x80be8, 0x96450220u,
    0x6e388, 0x27bdffd8u, 0x1ad2d8, 0x1d4334, 7u,
    0,       0,
    0,       0,       0,
    0,       0,
    0x8c124, 0x4fc8c, 0x02202021u, 0x4fcc0, 0x9262000cu, false,
};

// Armored Core: Project Phantasma (SLUS-00670) — Arena overlay.
constexpr Layout pp_arena = {
    pp_offsets,
    0x424e8, 0x3bd00, 0x956dc, 0x3bcf2, 0x1db830,
    0x1d1d20, 2,      0x170,   0x7e920, 0,        0x1dbab0,
    0x77668, 0x3c028004u,
    0x7716c, 0x8c44bd00u,
    0x77878, 0x94e20010u,
    0x77d94, 0x96020012u,
    0x77e98, 0x96020012u,
    0x841a8, 0x3c02801eu,
    0x84614, 0x8e24bd00u,
    0x6edc8, 0x27bdffd8u, 0x19f2e0, 0x1c633c, 7u,
    0x77270, 0x00802821u,
    0x77338, 0x8c837804u, 0xFFFFF6FFu,
    0x773c0, 0x00802821u,
    0x8c9b8, 0x50d08, 0x02202021u, 0x50d3c, 0x9282000cu, false,
};

// Armored Core: Master of Arena (SLUS-01030) — Mission & AC Test overlay.
constexpr Layout moa_mission = {
    moa_offsets,
    0x45198, 0,       0xa0dbc, 0,       0,
    0x1e7248, 16,     0x178,   0x86840, 0x1ea9e8, 0x1eaa28,
    0x7f5c8, 0x0c01fcd2u,
    0x7f468, 0x24445198u,
    0x7f7f8, 0x94e20010u,
    0x7fd18, 0x96020012u,
    0x7fe1c, 0x96020012u,
    0x88e78, 0x3c02801fu,
    0x89134, 0x96450218u,
    0x76284, 0x27bdffd8u, 0x1bfa58, 0x1dfabc, 5u,
    0,       0,
    0,       0,       0,
    0,       0,
    0x95428, 0x578c4, 0x24060008u, 0x578d0, 0x9262000cu, true,
};

// Armored Core: Master of Arena (SLUS-01030 Disc 1 Arena & SLUS-01081 Disc 2 EX Arena).
// Both discs ship the byte-identical Arena overlay.
constexpr uint32_t moa_arena_alt_controller = 0x889f8;
constexpr uint32_t moa_arena_movement = 0x278;
constexpr Layout moa_arena = {
    moa_offsets,
    0x45198, 0x3eaa0, 0x9efd4, 0x3ea92, 0x1e2728,
    0x1d8c08, 2,      0x178,   0x86e30, 0,        0x1e29c8,
    0x7f7fc, 0x3c028004u,
    0x7f314, 0x8c44eaa0u,
    0x7fa0c, 0x94e20010u,
    0x7ff28, 0x96020012u,
    0x8002c, 0x96020012u,
    0x8e1dc, 0x3c02801eu,
    0x8e648, 0x8e24eaa0u,
    0x76c34, 0x27bdffd8u, 0x1b1fc0, 0x1d2024, 5u,
    0x7f440, 0x00802821u,
    0x7f508, 0x8c837804u, 0x0000FFF6u,
    0x7f590, 0x00802821u,
    0x96d7c, 0x588c4, 0x24060008u, 0x588d0, 0x9282000cu, true,
};

struct Profile {
    const char* serial;
    const Layout* layouts[2];
    int count;
    uint32_t reticle_min_pc;
    uint32_t reticle_max_pc;
    uint32_t main_min_pc;
    uint32_t main_max_pc;
    bool has_replay;
};

constexpr Profile ac1_profile = {
    "SCUS-94182", {&ac1_mission, nullptr}, 1,
    0x51768u, 0x5179cu, 0x794c0u, 0x830f4u, false,
};

constexpr Profile pp_profile = {
    "SLUS-00670", {&pp_mission, &pp_arena}, 2,
    0x4fc8cu, 0x50d3cu, 0x7716cu, 0x84614u, true,
};

constexpr Profile moa_profile = {
    "SLUS-01030", {&moa_mission, &moa_arena}, 2,
    0x578c4u, 0x588d0u, 0x7f314u, 0x8e648u, true,
};

// Host-side AC6 control inputs sampled at 60 Hz / SDL events and consumed at game tick.
struct HostControls {
    bool prev_r3 = false;
    bool toggle_pending = false; // R3 rising edge or Middle Mouse click
    int lx = 0, ly = 0;          // left stick [-127, +127]: +lx right, +ly forward
    int rx = 0, ry = 0;          // latest right stick [-127, +127]: +rx right, +ry down
    int peak_rx = 0, peak_ry = 0;// peak right stick magnitude since last game tick
    float mouse_dx = 0.0f;       // accumulated mouse motion since last game tick
    float mouse_dy = 0.0f;
    uint32_t idle_vblanks = 0;   // 60 Hz pad samples elapsed since last on_tick (detects pause/load)

    void reset() {
        prev_r3 = false;
        toggle_pending = false;
        lx = ly = rx = ry = peak_rx = peak_ry = 0;
        mouse_dx = mouse_dy = 0.0f;
        idle_vblanks = 0;
    }

    void sample_pad(bool r3_pressed, bool select_pressed, const uint8_t axes[4]) {
        const bool r3 = r3_pressed && !select_pressed;
        if (r3 && !prev_r3) toggle_pending = true;
        prev_r3 = r3;
        lx = std::clamp(int(axes[0]) - 128, -127, 127);
        ly = std::clamp(128 - int(axes[1]), -127, 127);
        rx = std::clamp(int(axes[2]) - 128, -127, 127);
        ry = std::clamp(int(axes[3]) - 128, -127, 127);
        if (rx * rx + ry * ry > peak_rx * peak_rx + peak_ry * peak_ry) {
            peak_rx = rx;
            peak_ry = ry;
        }
        if (idle_vblanks < 1000u) ++idle_vblanks;
    }

    void note_middle_click() { toggle_pending = true; }
    void add_mouse_motion(float dx, float dy) { mouse_dx += dx; mouse_dy += dy; }
};

inline int wrap_s12(int a) {
    a &= 0xFFF;
    if (a >= 0x800) a -= 0x1000;
    return a;
}

inline int wrap_u12(int a) { return a & 0xFFF; }

struct Session {
    const Profile* profile = nullptr;
    const Layout* active_layout = nullptr;
    bool armed = false;
    int locked_slot = -1;
    int cam_yaw = 0;
    int cam_pitch = 0;
    int desired_yaw = 0;
    int desired_ac_pitch = 0;
    int desired_cam_pitch = 0;
    bool release_smoothing = false;
    int release_yaw_off = 0;
    int release_pitch_off = 0;
    bool stick_flick_armed = true;
    int switch_cooldown = 0;
    int no_target_push_frames = 0;
    float mouse_cancel_accum = 0.0f;
    int los_blocked_frames = 0;
    bool last_clear_recenter = false;
    bool live_tick_consumed = false;

    // Temporary in-flight reticle color tint (only active during the HUD targeting
    // frame's draw_polyline call, immediately restored at reticle_post_pc).
    bool reticle_tinted = false;
    uint32_t reticle_tinted_addr = 0;
    uint32_t reticle_orig_word = 0;

    // 1-to-1 sidecar for Arena replay determinism: while Hard Lock injects its
    // synthetic Turn/Pitch/Move buttons BEFORE the game's RLE replay recorder,
    // the anti-overshoot velocity clamps and recenter-cooldown clears also affect
    // AC facing and must replay identically on each tick.
    struct ReplayFrame {
        bool locked = false;
        bool clear_recenter = false;
        int16_t desired_yaw = 0;
        int16_t desired_ac_pitch = 0;
    };
    bool replay_recording = false;
    bool replay_log_has_locked = false;
    std::vector<ReplayFrame> replay_log;
    size_t replay_cursor = 0;
    ReplayFrame active_replay_frame{};
    static constexpr size_t kMaxReplayFrames = 65536;

    // Lighter shade of red for the octagonal targeting frame when Hard Lock is locked:
    // stock red is (160, 80, 50); light red (255, 120, 120) = 0x007878FF little-endian.
    static constexpr uint32_t kLockedReticleColor = 0x007878FFu;

    static constexpr double kPi = 3.14159265358979323846;
    static constexpr double kRadToPsx = 4096.0 / (2.0 * kPi);
    static constexpr double kPsxToRad = (2.0 * kPi) / 4096.0;
    static constexpr double kMinAcquireDist = 6000.0;
    static constexpr double kFallbackAcquireDist = 6000.0; // blade-only / no-radar builds
    static constexpr double kMaxAcquireDist = 18000.0;
    static constexpr double kMinKeepDist = 10000.0;        // generous AC6-style tether floor
    static constexpr double kMaxKeepDist = 20000.0;
    static constexpr double kKeepDistScale = 1.35;         // +35% hysteresis before range break
    static constexpr int kAcquireMaxYaw = 512;             // +-45 deg horizontal view cone
    static constexpr int kAcquireMaxPitch = 384;           // +-33.75 deg vertical view cone
    static constexpr int kSwitchMaxYaw = 640;              // +-56.25 deg horizontal switch cone
    static constexpr int kLosGraceFrames = 60;             // ~2.0s behind cover without radar
    static constexpr int kRadarLosGraceFrames = 300;       // ~10.0s behind cover within radar (AC6 Scan-alike)
    static constexpr int kAcPitchLimit = 0x300;            // +-67.5 deg (game clamp)
    static constexpr int kCamPitchLimit = 0x2E0;           // within +-0x320 game cam clamp
    static constexpr int kLockEngageGraceFrames = 6;       // ~0.20s post-R3 grace so clicking R3 never self-cancels
    static constexpr int kFlickThreshold = 52;             // ~41% right stick deflection for target switch
    static constexpr int kFlickReset = 26;                 // ~20% stick return to re-arm flick
    static constexpr int kCancelStickThreshold = 68;       // ~54% downward pull-back to cancel lock
    static constexpr double kCancelBackCos = 0.65;         // within ~49 deg of straight back/down
    static constexpr int kBreakFrames = 6;                 // ~0.20s sustained pull-back to cancel lock
    static constexpr float kMouseSwitchPx = 30.0f;         // deliberate mouse flick to switch targets
    static constexpr float kMouseCancelStepPx = 8.0f;      // minimum downward delta per tick to count toward cancel
    static constexpr float kMouseCancelDecayPx = 30.0f;    // rapid decay when not actively pulling mouse back
    static constexpr float kMouseBreakPx = 110.0f;         // accumulated downward pull-back to cancel lock
    static constexpr uint32_t kPauseStaleVblanks = 20u;    // ~0.33s gap indicates pause/load

    void restore_reticle_color(uint8_t* m) {
        if (reticle_tinted) {
            if (m && reticle_tinted_addr + 4u <= 0x200000u)
                put_u32(m, reticle_tinted_addr, reticle_orig_word);
            reticle_tinted = false;
            reticle_tinted_addr = 0;
            reticle_orig_word = 0;
        }
    }

    void reset_live(uint8_t* m = nullptr) {
        restore_reticle_color(m);
        armed = false;
        locked_slot = -1;
        cam_yaw = cam_pitch = 0;
        desired_yaw = desired_ac_pitch = desired_cam_pitch = 0;
        release_smoothing = false;
        release_yaw_off = release_pitch_off = 0;
        stick_flick_armed = true;
        switch_cooldown = 0;
        no_target_push_frames = 0;
        mouse_cancel_accum = 0.0f;
        los_blocked_frames = 0;
        last_clear_recenter = false;
        live_tick_consumed = false;
        active_replay_frame = {};
    }

    void reset(uint8_t* m = nullptr) {
        active_layout = nullptr;
        reset_live(m);
        replay_recording = false;
        replay_log_has_locked = false;
        replay_log.clear();
        replay_cursor = 0;
    }

    bool has_replay_log() const { return replay_log_has_locked && !replay_log.empty(); }

    bool is_locked() const { return armed && locked_slot >= 0; }
    bool is_camera_divorced(const uint8_t* mem) const {
        if (!is_locked() || !active_layout || !mem) return false;
        int16_t ac_yaw = 0;
        std::memcpy(&ac_yaw, mem + active_layout->actor_base + 18, 2);
        return std::abs(wrap_s12(cam_yaw - ac_yaw)) > 256;
    }

    static uint32_t u32(const uint8_t* m, uint32_t a) {
        uint32_t v; std::memcpy(&v, m + a, 4); return v;
    }
    static uint16_t u16(const uint8_t* m, uint32_t a) {
        uint16_t v; std::memcpy(&v, m + a, 2); return v;
    }
    static int16_t s16(const uint8_t* m, uint32_t a) {
        int16_t v; std::memcpy(&v, m + a, 2); return v;
    }
    static void put_u32(uint8_t* m, uint32_t a, uint32_t v) {
        std::memcpy(m + a, &v, 4);
    }
    static void put_u16(uint8_t* m, uint32_t a, uint16_t v) {
        std::memcpy(m + a, &v, 2);
    }
    static void put_s16(uint8_t* m, uint32_t a, int16_t v) {
        std::memcpy(m + a, &v, 2);
    }

    static uint32_t read_input(const Layout& l, const uint8_t* m) {
        return l.off.input_is_u16 ? uint32_t(u16(m, l.state + l.off.input))
                                  : u32(m, l.state + l.off.input);
    }

    static void write_input(const Layout& l, uint8_t* m, uint32_t v) {
        if (l.off.input_is_u16) put_u16(m, l.state + l.off.input, uint16_t(v));
        else put_u32(m, l.state + l.off.input, v);
    }

    static bool overlay_valid(const Layout& l, const uint8_t* m) {
        if (u32(m, l.tick_pc) != l.tick_insn) return false;
        if (u32(m, l.cam3p_pc) != l.cam3p_insn) return false;
        if (u32(m, l.actor_base) == 0) return false;
        if (u32(m, l.actor_base + l.off.actor_ctrl) != (0x80000000u | l.controller_pc)) return false;
        return true;
    }

    // Four-leg and tank players share an alternate Arena routine. Check
    // slot zero's owner and movement type before accepting it for input.
    // Keep overlay_valid strict for model ownership and unrelated features.
    static bool control_overlay_valid(const Layout& l, const uint8_t* m) {
        if (overlay_valid(l, m)) return true;
        if (l.controller_pc != moa_arena.controller_pc ||
            l.actor_base != moa_arena.actor_base || l.tick_pc != moa_arena.tick_pc ||
            l.state != moa_arena.state)
            return false;
        const auto movement = m[l.state + moa_arena_movement];
        if (movement != 1 && movement != 2) return false;
        constexpr uint32_t owner = 0x1d8bb0;
        if (u32(m, l.actor_base) != (0x80000000u | owner) || u16(m, owner + 10) != 0 ||
            (m[l.actor_base + 0x36] & 7) != 1)
            return false;
        auto alternate = l;
        alternate.controller_pc = moa_arena_alt_controller;
        return overlay_valid(alternate, m);
    }

    static bool is_p1_active(const Layout& l, const uint8_t* m) {
        if (!l.active_state_ptr) return true;
        return u32(m, l.active_state_ptr) == (0x80000000u | l.state);
    }

    static bool can_lock_now(const Layout& l, const uint8_t* m) {
        if (u32(m, l.lock_flags) & 0x2400u) return false;
        if (l.replay_flag && m[l.replay_flag] != 0) return false;
        if (l.cam_mode_addr && u32(m, l.cam_mode_addr) != 0) return false;
        if (u16(m, l.state + l.off.alive) == 0) return false;
        if (u16(m, l.actor_base + l.off.actor_ap) == 0) return false; // player dead
        return true;
    }

    struct TargetInfo {
        int slot;
        double dist;
        double horiz;
        int yaw;
        int pitch;
    };

    static bool vis_mask_visible(const Layout& l, const uint8_t* m, int slot) {
        if (!l.vis_mask) return true;
        const uint32_t ta = l.actor_base + uint32_t(slot) * l.actor_stride;
        const uint16_t bit = u16(m, ta + 0x16);
        if (bit >= 256) return false;
        const uint32_t mask = u32(m, l.vis_mask + (uint32_t(bit >> 5) << 2));
        return (mask & (1u << (bit & 31u))) != 0;
    }

    static bool inspect_target(const Layout& l, const uint8_t* m, int slot,
                               double max_dist, TargetInfo& out,
                               bool check_vis_mask = true) {
        if (slot < 1 || slot >= int(l.actor_count)) return false;
        const uint32_t pa = l.actor_base;
        const uint32_t ta = l.actor_base + uint32_t(slot) * l.actor_stride;
        if (u32(m, ta) == 0) return false;
        const uint16_t p_team = u16(m, pa + 0x36) & 7u;
        const uint16_t t_team = u16(m, ta + 0x36) & 7u;
        if (t_team == p_team) return false;
        const uint16_t excl = uint16_t(u16(m, l.state + l.off.excl) | 0x10u);
        if (u16(m, ta + 0x38) & excl) return false;
        const uint16_t t_ap = u16(m, ta + l.off.actor_ap);
        const uint16_t t_max_ap = u16(m, ta + l.off.actor_ap + 2u);
        if (t_max_ap > 0 && t_ap == 0) return false; // destroyed / dying enemy
        if (check_vis_mask && !vis_mask_visible(l, m, slot)) return false;
        const double px = double(s16(m, pa + 8));
        const double ph = double(u16(m, pa + l.off.actor_height));
        const double py = double(s16(m, pa + 10)) - ph + std::floor(ph / 8.0);
        const double pz = double(s16(m, pa + 12));

        const double tx = double(s16(m, ta + 8));
        const double th = double(u16(m, ta + l.off.actor_height));
        const double ty = double(s16(m, ta + 10)) - std::floor(th / 2.0);
        const double tz = double(s16(m, ta + 12));

        const double dx = tx - px;
        const double dy = ty - py;
        const double dz = tz - pz;
        const double horiz = std::hypot(dx, dz);
        const double dist = std::hypot(horiz, dy);
        if (dist > max_dist) return false;

        out.slot = slot;
        out.dist = dist;
        out.horiz = horiz;
        out.yaw = wrap_u12(-int(std::lround(std::atan2(dx, dz) * kRadToPsx)));
        out.pitch = int(std::lround(std::atan2(dy, std::max(horiz, 1.0)) * kRadToPsx));
        return true;
    }

    // Derives AC6-style maximum lock distance from the player's equipped AC stats:
    //   - Equipped FCS/weapon lock range (state + wtab + slot*wtab_stride + 20)
    //   - Equipped Head/Back Radar range (state + radar)
    static double acquire_range(const Layout& l, const uint8_t* m) {
        int best_fcs = 0;
        const int wcnt = std::min<int>(m[l.state + l.off.wcnt], 8);
        for (int i = 0; i < wcnt; ++i) {
            const int d = s16(m, l.state + l.off.wtab + uint32_t(i) * l.off.wtab_stride + 20u);
            if (d > best_fcs) best_fcs = d;
        }
        const int radar = int(u16(m, l.state + l.off.radar));
        const int best = std::max(best_fcs, radar);
        if (best <= 0) return kFallbackAcquireDist;
        return std::clamp(double(best), kMinAcquireDist, kMaxAcquireDist);
    }

    static double keep_range(const Layout& l, const uint8_t* m) {
        return std::clamp(std::max(acquire_range(l, m) * kKeepDistScale, kMinKeepDist),
                          kMinKeepDist, kMaxKeepDist);
    }

    // AC6 Scan-alike cover persistence: when the locked opponent stays within
    // equipped Head/Back Radar range, Hard Lock persists through walls/cover
    // for kRadarLosGraceFrames (~10s), otherwise kLosGraceFrames (~2s).
    static int los_grace_frames(const Layout& l, const uint8_t* m, double target_dist) {
        const double radar = double(u16(m, l.state + l.off.radar));
        if (radar > 0.0 && target_dist <= radar * kKeepDistScale)
            return kRadarLosGraceFrames;
        return kLosGraceFrames;
    }

    // Pure read-only sandboxed evaluator for the game's native 3D collision raycast.
    // Never mutates guest RAM or runtime state.
    static bool raycast_segment_clear(const Layout& l, const uint8_t* m,
                                      int32_t x0, int32_t y0, int32_t z0,
                                      int32_t x1, int32_t y1, int32_t z1) {
        if (!l.raycast_pc || u32(m, l.raycast_pc) != l.raycast_insn) return true;

        uint8_t sp_pad[1024]{};
        uint8_t vstack[1024]{};
        uint8_t cursor[32]{};
        uint8_t hit_buf[16]{};
        if (l.raycast_cursor && l.raycast_cursor + 32u <= 0x200000u)
            std::memcpy(cursor, m + l.raycast_cursor, 32);
        if (l.raycast_hit_buf && l.raycast_hit_buf + 16u <= 0x200000u)
            std::memcpy(hit_buf, m + l.raycast_hit_buf, 16);

        static constexpr uint32_t kVStackBase = 0x807F0000u;
        static constexpr uint32_t kSegAddr    = kVStackBase + 0x3C0u;
        static constexpr uint32_t kHitOutAddr = kVStackBase + 0x3D8u;
        static constexpr uint32_t kSentinelRa = 0x807FFF00u;

        const int32_t seg[6] = {x0, y0, z0, x1, y1, z1};
        std::memcpy(vstack + 0x3C0u, seg, sizeof(seg));

        bool aborted = false;
        auto resolve_ro = [&](uint32_t addr, uint32_t sz) -> const uint8_t* {
            if (addr >= 0x1F800000u && addr - 0x1F800000u + sz <= 1024u)
                return sp_pad + (addr - 0x1F800000u);
            if (addr >= kVStackBase && addr - kVStackBase + sz <= 1024u)
                return vstack + (addr - kVStackBase);
            const uint32_t phys = addr & 0x1FFFFFFFu;
            if (l.raycast_cursor && phys >= l.raycast_cursor &&
                phys - l.raycast_cursor + sz <= 32u)
                return cursor + (phys - l.raycast_cursor);
            if (l.raycast_hit_buf && phys >= l.raycast_hit_buf &&
                phys - l.raycast_hit_buf + sz <= 16u)
                return hit_buf + (phys - l.raycast_hit_buf);
            if (phys + sz <= 0x200000u) return m + phys;
            aborted = true;
            return nullptr;
        };
        auto resolve_rw = [&](uint32_t addr, uint32_t sz) -> uint8_t* {
            if (addr >= 0x1F800000u && addr - 0x1F800000u + sz <= 1024u)
                return sp_pad + (addr - 0x1F800000u);
            if (addr >= kVStackBase && addr - kVStackBase + sz <= 1024u)
                return vstack + (addr - kVStackBase);
            const uint32_t phys = addr & 0x1FFFFFFFu;
            if (l.raycast_cursor && phys >= l.raycast_cursor &&
                phys - l.raycast_cursor + sz <= 32u)
                return cursor + (phys - l.raycast_cursor);
            if (l.raycast_hit_buf && phys >= l.raycast_hit_buf &&
                phys - l.raycast_hit_buf + sz <= 16u)
                return hit_buf + (phys - l.raycast_hit_buf);
            aborted = true;
            return nullptr;
        };
        auto r8  = [&](uint32_t a) -> uint8_t  { auto* p = resolve_ro(a, 1); return p ? *p : 0; };
        auto r16 = [&](uint32_t a) -> uint16_t { auto* p = resolve_ro(a, 2); uint16_t v = 0; if (p) std::memcpy(&v, p, 2); return v; };
        auto r32 = [&](uint32_t a) -> uint32_t { auto* p = resolve_ro(a, 4); uint32_t v = 0; if (p) std::memcpy(&v, p, 4); return v; };
        auto w8  = [&](uint32_t a, uint8_t v)  { if (auto* p = resolve_rw(a, 1)) *p = v; };
        auto w16 = [&](uint32_t a, uint16_t v) { if (auto* p = resolve_rw(a, 2)) std::memcpy(p, &v, 2); };
        auto w32 = [&](uint32_t a, uint32_t v) { if (auto* p = resolve_rw(a, 4)) std::memcpy(p, &v, 4); };

        uint32_t r[32]{};
        uint32_t hi = 0, lo = 0;
        uint32_t gte[32]{};
        r[4]  = kSegAddr;
        r[5]  = kHitOutAddr;
        r[6]  = l.raycast_mask ? l.raycast_mask : 7u;
        r[29] = kVStackBase + 0x3B0u;
        r[31] = kSentinelRa;

        uint32_t pc = 0x80000000u | l.raycast_pc;
        uint32_t next_pc = pc + 4u;
        int ld_reg = 0;
        uint32_t ld_val = 0;

        for (int steps = 0; steps < 250000 && !aborted; ++steps) {
            if (pc == kSentinelRa) break;
            const uint32_t pphys = pc & 0x1FFFFFFFu;
            if (pphys + 4u > 0x200000u) { aborted = true; break; }
            const uint32_t insn = u32(m, pphys);
            const uint32_t cur_pc = pc;
            pc = next_pc;
            next_pc = pc + 4u;

            const uint32_t op = insn >> 26;
            const int rs = int((insn >> 21) & 31u);
            const int rt = int((insn >> 16) & 31u);
            const int rd = int((insn >> 11) & 31u);
            const uint32_t sh = (insn >> 6) & 31u;
            const uint32_t fn = insn & 63u;
            const uint16_t imm = uint16_t(insn & 0xFFFFu);
            const int32_t simm = int16_t(imm);

            int sync_dst = 0;
            uint32_t sync_val = 0;
            int new_ld_reg = 0;
            uint32_t new_ld_val = 0;
            auto set_sync = [&](int reg, uint32_t v) { sync_dst = reg; sync_val = v; };
            auto set_load = [&](int reg, uint32_t v) { new_ld_reg = reg; new_ld_val = v; };

            switch (op) {
            case 0x00: // SPECIAL
                switch (fn) {
                case 0x00: set_sync(rd, r[rt] << sh); break;
                case 0x02: set_sync(rd, r[rt] >> sh); break;
                case 0x03: set_sync(rd, uint32_t(int32_t(r[rt]) >> sh)); break;
                case 0x04: set_sync(rd, r[rt] << (r[rs] & 31u)); break;
                case 0x06: set_sync(rd, r[rt] >> (r[rs] & 31u)); break;
                case 0x07: set_sync(rd, uint32_t(int32_t(r[rt]) >> (r[rs] & 31u))); break;
                case 0x08: next_pc = r[rs]; break;
                case 0x09: set_sync(rd, cur_pc + 8u); next_pc = r[rs]; break;
                case 0x10: set_sync(rd, hi); break;
                case 0x12: set_sync(rd, lo); break;
                case 0x18: {
                    const int64_t p = int64_t(int32_t(r[rs])) * int64_t(int32_t(r[rt]));
                    lo = uint32_t(p); hi = uint32_t(uint64_t(p) >> 32);
                    break;
                }
                case 0x19: {
                    const uint64_t p = uint64_t(r[rs]) * uint64_t(r[rt]);
                    lo = uint32_t(p); hi = uint32_t(p >> 32);
                    break;
                }
                case 0x1a: {
                    const int32_t a = int32_t(r[rs]), b = int32_t(r[rt]);
                    if (b == 0) { lo = a < 0 ? 1u : 0xFFFFFFFFu; hi = uint32_t(a); }
                    else if (a == INT32_MIN && b == -1) { lo = 0x80000000u; hi = 0; }
                    else { lo = uint32_t(a / b); hi = uint32_t(a % b); }
                    break;
                }
                case 0x1b: {
                    const uint32_t a = r[rs], b = r[rt];
                    if (b == 0) { lo = 0xFFFFFFFFu; hi = a; }
                    else { lo = a / b; hi = a % b; }
                    break;
                }
                case 0x20: case 0x21: set_sync(rd, r[rs] + r[rt]); break;
                case 0x22: case 0x23: set_sync(rd, r[rs] - r[rt]); break;
                case 0x24: set_sync(rd, r[rs] & r[rt]); break;
                case 0x25: set_sync(rd, r[rs] | r[rt]); break;
                case 0x26: set_sync(rd, r[rs] ^ r[rt]); break;
                case 0x27: set_sync(rd, ~(r[rs] | r[rt])); break;
                case 0x2a: set_sync(rd, int32_t(r[rs]) < int32_t(r[rt]) ? 1u : 0u); break;
                case 0x2b: set_sync(rd, r[rs] < r[rt] ? 1u : 0u); break;
                default: aborted = true; break;
                }
                break;
            case 0x01: // REGIMM
                if (rt == 0x00) { if (int32_t(r[rs]) < 0) next_pc = cur_pc + 4u + uint32_t(simm << 2); }
                else if (rt == 0x01) { if (int32_t(r[rs]) >= 0) next_pc = cur_pc + 4u + uint32_t(simm << 2); }
                else aborted = true;
                break;
            case 0x02: next_pc = (pc & 0xF0000000u) | ((insn & 0x3FFFFFFu) << 2); break;
            case 0x03: set_sync(31, cur_pc + 8u); next_pc = (pc & 0xF0000000u) | ((insn & 0x3FFFFFFu) << 2); break;
            case 0x04: if (r[rs] == r[rt]) next_pc = cur_pc + 4u + uint32_t(simm << 2); break;
            case 0x05: if (r[rs] != r[rt]) next_pc = cur_pc + 4u + uint32_t(simm << 2); break;
            case 0x06: if (int32_t(r[rs]) <= 0) next_pc = cur_pc + 4u + uint32_t(simm << 2); break;
            case 0x07: if (int32_t(r[rs]) > 0) next_pc = cur_pc + 4u + uint32_t(simm << 2); break;
            case 0x08: case 0x09: set_sync(rt, r[rs] + uint32_t(simm)); break;
            case 0x0a: set_sync(rt, int32_t(r[rs]) < simm ? 1u : 0u); break;
            case 0x0b: set_sync(rt, r[rs] < uint32_t(simm) ? 1u : 0u); break;
            case 0x0c: set_sync(rt, r[rs] & uint32_t(imm)); break;
            case 0x0d: set_sync(rt, r[rs] | uint32_t(imm)); break;
            case 0x0e: set_sync(rt, r[rs] ^ uint32_t(imm)); break;
            case 0x0f: set_sync(rt, uint32_t(imm) << 16); break;
            case 0x12: // COP2 (GTE: MTC2 + NCLIP)
                if ((insn & (1u << 25)) != 0) {
                    if ((insn & 0x3Fu) == 0x06u) { // NCLIP
                        const int64_t sx0 = int16_t(gte[12] & 0xFFFFu), sy0 = int16_t((gte[12] >> 16) & 0xFFFFu);
                        const int64_t sx1 = int16_t(gte[13] & 0xFFFFu), sy1 = int16_t((gte[13] >> 16) & 0xFFFFu);
                        const int64_t sx2 = int16_t(gte[14] & 0xFFFFu), sy2 = int16_t((gte[14] >> 16) & 0xFFFFu);
                        const int64_t mac0 = sx0 * sy1 + sx1 * sy2 + sx2 * sy0
                                           - sx0 * sy2 - sx1 * sy0 - sx2 * sy1;
                        gte[24] = uint32_t(int32_t(mac0));
                    } else aborted = true;
                } else if (rs == 0x04) { // MTC2
                    gte[rd] = r[rt];
                } else aborted = true;
                break;
            case 0x20: set_load(rt, uint32_t(int32_t(int8_t(r8(r[rs] + uint32_t(simm)))))); break;
            case 0x21: set_load(rt, uint32_t(int32_t(int16_t(r16(r[rs] + uint32_t(simm)))))); break;
            case 0x22: { // LWL
                const uint32_t a = r[rs] + uint32_t(simm);
                const uint32_t shb = (a & 3u) * 8u;
                const uint32_t cur = (rt == ld_reg) ? ld_val : r[rt];
                const uint32_t memv = r32(a & ~3u);
                const uint32_t mask = 0x00FFFFFFu >> shb;
                set_load(rt, (cur & mask) | (memv << (24u - shb)));
                break;
            }
            case 0x23: set_load(rt, r32(r[rs] + uint32_t(simm))); break;
            case 0x24: set_load(rt, uint32_t(r8(r[rs] + uint32_t(simm)))); break;
            case 0x25: set_load(rt, uint32_t(r16(r[rs] + uint32_t(simm)))); break;
            case 0x26: { // LWR
                const uint32_t a = r[rs] + uint32_t(simm);
                const uint32_t shb = (a & 3u) * 8u;
                const uint32_t cur = (rt == ld_reg) ? ld_val : r[rt];
                const uint32_t memv = r32(a & ~3u);
                const uint32_t mask = shb == 0u ? 0u : (0xFFFFFFFFu << (32u - shb));
                set_load(rt, (cur & mask) | (memv >> shb));
                break;
            }
            case 0x28: w8(r[rs] + uint32_t(simm), uint8_t(r[rt])); break;
            case 0x29: w16(r[rs] + uint32_t(simm), uint16_t(r[rt])); break;
            case 0x2a: { // SWL
                const uint32_t a = r[rs] + uint32_t(simm);
                const uint32_t shb = (a & 3u) * 8u;
                const uint32_t memv = r32(a & ~3u);
                const uint32_t mask = shb == 24u ? 0u : (0xFFFFFFFFu << (shb + 8u));
                w32(a & ~3u, (memv & mask) | (r[rt] >> (24u - shb)));
                break;
            }
            case 0x2b: w32(r[rs] + uint32_t(simm), r[rt]); break;
            case 0x2e: { // SWR
                const uint32_t a = r[rs] + uint32_t(simm);
                const uint32_t shb = (a & 3u) * 8u;
                const uint32_t memv = r32(a & ~3u);
                const uint32_t mask = shb == 0u ? 0u : (0xFFFFFFFFu >> (32u - shb));
                w32(a & ~3u, (memv & mask) | (r[rt] << shb));
                break;
            }
            case 0x3a: w32(r[rs] + uint32_t(simm), gte[rt]); break; // SWC2
            default: aborted = true; break;
            }

            if (ld_reg != 0) r[ld_reg] = ld_val;
            if (sync_dst != 0) r[sync_dst] = sync_val;
            ld_reg = new_ld_reg;
            ld_val = new_ld_val;
            r[0] = 0;
        }
        if (ld_reg != 0) r[ld_reg] = ld_val;
        if (aborted || pc != kSentinelRa) return true; // fail-safe clear if unexpected

        const uint32_t hit = r[2]; // v0
        if (hit == 0u) return true;
        const uint32_t face = r32(hit + 4u);
        if (aborted || face < 0x80000000u) return false;
        const int16_t ftype = int16_t(r16(face + 6u));
        return !aborted && ftype == 0x30; // 0x30 = pass-through/transparent face
    }

    static bool has_los(const Layout& l, const uint8_t* m, int slot) {
        const uint32_t pa = l.actor_base;
        const uint32_t ta = l.actor_base + uint32_t(slot) * l.actor_stride;
        const int32_t px = s16(m, pa + 8);
        const int32_t ph = int32_t(u16(m, pa + l.off.actor_height));
        const int32_t py = int32_t(s16(m, pa + 10)) - ph + (ph / 8);
        const int32_t pz = s16(m, pa + 12);

        const int32_t tx = s16(m, ta + 8);
        const int32_t th = int32_t(u16(m, ta + l.off.actor_height));
        const int32_t ty_base = s16(m, ta + 10);
        const int32_t tz = s16(m, ta + 12);

        const int32_t ty_mid = ty_base - th / 2;
        if (raycast_segment_clear(l, m, px, py, pz, tx, ty_mid, tz))
            return true;
        // Also accept upper torso/head peeking over a low ridge or crest.
        if (th >= 40 && raycast_segment_clear(l, m, px, py, pz, tx, ty_base - (th * 7) / 8, tz))
            return true;
        // Also accept left/right shoulder edges peeking past a thin pillar or tree trunk.
        const double dx = double(tx - px);
        const double dz = double(tz - pz);
        const double horiz = std::hypot(dx, dz);
        if (horiz >= 120.0) {
            const int32_t side = std::clamp(th / 3, 24, 56);
            const int32_t ox = int32_t(std::lround((-dz / horiz) * double(side)));
            const int32_t oz = int32_t(std::lround((dx / horiz) * double(side)));
            if (raycast_segment_clear(l, m, px, py, pz, tx + ox, ty_mid, tz + oz))
                return true;
            if (raycast_segment_clear(l, m, px, py, pz, tx - ox, ty_mid, tz - oz))
                return true;
        }
        return false;
    }

    static bool in_view_cone(int ref_yaw, int ref_pitch, const TargetInfo& ti,
                             int max_yaw = kAcquireMaxYaw,
                             int max_pitch = kAcquireMaxPitch) {
        return std::abs(wrap_s12(ti.yaw - ref_yaw)) <= max_yaw &&
               std::abs(ti.pitch - ref_pitch) <= max_pitch;
    }

    int find_best_target(const Layout& l, const uint8_t* m, int ref_yaw, int ref_pitch,
                         bool prefer_fcs) const {
        const double max_dist = acquire_range(l, m);
        if (prefer_fcs) {
            const uint32_t fcs_ptr = u32(m, l.state + l.off.fcs_ptr);
            if (fcs_ptr >= 0x80000000u && (fcs_ptr & 0x1FFFFFu) + 4 <= 0x200000u) {
                const uint32_t target_actor = u32(m, fcs_ptr & 0x1FFFFFu);
                const uint32_t base_va = 0x80000000u | l.actor_base;
                if (target_actor > base_va) {
                    const uint32_t diff = target_actor - base_va;
                    if (diff % l.actor_stride == 0) {
                        const int slot = int(diff / l.actor_stride);
                        TargetInfo ti{};
                        if (inspect_target(l, m, slot, max_dist, ti) &&
                            in_view_cone(ref_yaw, ref_pitch, ti) &&
                            has_los(l, m, slot))
                            return slot;
                    }
                }
            }
        }
        int best = -1;
        double best_score = 1e30;
        for (int i = 1; i < int(l.actor_count); ++i) {
            TargetInfo ti{};
            if (!inspect_target(l, m, i, max_dist, ti)) continue;
            if (!in_view_cone(ref_yaw, ref_pitch, ti)) continue;
            if (!has_los(l, m, i)) continue;
            const double dyaw = double(wrap_s12(ti.yaw - ref_yaw));
            const double dpitch = double(ti.pitch - ref_pitch);
            const double ang = std::hypot(dyaw, dpitch);
            // Prioritize targets closest to current aim, lightly weighted by distance.
            const double score = ang + ti.dist * 0.04;
            if (score < best_score) {
                best_score = score;
                best = i;
            }
        }
        return best;
    }

    int find_switch_target(const Layout& l, const uint8_t* m, const TargetInfo& cur,
                           double fx, double fy) const {
        const double fmag = std::hypot(fx, fy);
        if (fmag < 1e-3) return -1;
        const double nx = fx / fmag; // +right
        const double ny = fy / fmag; // +down
        const double max_dist = acquire_range(l, m);
        int best = -1;
        double best_score = 1e30;
        for (int i = 1; i < int(l.actor_count); ++i) {
            if (i == cur.slot) continue;
            TargetInfo ti{};
            if (!inspect_target(l, m, i, max_dist, ti)) continue;
            if (!in_view_cone(cam_yaw, cam_pitch, ti, kSwitchMaxYaw, kAcquireMaxPitch)) continue;
            if (!has_los(l, m, i)) continue;
            // +yaw is screen-left, so screen-right = -dyaw; +pitch is screen-down.
            const double sx = -double(wrap_s12(ti.yaw - cur.yaw));
            const double sy = double(ti.pitch - cur.pitch);
            const double smag = std::hypot(sx, sy);
            if (smag < 8.0) continue;
            const double dot = (sx * nx + sy * ny) / smag;
            if (dot < 0.35) continue;
            const double score = smag * (1.5 - 0.5 * dot) + ti.dist * 0.02;
            if (score < best_score) {
                best_score = score;
                best = i;
            }
        }
        return best;
    }

    void release_lock(const Layout& l, uint8_t* m) {
        restore_reticle_color(m);
        if (locked_slot >= 0) {
            const int ac_yaw = s16(m, l.actor_base + 18);
            const int ac_pitch = s16(m, l.state + l.off.pitch);
            release_yaw_off = wrap_s12(cam_yaw - ac_yaw);
            release_pitch_off = wrap_s12(cam_pitch - ac_pitch);
            release_smoothing = (release_yaw_off != 0 || release_pitch_off != 0);
        }
        armed = false;
        locked_slot = -1;
        no_target_push_frames = 0;
        mouse_cancel_accum = 0.0f;
        switch_cooldown = 0;
        los_blocked_frames = 0;
    }

    void on_tick(const Layout& l, uint8_t* m, HostControls& hc) {
        restore_reticle_color(m);
        last_clear_recenter = false;
        if (active_layout != &l) {
            if (l.replay_flag == 0) {
                reset(m);
            } else {
                reset_live(m);
            }
            active_layout = &l;
            // Discard any stale clicks or cursor motion accumulated in menus/loading.
            hc.toggle_pending = false;
            hc.peak_rx = hc.rx;
            hc.peak_ry = hc.ry;
            hc.mouse_dx = hc.mouse_dy = 0.0f;
            hc.idle_vblanks = 0;
            return;
        }
        const bool stale_gap = hc.idle_vblanks > kPauseStaleVblanks;
        hc.idle_vblanks = 0;
        const bool toggle = !stale_gap && hc.toggle_pending;
        hc.toggle_pending = false;
        const int prx = stale_gap ? 0 : hc.peak_rx;
        const int pry = stale_gap ? 0 : hc.peak_ry;
        hc.peak_rx = hc.rx;
        hc.peak_ry = hc.ry;
        const float mdx = stale_gap ? 0.0f : hc.mouse_dx;
        const float mdy = stale_gap ? 0.0f : hc.mouse_dy;
        hc.mouse_dx = hc.mouse_dy = 0.0f;

        if (!can_lock_now(l, m)) {
            reset_live(m);
            return;
        }

        const int ac_yaw = s16(m, l.actor_base + 18);
        const int ac_pitch = s16(m, l.state + l.off.pitch);
        const int cur_cam_yaw = wrap_u12(ac_yaw + wrap_s12(s16(m, l.cam_struct + 46)));
        const int cur_cam_pitch = std::clamp(ac_pitch + wrap_s12(s16(m, l.cam_struct + 44)),
                                             -kCamPitchLimit, kCamPitchLimit);

        bool just_locked = false;
        if (toggle) {
            if (armed) {
                release_lock(l, m);
            } else {
                const int slot = find_best_target(l, m, cur_cam_yaw, cur_cam_pitch, true);
                if (slot >= 0) {
                    armed = true;
                    locked_slot = slot;
                    cam_yaw = cur_cam_yaw;
                    cam_pitch = cur_cam_pitch;
                    release_smoothing = false;
                    // Post-engage grace prevents clicking R3 with a tilted thumb or
                    // Middle Mouse with slight hand jitter from immediately switching/canceling.
                    const double cur_stick = std::hypot(double(hc.rx), double(hc.ry));
                    stick_flick_armed = (cur_stick < kFlickReset);
                    switch_cooldown = kLockEngageGraceFrames;
                    no_target_push_frames = 0;
                    mouse_cancel_accum = 0.0f;
                    los_blocked_frames = 0;
                    just_locked = true;
                }
            }
        }

        if (!armed) {
            if (release_smoothing) {
                auto decay = [](int& v, int step) {
                    if (v > step) v -= step;
                    else if (v < -step) v += step;
                    else v = 0;
                };
                decay(release_yaw_off, 128);
                decay(release_pitch_off, 96);
                if (release_yaw_off == 0 && release_pitch_off == 0)
                    release_smoothing = false;
            }
            return;
        }

        const double max_keep = keep_range(l, m);
        const double max_acq = acquire_range(l, m);
        TargetInfo cur{};
        // Do not drop lock on frame 1 from a Mission vis_mask portal flicker;
        // treat temporary room-visibility loss as cover occlusion instead.
        if (!inspect_target(l, m, locked_slot, 1e9, cur, /*check_vis_mask=*/false)) {
            // Locked target died or became untargetable -> auto-reacquire next visible enemy.
            const int next = find_best_target(l, m, cam_yaw, cam_pitch, false);
            if (next >= 0 && inspect_target(l, m, next, max_acq, cur)) {
                locked_slot = next;
                switch_cooldown = 6;
                no_target_push_frames = 0;
                mouse_cancel_accum = 0.0f;
                los_blocked_frames = 0;
            } else {
                release_lock(l, m);
                return;
            }
        } else if (cur.dist > max_keep) {
            // Target escaped past keep tether distance -> break lock.
            release_lock(l, m);
            return;
        } else if (!vis_mask_visible(l, m, locked_slot) || !has_los(l, m, locked_slot)) {
            const int grace = los_grace_frames(l, m, cur.dist);
            if (++los_blocked_frames >= grace) {
                release_lock(l, m);
                return;
            }
        } else {
            los_blocked_frames = 0;
        }

        // AC6 right-stick / mouse target switching + pull-back to cancel lock.
        if (!just_locked) {
            if (switch_cooldown > 0) --switch_cooldown;
            const double peak_stick_mag = std::hypot(double(prx), double(pry));
            const double live_stick_mag = std::hypot(double(hc.rx), double(hc.ry));
            const double mouse_mag = std::hypot(double(mdx), double(mdy));
            if (live_stick_mag < kFlickReset)
                stick_flick_armed = true;

            const bool stick_flick = stick_flick_armed && peak_stick_mag >= kFlickThreshold;
            const bool mouse_flick = mouse_mag >= kMouseSwitchPx;
            bool switched = false;
            if (switch_cooldown == 0 && (stick_flick || mouse_flick)) {
                const double fx = stick_flick ? double(prx) : double(mdx);
                const double fy = stick_flick ? double(pry) : double(mdy);
                const int next = find_switch_target(l, m, cur, fx, fy);
                if (next >= 0 && inspect_target(l, m, next, max_acq, cur)) {
                    locked_slot = next;
                    switch_cooldown = 10;
                    stick_flick_armed = false;
                    no_target_push_frames = 0;
                    mouse_cancel_accum = 0.0f;
                    los_blocked_frames = 0;
                    switched = true;
                }
            }
            if (!switched && switch_cooldown == 0) {
                // Pulling right stick back/down (+ry) cancels hard lock; left/right/up
                // nudges without a switch target do not accidentally drop lock.
                const bool stick_pull_back =
                    hc.ry > 0 && live_stick_mag >= kCancelStickThreshold &&
                    (double(hc.ry) / live_stick_mag) >= kCancelBackCos;
                if (stick_pull_back) {
                    if (++no_target_push_frames >= kBreakFrames) {
                        release_lock(l, m);
                        return;
                    }
                } else {
                    no_target_push_frames = 0;
                }

                // Pulling mouse back/down (+mdy) cancels hard lock; sideways jitter or
                // small bumps decay quickly and never break lock.
                const bool mouse_pull_back =
                    mdy >= kMouseCancelStepPx && mouse_mag > 0.0 &&
                    (double(mdy) / mouse_mag) >= kCancelBackCos;
                if (mouse_pull_back) {
                    mouse_cancel_accum += mdy;
                    if (mouse_cancel_accum >= kMouseBreakPx) {
                        release_lock(l, m);
                        return;
                    }
                } else if (mouse_cancel_accum > 0.0f) {
                    mouse_cancel_accum = std::max(0.0f, mouse_cancel_accum - kMouseCancelDecayPx);
                }
            } else {
                no_target_push_frames = 0;
                mouse_cancel_accum = 0.0f;
            }
        }

        // Desired angles to locked target.
        desired_yaw = cur.horiz >= 40.0 ? cur.yaw : cam_yaw;
        desired_ac_pitch = std::clamp(cur.pitch, -kAcPitchLimit, kAcPitchLimit);
        desired_cam_pitch = std::clamp(cur.pitch, -kCamPitchLimit, kCamPitchLimit);

        // Divorced camera slews swiftly on initial lock/switch, then tracks
        // tightly so the game's native chase-camera spring supplies smooth motion
        // without double-filtering lag on fast-strafing enemies.
        const int cam_ye = wrap_s12(desired_yaw - cam_yaw);
        if (std::abs(cam_ye) <= 128) cam_yaw = desired_yaw;
        else {
            int step = int(std::lround(cam_ye * 0.72));
            if (step == 0) step = cam_ye > 0 ? 1 : -1;
            step = std::clamp(step, -512, 512);
            cam_yaw = wrap_u12(cam_yaw + step);
        }
        const int cam_pe = desired_cam_pitch - cam_pitch;
        if (std::abs(cam_pe) <= 96) cam_pitch = desired_cam_pitch;
        else {
            int step = int(std::lround(cam_pe * 0.72));
            if (step == 0) step = cam_pe > 0 ? 1 : -1;
            step = std::clamp(step, -360, 360);
            cam_pitch += step;
        }

        // Inject automatic AC yaw turning, automatic AC vertical aim, and camera-relative movement.
        const uint32_t bind_base = l.state + l.off.bindings;
        uint16_t b[12];
        for (int i = 0; i < 12; ++i) b[i] = u16(m, bind_base + uint32_t(i) * 2);

        const uint32_t raw = read_input(l, m);
        uint32_t mod = raw & ~uint32_t(b[2] | b[3] | b[9] | b[11]);

        const int yaw_err = wrap_s12(desired_yaw - ac_yaw);
        if (yaw_err > 2) mod |= b[2];       // Turn Left (+yaw)
        else if (yaw_err < -2) mod |= b[3]; // Turn Right (-yaw)

        const int pitch_err = desired_ac_pitch - ac_pitch;
        // Keep auto-leveling suppressed whenever targeting a non-level enemy so
        // walking/strafing does not fight Hard Lock's vertical aim.
        last_clear_recenter = (pitch_err != 0 || desired_ac_pitch != 0 || ac_pitch != 0);
        if (last_clear_recenter) put_s16(m, l.state + l.off.recenter, 0);
        if (pitch_err > 1) mod |= b[11];      // Look Down (+pitch)
        else if (pitch_err < -1) mod |= b[9]; // Look Up (-pitch)

        // Transform player movement from camera space to AC-local space while camera is divorced.
        const int cam_delta = wrap_s12(cam_yaw - ac_yaw);
        if (std::abs(cam_delta) > 256) {
            double f_cam = 0.0, r_cam = 0.0;
            if (hc.lx * hc.lx + hc.ly * hc.ly > 400) {
                r_cam = double(hc.lx) / 127.0;
                f_cam = double(hc.ly) / 127.0;
            } else {
                f_cam = ((raw & b[0]) ? 1.0 : 0.0) - ((raw & b[1]) ? 1.0 : 0.0);
                r_cam = ((raw & b[10]) ? 1.0 : 0.0) - ((raw & b[8]) ? 1.0 : 0.0);
            }
            mod &= ~uint32_t(b[0] | b[1] | b[8] | b[10]);
            const double mag = std::hypot(f_cam, r_cam);
            if (mag > 0.1) {
                const double rad = double(cam_delta) * kPsxToRad;
                const double c = std::cos(rad), s = std::sin(rad);
                const double f_ac = (f_cam * c + r_cam * s) / mag;
                const double r_ac = (-f_cam * s + r_cam * c) / mag;
                constexpr double kOctant = 0.3826834323650898; // sin(22.5 deg)
                if (f_ac > kOctant) mod |= b[0];
                else if (f_ac < -kOctant) mod |= b[1];
                if (r_ac > kOctant) mod |= b[10];
                else if (r_ac < -kOctant) mod |= b[8];
            }
        }

        write_input(l, m, mod);
    }

    static void clamp_vel(uint8_t* m, uint32_t vel_addr, int err, int max_rev_snap) {
        int vel = s16(m, vel_addr);
        if ((vel > 0 && err >= 0 && vel > err) ||
            (vel < 0 && err <= 0 && vel < err)) {
            put_s16(m, vel_addr, int16_t(err));
        } else if (((vel > 0 && err < 0) || (vel < 0 && err > 0)) &&
                   std::abs(err) <= max_rev_snap) {
            put_s16(m, vel_addr, 0);
        }
    }

    void on_camera(const Layout& l, uint8_t* m) {
        if (!is_p1_active(l, m)) return;
        const int ac_yaw = s16(m, l.actor_base + 18);
        const int ac_pitch = s16(m, l.state + l.off.pitch);
        if (armed && locked_slot >= 0) {
            int render_yaw = cam_yaw;
            int render_pitch = cam_pitch;
            TargetInfo cur{};
            if (inspect_target(l, m, locked_slot, keep_range(l, m), cur, /*check_vis_mask=*/false)) {
                const int post_yaw = cur.horiz >= 40.0 ? cur.yaw : desired_yaw;
                const int post_pitch = std::clamp(cur.pitch, -kCamPitchLimit, kCamPitchLimit);
                render_yaw = wrap_u12(cam_yaw + wrap_s12(post_yaw - desired_yaw));
                render_pitch = std::clamp(cam_pitch + (post_pitch - desired_cam_pitch),
                                          -kCamPitchLimit, kCamPitchLimit);
            }
            put_s16(m, l.cam_struct + 44, int16_t(wrap_s12(render_pitch - ac_pitch)));
            put_s16(m, l.cam_struct + 46, int16_t(wrap_s12(render_yaw - ac_yaw)));
        } else if (release_smoothing) {
            put_s16(m, l.cam_struct + 44, int16_t(release_pitch_off));
            put_s16(m, l.cam_struct + 46, int16_t(release_yaw_off));
        }
    }

    void step(uint32_t pc, uint32_t* r, uint8_t* m, HostControls& hc, bool live_enabled = true) {
        if (!profile || !m) return;
        pc &= 0x1FFFFFFFu;
        // Fast reject outside this profile's reticle & main hook spans.
        const bool in_main = (pc >= profile->main_min_pc && pc <= profile->main_max_pc);
        const bool in_ret  = (pc >= profile->reticle_min_pc && pc <= profile->reticle_max_pc);
        if (!in_main && !in_ret) return;

        for (int i = 0; i < profile->count; ++i) {
            const Layout& l = *profile->layouts[i];
            if (in_ret) {
                if (l.reticle_post_pc && pc == l.reticle_post_pc) {
                    if (reticle_tinted && reticle_tinted_addr == l.reticle_color_addr)
                        restore_reticle_color(m);
                    return;
                }
                if (l.reticle_pre_pc && pc == l.reticle_pre_pc) {
                    if (active_layout == &l && live_enabled && is_locked() &&
                        is_p1_active(l, m) && u32(m, pc) == l.reticle_pre_insn &&
                        l.reticle_color_addr + 4u <= 0x200000u) {
                        if (!reticle_tinted) {
                            reticle_orig_word = u32(m, l.reticle_color_addr);
                            reticle_tinted_addr = l.reticle_color_addr;
                            reticle_tinted = true;
                        }
                        put_u32(m, l.reticle_color_addr, kLockedReticleColor);
                        if (l.reticle_redirect_a1)
                            r[5] = 0x80000000u | l.reticle_color_addr;
                    }
                    return;
                }
                continue;
            }
            if (l.replay_init_pc && pc == l.replay_init_pc) {
                if (u32(m, l.replay_init_pc) == l.replay_init_insn &&
                    u32(m, l.tick_pc) == l.tick_insn) {
                    const bool in_replay = l.replay_flag && m[l.replay_flag] != 0;
                    reset_live(m);
                    active_layout = &l;
                    hc.toggle_pending = false;
                    hc.peak_rx = hc.rx;
                    hc.peak_ry = hc.ry;
                    hc.mouse_dx = hc.mouse_dy = 0.0f;
                    hc.idle_vblanks = 0;
                    if (in_replay) {
                        replay_recording = false;
                        replay_cursor = 0;
                    } else {
                        replay_log.clear();
                        replay_log_has_locked = false;
                        replay_cursor = 0;
                        replay_recording = true;
                    }
                }
                return;
            }
            if (l.replay_record_pc && pc == l.replay_record_pc) {
                if (u32(m, l.replay_record_pc) == l.replay_record_insn && control_overlay_valid(l, m)) {
                    active_replay_frame = {};
                    if (live_enabled) {
                        on_tick(l, m, hc);
                        live_tick_consumed = true;
                        // Feed the Hard-Lock-modified button word into the Arena RLE
                        // replay recorder's a1 argument with the game's exact mask.
                        r[5] = read_input(l, m) & l.replay_record_mask;
                    }
                    if (replay_recording && replay_log.size() < kMaxReplayFrames) {
                        ReplayFrame rf{};
                        if (live_enabled && is_locked()) {
                            rf.locked = true;
                            rf.clear_recenter = last_clear_recenter;
                            rf.desired_yaw = int16_t(desired_yaw);
                            rf.desired_ac_pitch = int16_t(desired_ac_pitch);
                            replay_log_has_locked = true;
                        }
                        replay_log.push_back(rf);
                    }
                }
                return;
            }
            if (l.replay_play_pc && pc == l.replay_play_pc) {
                if (u32(m, l.replay_play_pc) == l.replay_play_insn && control_overlay_valid(l, m)) {
                    reset_live(m);
                    active_layout = &l;
                    if (replay_log_has_locked && replay_cursor < replay_log.size()) {
                        active_replay_frame = replay_log[replay_cursor++];
                        if (active_replay_frame.locked && active_replay_frame.clear_recenter)
                            put_s16(m, l.state + l.off.recenter, 0);
                    } else {
                        active_replay_frame = {};
                    }
                }
                return;
            }
            if (pc == l.tick_pc) {
                if (live_tick_consumed) {
                    live_tick_consumed = false;
                    return;
                }
                if (control_overlay_valid(l, m)) {
                    if (l.replay_flag && m[l.replay_flag] != 0) {
                        restore_reticle_color(m);
                        armed = false;
                        locked_slot = -1;
                        release_smoothing = false;
                        if (u32(m, l.lock_flags) & 0x400u) active_replay_frame = {};
                    } else {
                        active_replay_frame = {};
                        if (live_enabled) on_tick(l, m, hc);
                    }
                }
                return;
            }
            if (active_layout != &l) continue;
            if (pc == l.cam3p_pc || pc == l.cam1p_pc) {
                if (live_enabled && ((armed && locked_slot >= 0) || release_smoothing)) {
                    const uint32_t expect = pc == l.cam3p_pc ? l.cam3p_insn : l.cam1p_insn;
                    if (u32(m, pc) == expect) on_camera(l, m);
                }
                return;
            }
            const bool replay_clamp = l.replay_flag && m[l.replay_flag] != 0 &&
                                      active_replay_frame.locked;
            const bool live_clamp = live_enabled && is_locked();
            if (!live_clamp && !replay_clamp) continue;
            const int tgt_yaw = live_clamp ? desired_yaw : int(active_replay_frame.desired_yaw);
            const int tgt_pitch = live_clamp ? desired_ac_pitch
                                             : int(active_replay_frame.desired_ac_pitch);
            if (pc == l.pitch_add_pc && u32(m, pc) == l.pitch_add_insn && is_p1_active(l, m)) {
                const int err = tgt_pitch - s16(m, l.state + l.off.pitch);
                clamp_vel(m, l.state + l.off.elev, err, 48);
                return;
            }
            if (pc == l.turn_add_pc && u32(m, pc) == l.turn_add_insn &&
                r[7] == (0x80000000u | l.actor_base)) {
                const int err = wrap_s12(tgt_yaw - s16(m, l.actor_base + 18));
                clamp_vel(m, l.actor_base + 26, err, 64);
                return;
            }
            if ((pc == l.pivot_l_pc && u32(m, pc) == l.pivot_l_insn) ||
                (pc == l.pivot_r_pc && u32(m, pc) == l.pivot_r_insn)) {
                if (r[16] == (0x80000000u | l.actor_base)) {
                    const int err = wrap_s12(tgt_yaw - s16(m, l.actor_base + 18));
                    clamp_vel(m, l.actor_base + l.off.actor_pivot_vel, err, 64);
                }
                return;
            }
        }
    }
};

} // namespace AcHardLock
