#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace AcHardLock {

// Verified single-player overlay layouts for AC6-style Target Assist (Hard Lock).
// Offsets refer to guest RAM (0x000000..0x1FFFFF), never host process addresses.
struct Layout {
    uint32_t state;            // global player state struct (e.g. 0x424e8)
    uint32_t active_state_ptr; // 0 if single-player struct only, else ptr checked == 0x80000000|state
    uint32_t lock_flags;       // bit 0x400 = input locked (cutscene/intro/end), 0x2000 = cam frozen
    uint32_t replay_flag;      // 0 or byte address that is non-zero during replay playback
    uint32_t cam_mode_addr;    // 0 or word address that is 0 during normal player 3P/1P camera
    uint32_t actor_base;       // actor array base (slot 0 = player AC)
    uint32_t actor_count;      // total actor slots
    uint32_t actor_stride;     // bytes per actor slot
    uint32_t controller_pc;    // expected player actor+0x54 callback (lower 21 bits)
    uint32_t vis_mask;         // 0 or room visibility bitmask array
    uint32_t cam_struct;       // camera state struct (+44 pitch offset, +46 yaw offset)
    uint32_t tick_pc;          // once-per-frame active gameplay tick (after pad read & pause check)
    uint32_t tick_insn;
    uint32_t pitch_add_pc;     // right before ac_pitch += elev_speed
    uint32_t pitch_add_insn;
    uint32_t turn_add_pc;      // right before ac_yaw += turn_vel (moving/boosting/air)
    uint32_t turn_add_insn;
    uint32_t pivot_l_pc;       // right before ac_yaw += pivot_vel (standing pivot left)
    uint32_t pivot_r_pc;       // right before ac_yaw += pivot_vel (standing pivot right)
    uint32_t pivot_insn;
    uint32_t cam3p_pc;         // right after game soft-lock cam offset update, before 3P cam read
    uint32_t cam3p_insn;
    uint32_t cam1p_pc;         // right after game soft-lock cam offset update, before 1P cam read
    uint32_t cam1p_insn;
    uint32_t raycast_pc;       // native 3D level collision raycast(seg_ptr, hit_out, mask)
    uint32_t raycast_insn;
    uint32_t raycast_cursor;   // 20-byte bitset traversal scratch written by raycast_pc
    uint32_t raycast_hit_buf;
    // Offsets within the player and actor records vary across mission overlays.
    uint32_t actor_extra = 0, input = 8, pitch = 544, ap = 632;
    uint32_t weapon_count = 734, weapons = 736, fcs = 128;
    uint32_t right_insn = 0; // zero shares the left pivot opcode

};

// Armored Core: Project Phantasma (SLUS-00670) — Mission & AC Test overlay.
constexpr Layout pp_mission = {
    0x424e8, 0,       0x97a24, 0,       0,
    0x1e2de0, 16,     0x170,   0x7e2d0, 0x1e6500, 0x1e6540,
    0x7734c, 0x0c01dc30u,
    0x771ec, 0x244424e8u,
    0x7757c, 0x94e20010u,
    0x77a9c, 0x77ba0, 0x96020012u,
    0x8092c, 0x3c02801eu,
    0x80be8, 0x96450220u,
    0x6e388, 0x27bdffd8u, 0x1ad2d8, 0x1d4334,
};

// Armored Core: Project Phantasma (SLUS-00670) — Arena overlay.
constexpr Layout pp_arena = {
    0x424e8, 0x3bd00, 0x956dc, 0x3bcf2, 0x1db830,
    0x1d1d20, 2,      0x170,   0x7e920, 0,        0x1dbab0,
    0x77668, 0x3c028004u,
    0x7716c, 0x8c44bd00u,
    0x77878, 0x94e20010u,
    0x77d94, 0x77e98, 0x96020012u,
    0x841a8, 0x3c02801eu,
    0x84614, 0x8e24bd00u,
    0x6edc8, 0x27bdffd8u, 0x19f2e0, 0x1c633c,
};

struct Profile {
    const char* serial;
    const Layout* layouts[2];
    int count;
};

// US AC1 (both revisions) and Master of Arena mission overlays.
// Use room visibility only where no native collision routine is mapped.
constexpr Layout ac1_mission = {
    0x40fa0, 0, 0x19f524, 0, 0,
    0x1a26b8, 16, 0x170, 0x8080c, 0x1a5dd8, 0x1987d0,
    0x79610, 0x0c01e4dc, 0x794c0, 0x3c048004, 0x7985c, 0x94e20010,
    0x79d58, 0x79e64, 0x96020012, 0x82ed4, 0x96230000, 0x830f4, 0x3c058004,
    0, 0, 0, 0, 0, 8, 544, 626, 728, 730, 128, 0x26060008
};
constexpr Layout moa_mission = {
    0x45198, 0, 0xa0dbc, 0, 0,
    0x1e7248, 16, 0x178, 0x86840, 0x1ea9e8, 0x1eaa28,
    0x7f5c8, 0x0c01fcd2, 0x7f468, 0x24445198, 0x7f7f8, 0x94e20010,
    0x7fd18, 0x7fe1c, 0x96020012, 0x88e78, 0x3c02801f, 0x89134, 0x96450218,
    0, 0, 0, 0, 8, 4, 536, 624, 727, 728, 120
};
// Master of Arena uses a separate two-player overlay for Arena and EX Arena.
// The input tick precedes the P1 update. Camera and pitch must ignore the AI turn.
constexpr Layout moa_arena = {
    0x45198, 0x3eaa0, 0x9efd4, 0x3ea92, 0x1e2728,
    0x1d8c08, 2, 0x178, 0x86e30, 0, 0x1e29c8,
    0x7f7fc, 0x3c028004, 0x7f314, 0x8c44eaa0, 0x7fa0c, 0x94e20010,
    0x7ff28, 0x8002c, 0x96020012, 0x8e1dc, 0x3c02801e, 0x8e648, 0x8e24eaa0,
    0, 0, 0, 0, 8, 4, 536, 624, 727, 728, 120
};
constexpr Profile ac1_profile = {"SCUS-94182", {&ac1_mission}, 1};
constexpr Profile moa_profile = {"SLUS-01030", {&moa_mission, &moa_arena}, 2};

constexpr Profile pp_profile = {
    "SLUS-00670", {&pp_mission, &pp_arena}, 2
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

    void reset() {
        prev_r3 = false;
        toggle_pending = false;
        lx = ly = rx = ry = peak_rx = peak_ry = 0;
        mouse_dx = mouse_dy = 0.0f;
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
    int los_blocked_frames = 0;

    static constexpr double kPi = 3.14159265358979323846;
    static constexpr double kRadToPsx = 4096.0 / (2.0 * kPi);
    static constexpr double kPsxToRad = (2.0 * kPi) / 4096.0;
    static constexpr double kMinAcquireDist = 3000.0;
    static constexpr double kFallbackAcquireDist = 4500.0; // blade-only / no-radar builds
    static constexpr double kMaxAcquireDist = 18000.0;
    static constexpr double kKeepDistScale = 1.15;         // +15% hysteresis before range break
    static constexpr int kAcquireMaxYaw = 512;             // +-45 deg horizontal view cone
    static constexpr int kAcquireMaxPitch = 384;           // +-33.75 deg vertical view cone
    static constexpr int kSwitchMaxYaw = 640;              // +-56.25 deg horizontal switch cone
    static constexpr int kLosGraceFrames = 12;             // ~0.40s behind cover before breaking lock
    static constexpr int kAcPitchLimit = 0x300;            // +-67.5 deg (game clamp)
    static constexpr int kCamPitchLimit = 0x2E0;           // within +-0x320 game cam clamp
    static constexpr int kFlickThreshold = 48;             // ~38% right stick deflection
    static constexpr int kFlickReset = 26;                 // ~20% stick return to re-arm flick
    static constexpr int kBreakFrames = 4;                 // frames pushing right stick with no switch target
    static constexpr float kMouseSwitchPx = 22.0f;
    static constexpr float kMouseBreakPx = 38.0f;

    void reset() {
        active_layout = nullptr;
        armed = false;
        locked_slot = -1;
        cam_yaw = cam_pitch = 0;
        desired_yaw = desired_ac_pitch = desired_cam_pitch = 0;
        release_smoothing = false;
        release_yaw_off = release_pitch_off = 0;
        stick_flick_armed = true;
        switch_cooldown = 0;
        no_target_push_frames = 0;
        los_blocked_frames = 0;
    }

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
    static void put_s16(uint8_t* m, uint32_t a, int16_t v) {
        std::memcpy(m + a, &v, 2);
    }

    static bool overlay_valid(const Layout& l, const uint8_t* m) {
        if (u32(m, l.tick_pc) != l.tick_insn) return false;
        if (u32(m, l.cam3p_pc) != l.cam3p_insn) return false;
        if (u32(m, l.actor_base) == 0) return false;
        if (u32(m, l.actor_base + 0x54 + l.actor_extra) != (0x80000000u | l.controller_pc)) return false;
        return true;
    }

    static bool is_p1_active(const Layout& l, const uint8_t* m) {
        if (!l.active_state_ptr) return true;
        return u32(m, l.active_state_ptr) == (0x80000000u | l.state);
    }

    static bool can_lock_now(const Layout& l, const uint8_t* m) {
        if (u32(m, l.lock_flags) & 0x2400u) return false;
        if (l.replay_flag && m[l.replay_flag] != 0) return false;
        if (l.cam_mode_addr && u32(m, l.cam_mode_addr) != 0) return false;
        if (u16(m, l.state + l.ap) == 0) return false;
        if (u16(m, l.actor_base + 0x160 + l.actor_extra) == 0) return false; // player dead
        return true;
    }

    struct TargetInfo {
        int slot;
        double dist;
        double horiz;
        int yaw;
        int pitch;
    };

    static bool inspect_target(const Layout& l, const uint8_t* m, int slot,
                               double max_dist, TargetInfo& out) {
        if (slot < 1 || slot >= int(l.actor_count)) return false;
        const uint32_t pa = l.actor_base;
        const uint32_t ta = l.actor_base + uint32_t(slot) * l.actor_stride;
        if (u32(m, ta) == 0) return false;
        const uint16_t p_team = u16(m, pa + 0x36) & 7u;
        const uint16_t t_team = u16(m, ta + 0x36) & 7u;
        if (t_team == p_team) return false;
        const uint16_t excl = uint16_t(u16(m, l.state + l.ap + 20) | 0x10u);
        if (u16(m, ta + 0x38) & excl) return false;
        if (l.vis_mask) {
            const uint16_t bit = u16(m, ta + 0x16);
            if (bit >= 256) return false;
            const uint32_t mask = u32(m, l.vis_mask + (uint32_t(bit >> 5) << 2));
            if ((mask & (1u << (bit & 31u))) == 0) return false;
        }
        const double px = double(s16(m, pa + 8));
        const double ph = double(u16(m, pa + 0x6c + l.actor_extra));
        const double py = double(s16(m, pa + 10)) - ph + std::floor(ph / 8.0);
        const double pz = double(s16(m, pa + 12));

        const double tx = double(s16(m, ta + 8));
        const double th = double(u16(m, ta + 0x6c + l.actor_extra));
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
    //   - Equipped FCS/weapon lock range (state + 736 + slot*62 + 20)
    //   - Equipped Head/Back Radar range (state + 630)
    static double acquire_range(const Layout& l, const uint8_t* m) {
        int best_fcs = 0;
        const int wcnt = std::min<int>(m[l.state + l.weapon_count], 8);
        for (int i = 0; i < wcnt; ++i) {
            const int d = s16(m, l.state + l.weapons + uint32_t(i) * 62u + 20u);
            if (d > best_fcs) best_fcs = d;
        }
        const int radar = int(u16(m, l.state + l.ap - 2));
        const int best = std::max(best_fcs, radar);
        if (best <= 0) return kFallbackAcquireDist;
        return std::clamp(double(best), kMinAcquireDist, kMaxAcquireDist);
    }

    static double keep_range(const Layout& l, const uint8_t* m) {
        return acquire_range(l, m) * kKeepDistScale;
    }

    // Pure read-only sandboxed evaluator for the game's native 3D collision raycast
    // (0x8006e388 in Mission, 0x8006edc8 in Arena). Never mutates guest RAM or runtime state.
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
        r[6]  = 7u;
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
        const int32_t ph = int32_t(u16(m, pa + 0x6c + l.actor_extra));
        const int32_t py = int32_t(s16(m, pa + 10)) - ph + (ph / 8);
        const int32_t pz = s16(m, pa + 12);

        const int32_t tx = s16(m, ta + 8);
        const int32_t th = int32_t(u16(m, ta + 0x6c + l.actor_extra));
        const int32_t ty_base = s16(m, ta + 10);
        const int32_t tz = s16(m, ta + 12);

        if (raycast_segment_clear(l, m, px, py, pz, tx, ty_base - th / 2, tz))
            return true;
        // Also accept upper torso/head peeking over a low ridge or crest.
        if (th >= 40 && raycast_segment_clear(l, m, px, py, pz, tx, ty_base - (th * 7) / 8, tz))
            return true;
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
            const uint32_t fcs_ptr = u32(m, l.state + l.fcs);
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

    void release_lock(const Layout& l, const uint8_t* m) {
        if (locked_slot >= 0) {
            const int ac_yaw = s16(m, l.actor_base + 18);
            const int ac_pitch = s16(m, l.state + l.pitch);
            release_yaw_off = wrap_s12(cam_yaw - ac_yaw);
            release_pitch_off = wrap_s12(cam_pitch - ac_pitch);
            release_smoothing = (release_yaw_off != 0 || release_pitch_off != 0);
        }
        armed = false;
        locked_slot = -1;
        no_target_push_frames = 0;
        switch_cooldown = 0;
        los_blocked_frames = 0;
    }

    void on_tick(const Layout& l, uint8_t* m, HostControls& hc) {
        if (active_layout != &l) {
            reset();
            active_layout = &l;
            // Discard any stale clicks or cursor motion accumulated in menus/loading.
            hc.toggle_pending = false;
            hc.peak_rx = hc.rx;
            hc.peak_ry = hc.ry;
            hc.mouse_dx = hc.mouse_dy = 0.0f;
            return;
        }
        const bool toggle = hc.toggle_pending;
        hc.toggle_pending = false;
        const int prx = hc.peak_rx, pry = hc.peak_ry;
        hc.peak_rx = hc.rx;
        hc.peak_ry = hc.ry;
        const float mdx = hc.mouse_dx, mdy = hc.mouse_dy;
        hc.mouse_dx = hc.mouse_dy = 0.0f;

        if (!can_lock_now(l, m)) {
            armed = false;
            locked_slot = -1;
            release_smoothing = false;
            return;
        }

        const int ac_yaw = s16(m, l.actor_base + 18);
        const int ac_pitch = s16(m, l.state + l.pitch);
        const int cur_cam_yaw = wrap_u12(ac_yaw + wrap_s12(s16(m, l.cam_struct + 46)));
        const int cur_cam_pitch = std::clamp(ac_pitch + wrap_s12(s16(m, l.cam_struct + 44)),
                                             -kCamPitchLimit, kCamPitchLimit);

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
                    stick_flick_armed = true;
                    switch_cooldown = 0;
                    no_target_push_frames = 0;
                    los_blocked_frames = 0;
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
        if (!inspect_target(l, m, locked_slot, 1e9, cur)) {
            // Locked target died or became untargetable -> auto-reacquire next visible enemy.
            const int next = find_best_target(l, m, cam_yaw, cam_pitch, false);
            if (next >= 0 && inspect_target(l, m, next, max_acq, cur)) {
                locked_slot = next;
                switch_cooldown = 6;
                no_target_push_frames = 0;
                los_blocked_frames = 0;
            } else {
                release_lock(l, m);
                return;
            }
        } else if (cur.dist > max_keep) {
            // Target escaped past sensor/FCS keep distance -> break lock.
            release_lock(l, m);
            return;
        } else if (!has_los(l, m, locked_slot)) {
            if (++los_blocked_frames >= kLosGraceFrames) {
                release_lock(l, m);
                return;
            }
        } else {
            los_blocked_frames = 0;
        }

        // AC6 right-stick / mouse target switching & lock-break handling.
        if (switch_cooldown > 0) --switch_cooldown;
        const double stick_mag = std::hypot(double(prx), double(pry));
        const double mouse_mag = std::hypot(double(mdx), double(mdy));
        if (stick_mag < kFlickReset) {
            stick_flick_armed = true;
            no_target_push_frames = 0;
        }
        const bool stick_flick = stick_mag >= kFlickThreshold;
        const bool mouse_flick = mouse_mag >= kMouseSwitchPx;
        if (stick_flick || mouse_flick) {
            const double fx = stick_flick ? double(prx) : double(mdx);
            const double fy = stick_flick ? double(pry) : double(mdy);
            bool switched = false;
            if (switch_cooldown == 0 && (mouse_flick || stick_flick_armed)) {
                const int next = find_switch_target(l, m, cur, fx, fy);
                if (next >= 0 && inspect_target(l, m, next, max_acq, cur)) {
                    locked_slot = next;
                    switch_cooldown = 10;
                    stick_flick_armed = false;
                    no_target_push_frames = 0;
                    los_blocked_frames = 0;
                    switched = true;
                }
            }
            if (!switched && switch_cooldown == 0) {
                if (mouse_mag >= kMouseBreakPx) {
                    release_lock(l, m);
                    return;
                }
                if (stick_flick) {
                    ++no_target_push_frames;
                    if (no_target_push_frames >= kBreakFrames) {
                        release_lock(l, m);
                        return;
                    }
                }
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
        const uint32_t bind_base = l.state + l.ap + 30;
        uint16_t b[12];
        for (int i = 0; i < 12; ++i) b[i] = u16(m, bind_base + uint32_t(i) * 2);

        const uint32_t raw = u32(m, l.state + l.input);
        uint32_t mod = raw & ~uint32_t(b[2] | b[3] | b[9] | b[11]);

        const int yaw_err = wrap_s12(desired_yaw - ac_yaw);
        if (yaw_err > 2) mod |= b[2];       // Turn Left (+yaw)
        else if (yaw_err < -2) mod |= b[3]; // Turn Right (-yaw)

        const int pitch_err = desired_ac_pitch - ac_pitch;
        if (pitch_err != 0) put_s16(m, l.state + l.pitch + 4, 0); // clear recenter cooldown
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

        put_u32(m, l.state + l.input, mod);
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
        const int ac_pitch = s16(m, l.state + l.pitch);
        if (armed && locked_slot >= 0) {
            int render_yaw = cam_yaw;
            int render_pitch = cam_pitch;
            TargetInfo cur{};
            if (inspect_target(l, m, locked_slot, keep_range(l, m), cur)) {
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

    void step(uint32_t pc, uint32_t* r, uint8_t* m, HostControls& hc) {
        if (!profile || !m) return;
        pc &= 0x1FFFFFFFu;
        // Fast reject outside overlay hook span.
        if (pc < 0x77000u || pc > moa_arena.cam1p_pc) return;

        for (int i = 0; i < profile->count; ++i) {
            const Layout& l = *profile->layouts[i];
            if (pc == l.tick_pc) {
                if (overlay_valid(l, m)) on_tick(l, m, hc);
                return;
            }
            if (active_layout != &l) continue;
            if (pc == l.cam3p_pc || pc == l.cam1p_pc) {
                if ((armed && locked_slot >= 0) || release_smoothing) {
                    const uint32_t expect = pc == l.cam3p_pc ? l.cam3p_insn : l.cam1p_insn;
                    if (u32(m, pc) == expect) on_camera(l, m);
                }
                return;
            }
            if (!is_locked()) continue;
            if (pc == l.pitch_add_pc && u32(m, pc) == l.pitch_add_insn && is_p1_active(l, m)) {
                const int err = desired_ac_pitch - s16(m, l.state + l.pitch);
                clamp_vel(m, l.state + l.pitch + 2, err, 48);
                return;
            }
            if (pc == l.turn_add_pc && u32(m, pc) == l.turn_add_insn &&
                r[7] == (0x80000000u | l.actor_base)) {
                const int err = wrap_s12(desired_yaw - s16(m, l.actor_base + 18));
                clamp_vel(m, l.actor_base + 26, err, 64);
                return;
            }
            if ((pc == l.pivot_l_pc || pc == l.pivot_r_pc) &&
                u32(m, pc) == (pc == l.pivot_r_pc && l.right_insn ? l.right_insn : l.pivot_insn) &&
                r[16] == (0x80000000u | l.actor_base)) {
                const int err = wrap_s12(desired_yaw - s16(m, l.actor_base + 18));
                clamp_vel(m, l.actor_base + 204 + l.actor_extra, err, 64);
                return;
            }
        }
    }
};

} // namespace AcHardLock
