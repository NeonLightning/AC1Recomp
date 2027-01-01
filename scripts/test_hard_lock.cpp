#include "../launcher/hard_lock.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {

using namespace AcHardLock;

void put32(std::vector<uint8_t>& m, uint32_t a, uint32_t v) { std::memcpy(m.data() + a, &v, 4); }
void put16(std::vector<uint8_t>& m, uint32_t a, uint16_t v) { std::memcpy(m.data() + a, &v, 2); }
uint32_t get32(const std::vector<uint8_t>& m, uint32_t a) {
    uint32_t v; std::memcpy(&v, m.data() + a, 4); return v;
}
uint16_t get16(const std::vector<uint8_t>& m, uint32_t a) {
    uint16_t v; std::memcpy(&v, m.data() + a, 2); return v;
}
int16_t gets16(const std::vector<uint8_t>& m, uint32_t a) {
    int16_t v; std::memcpy(&v, m.data() + a, 2); return v;
}

uint32_t read_in(const std::vector<uint8_t>& m, const Layout& l) {
    return Session::read_input(l, m.data());
}
void write_in(std::vector<uint8_t>& m, const Layout& l, uint32_t v) {
    Session::write_input(l, m.data(), v);
}

// Default bindings for tests: b[0]=fwd, b[1]=back, b[2]=turnL, b[3]=turnR,
// b[4]=fire, b[8]=strafeL, b[9]=lookUp, b[10]=strafeR, b[11]=lookDown.
constexpr uint16_t kDefaultBinds[12] = {
    0x1000, 0x4000, 0x8000, 0x2000, 0x0010, 0x0040,
    0x0080, 0x0020, 0x0004, 0x0001, 0x0008, 0x0002
};
// MoA remapped button layout (matches live MoA RAM at 0x45426).
constexpr uint16_t kMoaBinds[12] = {
    0x0010, 0x0040, 0x0080, 0x0020, 0x1000, 0x4000,
    0x8000, 0x2000, 0x0400, 0x0100, 0x0800, 0x0200
};

const uint16_t* binds_for(const Layout& l) {
    return l.off.input_is_u16 ? kMoaBinds : kDefaultBinds;
}

constexpr uint32_t kStockReticleColor = 0x003250A0u; // (160, 80, 50, 0)

void setup_layout(std::vector<uint8_t>& m, const Layout& l) {
    std::fill(m.begin(), m.end(), 0);
    put32(m, l.tick_pc, l.tick_insn);
    put32(m, l.pitch_add_pc, l.pitch_add_insn);
    put32(m, l.turn_add_pc, l.turn_add_insn);
    put32(m, l.pivot_l_pc, l.pivot_l_insn);
    put32(m, l.pivot_r_pc, l.pivot_r_insn);
    put32(m, l.cam3p_pc, l.cam3p_insn);
    put32(m, l.cam1p_pc, l.cam1p_insn);
    if (l.replay_init_pc) put32(m, l.replay_init_pc, l.replay_init_insn);
    if (l.replay_record_pc) put32(m, l.replay_record_pc, l.replay_record_insn);
    if (l.replay_play_pc) put32(m, l.replay_play_pc, l.replay_play_insn);
    if (l.reticle_pre_pc) put32(m, l.reticle_pre_pc, l.reticle_pre_insn);
    if (l.reticle_post_pc) put32(m, l.reticle_post_pc, l.reticle_post_insn);
    if (l.reticle_color_addr) put32(m, l.reticle_color_addr, kStockReticleColor);
    if (l.active_state_ptr) put32(m, l.active_state_ptr, 0x80000000u | l.state);

    put16(m, l.state + l.off.radar, 8650);
    put16(m, l.state + l.off.alive, 0x8300);
    put16(m, l.state + l.off.excl, 0x0003);
    m[l.state + l.off.wcnt] = 2;
    put16(m, l.state + l.off.wtab + 20u, 6100);
    put16(m, l.state + l.off.wtab + l.off.wtab_stride + 20u, 8000);

    const uint16_t* b = binds_for(l);
    for (int i = 0; i < 12; ++i) put16(m, l.state + l.off.bindings + uint32_t(i) * 2u, b[i]);

    // Player actor (slot 0)
    put32(m, l.actor_base, 0x801E01E0u);
    put32(m, l.actor_base + l.off.actor_ctrl, 0x80000000u | l.controller_pc);
    put16(m, l.actor_base + 0x36, 1);
    put16(m, l.actor_base + l.off.actor_height, 212);
    put16(m, l.actor_base + l.off.actor_ap, 33536);
    put16(m, l.actor_base + l.off.actor_ap + 2u, 33536);

    if (l.vis_mask) {
        for (int i = 0; i < 8; ++i) put32(m, l.vis_mask + uint32_t(i) * 4u, 0xFFFFFFFFu);
    }
}

void set_actor(std::vector<uint8_t>& m, const Layout& l, int slot,
               int16_t x, int16_t y, int16_t z, int16_t yaw, uint16_t h = 200,
               uint16_t team = 2, uint16_t flags = 0, uint16_t ap = 5000, uint16_t max_ap = 5000) {
    const uint32_t a = l.actor_base + uint32_t(slot) * l.actor_stride;
    put32(m, a, 0x801E0200u + uint32_t(slot) * 0x20u);
    put16(m, a + 8, uint16_t(x));
    put16(m, a + 10, uint16_t(y));
    put16(m, a + 12, uint16_t(z));
    put16(m, a + 18, uint16_t(yaw));
    put16(m, a + 0x16, 1);
    put16(m, a + 0x36, team);
    put16(m, a + 0x38, flags);
    put16(m, a + l.off.actor_height, h);
    put16(m, a + l.off.actor_ap, ap);
    put16(m, a + l.off.actor_ap + 2u, max_ap);
}

void test_basic_divorce_and_auto_aim(const Profile& prof, const Layout& l) {
    std::vector<uint8_t> m(2 * 1024 * 1024);
    setup_layout(m, l);
    const uint16_t* b = binds_for(l);

    put16(m, l.actor_base + 8, 0);
    put16(m, l.actor_base + 10, 0);
    put16(m, l.actor_base + 12, 0);
    put16(m, l.actor_base + 18, 0);
    put16(m, l.state + l.off.pitch, 0);

    // Enemy 180 degrees BEHIND player (-Z = -2000) -> must NOT acquire on R3!
    set_actor(m, l, 1, 0, -800, -2000, 0, 200);

    Session s;
    s.profile = &prof;
    HostControls hc;
    uint32_t r[32]{};
    const uint8_t neutral[4] = {128, 128, 128, 128};

    // Stale menu click before entering overlay must be discarded on first tick.
    hc.note_middle_click();
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());

    // Reticle must stay stock color when unlocked!
    r[5] = 0x80000000u | (l.reticle_color_addr - 4u);
    s.step(0x80000000u | l.reticle_pre_pc, r, m.data(), hc);
    assert(get32(m, l.reticle_color_addr) == kStockReticleColor);
    s.step(0x80000000u | l.reticle_post_pc, r, m.data(), hc);
    assert(get32(m, l.reticle_color_addr) == kStockReticleColor);

    // Select+R3 must NOT toggle hard lock (rewind hotkey).
    hc.sample_pad(true, true, neutral);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());

    // R3 while enemy is behind camera must NOT lock!
    hc.sample_pad(false, false, neutral);
    hc.sample_pad(true, false, neutral);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());

    // Place enemy IN FRONT (+Z = +2000, above at Y = -800).
    set_actor(m, l, 1, 0, -800, 2000, 0, 200);
    put16(m, l.cam_struct + 44, 4095);
    put16(m, l.cam_struct + 46, 4090);

    // For MoA (16-bit input), seed prev_buttons at input+2 to verify we never clobber it!
    if (l.off.input_is_u16) put16(m, l.state + l.off.input + 2u, 0xCAFEu);

    // Release and press R3 alone -> engages hard lock on slot 1.
    hc.sample_pad(false, false, neutral);
    hc.sample_pad(true, false, neutral);
    write_in(m, l, 0);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked());
    assert(s.locked_slot == 1);
    assert(s.cam_pitch <= 0 && s.cam_pitch >= -Session::kCamPitchLimit);
    if (l.off.input_is_u16) assert(get16(m, l.state + l.off.input + 2u) == 0xCAFEu);

    // While locked, targeting frame must switch to lighter red during draw_polyline and
    // immediately restore to stock color at reticle_post_pc!
    r[5] = 0x80000000u | (l.reticle_color_addr - 4u); // MoA green color ptr
    s.step(0x80000000u | l.reticle_pre_pc, r, m.data(), hc);
    assert(get32(m, l.reticle_color_addr) == Session::kLockedReticleColor);
    if (l.reticle_redirect_a1)
        assert(r[5] == (0x80000000u | l.reticle_color_addr));
    s.step(0x80000000u | l.reticle_post_pc, r, m.data(), hc);
    assert(get32(m, l.reticle_color_addr) == kStockReticleColor);

    // Belt-and-suspenders: reset_live(m) also restores reticle color if interrupted mid-call.
    s.step(0x80000000u | l.reticle_pre_pc, r, m.data(), hc);
    assert(get32(m, l.reticle_color_addr) == Session::kLockedReticleColor);
    s.restore_reticle_color(m.data());
    assert(get32(m, l.reticle_color_addr) == kStockReticleColor);

    // Enemy boosts 180 deg BEHIND our AC while already locked: divorced camera tracks 360 deg!
    set_actor(m, l, 1, 0, -800, -2000, 0, 200);
    for (int f = 0; f < 10; ++f) {
        hc.sample_pad(false, false, neutral);
        write_in(m, l, 0);
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
        s.step(0x80000000u | l.cam3p_pc, r, m.data(), hc);
    }
    const int16_t cam_yaw_off = gets16(m, l.cam_struct + 46);
    const int16_t cam_pitch_off = gets16(m, l.cam_struct + 44);
    assert(std::abs(int(cam_yaw_off)) > 1800);
    assert(cam_pitch_off < -200 && cam_pitch_off > -250);
    assert(gets16(m, l.actor_base + 18) == 0);

    const uint32_t mod_in = read_in(m, l);
    assert((mod_in & uint32_t(b[2] | b[3])) != 0); // turning injected
    assert((mod_in & b[9]) != 0);                   // LOOK UP injected
    assert((mod_in & b[11]) == 0);                  // LOOK DOWN NOT injected

    // Post-physics movement between on_tick and on_camera must be reflected same-frame.
    const int16_t before_post_yaw = gets16(m, l.cam_struct + 46);
    set_actor(m, l, 1, -600, -800, -2000, 0, 200);
    s.step(0x80000000u | l.cam3p_pc, r, m.data(), hc);
    assert(gets16(m, l.cam_struct + 46) != before_post_yaw);
    set_actor(m, l, 1, 0, -800, -2000, 0, 200);

    // Camera-relative movement while divorced (cam_yaw ~ 2048, ac_yaw = 0):
    write_in(m, l, b[0]); // Forward -> Back
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    const uint32_t mov_in = read_in(m, l);
    assert((mov_in & b[1]) != 0 && (mov_in & b[0]) == 0);

    write_in(m, l, b[10]); // Strafe Right -> Strafe Left
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    const uint32_t str_in = read_in(m, l);
    assert((str_in & b[8]) != 0 && (str_in & b[10]) == 0);

    // Auto-recenter suppression even when pitch_err == 0 on an elevated target!
    put16(m, l.state + l.off.pitch, uint16_t(s.desired_ac_pitch));
    put16(m, l.state + l.off.recenter, 15);
    write_in(m, l, 0);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(gets16(m, l.state + l.off.recenter) == 0);

    // Anti-overshoot on pitch_add_pc:
    put16(m, l.state + l.off.pitch, uint16_t(s.desired_ac_pitch + 10));
    put16(m, l.state + l.off.elev, uint16_t(-48));
    s.step(0x80000000u | l.pitch_add_pc, r, m.data(), hc);
    assert(gets16(m, l.state + l.off.elev) == -10);

    // Anti-overshoot on turn_add_pc:
    put16(m, l.actor_base + 18, uint16_t(wrap_u12(s.desired_yaw - 12)));
    put16(m, l.actor_base + 26, 38);
    r[7] = 0x80000000u | l.actor_base;
    s.step(0x80000000u | l.turn_add_pc, r, m.data(), hc);
    assert(gets16(m, l.actor_base + 26) == 12);

    // Anti-overshoot on pivot_l_pc AND pivot_r_pc (AC1 has distinct pivot_r_insn!):
    put16(m, l.actor_base + 18, uint16_t(wrap_u12(s.desired_yaw - 7)));
    put16(m, l.actor_base + l.off.actor_pivot_vel, 38);
    r[16] = 0x80000000u | l.actor_base;
    s.step(0x80000000u | l.pivot_l_pc, r, m.data(), hc);
    assert(gets16(m, l.actor_base + l.off.actor_pivot_vel) == 7);

    put16(m, l.actor_base + 18, uint16_t(wrap_u12(s.desired_yaw + 5)));
    put16(m, l.actor_base + l.off.actor_pivot_vel, uint16_t(-38));
    r[16] = 0x80000000u | l.actor_base;
    s.step(0x80000000u | l.pivot_r_pc, r, m.data(), hc);
    assert(gets16(m, l.actor_base + l.off.actor_pivot_vel) == -5);

    // Stale mouse motion & click accumulated during a long pause (> kPauseStaleVblanks)
    // must NOT break or toggle lock on the first unpaused tick!
    for (uint32_t v = 0; v <= Session::kPauseStaleVblanks + 2u; ++v)
        hc.sample_pad(false, false, neutral);
    hc.add_mouse_motion(120.0f, 0.0f);
    hc.note_middle_click();
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked());

    // Middle Mouse toggle OFF while AC still divorced -> releases lock and starts smooth return.
    put16(m, l.actor_base + 18, 0);
    hc.sample_pad(false, false, neutral);
    hc.note_middle_click();
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());
    assert(s.release_smoothing);
    assert(std::abs(s.release_yaw_off) > 1000);
    for (int i = 0; i < 20; ++i)
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.release_smoothing);
}

void test_target_switch_and_break_and_death() {
    const Layout& l = pp_mission;
    std::vector<uint8_t> m(2 * 1024 * 1024);
    setup_layout(m, l);

    set_actor(m, l, 1,     0, 0, 2000, 0);
    set_actor(m, l, 2, -1500, 0, 2000, 0);
    set_actor(m, l, 3,  1500, 0, 2000, 0);

    Session s;
    s.profile = &pp_profile;
    HostControls hc;
    uint32_t r[32]{};
    const uint8_t neutral[4] = {128, 128, 128, 128};

    hc.sample_pad(false, false, neutral);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);

    hc.sample_pad(true, false, neutral);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked() && s.locked_slot == 1);

    // Wait past post-R3 engage grace before switching targets.
    const uint8_t stick_left[4] = {128, 128, 20, 128};
    const uint8_t stick_right[4] = {128, 128, 235, 128};
    const uint8_t stick_back[4] = {128, 128, 128, 235};

    // Tilting stick immediately during post-R3 engage grace must NOT switch or cancel!
    for (int i = 0; i < Session::kLockEngageGraceFrames; ++i) {
        hc.sample_pad(false, false, stick_back);
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
        assert(s.is_locked() && s.locked_slot == 1);
    }
    // Return stick to neutral to re-arm flick.
    hc.sample_pad(false, false, neutral);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);

    // Flick left -> switches to slot 2.
    hc.sample_pad(false, false, stick_left);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked() && s.locked_slot == 2);

    for (int i = 0; i < 12; ++i) {
        hc.sample_pad(false, false, neutral);
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    }

    // Mouse flick right -> switches to slot 1.
    hc.add_mouse_motion(36.0f, 0.0f);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked() && s.locked_slot == 1);

    for (int i = 0; i < 12; ++i) {
        hc.sample_pad(false, false, neutral);
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    }

    // Flick right -> switches to slot 3.
    hc.sample_pad(false, false, stick_right);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked() && s.locked_slot == 3);

    for (int i = 0; i < 12; ++i) {
        hc.sample_pad(false, false, neutral);
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    }

    // Kill slot 3 via AP == 0 (while max_ap > 0, before flag 0x10 is set!) -> auto-reacquire!
    put16(m, l.actor_base + 3u * l.actor_stride + l.off.actor_ap, 0);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked() && (s.locked_slot == 1 || s.locked_slot == 2));

    for (int i = 0; i < 12; ++i) {
        hc.sample_pad(false, false, neutral);
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    }

    // Pushing right stick RIGHT (or UP) with NO target in that direction must NOT cancel lock!
    const uint8_t stick_up[4] = {128, 128, 128, 20};
    for (int i = 0; i < 12; ++i) {
        hc.sample_pad(false, false, stick_right);
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
        assert(s.is_locked());
    }
    for (int i = 0; i < 12; ++i) {
        hc.sample_pad(false, false, stick_up);
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
        assert(s.is_locked());
    }
    // Horizontal / upward / small desk-bump mouse motion must NOT cancel lock!
    hc.add_mouse_motion(180.0f, 0.0f);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked());
    hc.add_mouse_motion(0.0f, -180.0f);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked());
    for (int i = 0; i < 5; ++i) {
        hc.add_mouse_motion(0.0f, 20.0f); // tiny desk bump decays next tick
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
        hc.sample_pad(false, false, neutral);
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
        assert(s.is_locked());
    }

    // Separate brief backward stick nudges (< kBreakFrames) must reset and NOT accumulate to cancel!
    for (int rep = 0; rep < 3; ++rep) {
        for (int i = 0; i < Session::kBreakFrames - 1; ++i) {
            hc.sample_pad(false, false, stick_back);
            s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
            assert(s.is_locked());
        }
        hc.sample_pad(false, false, neutral);
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
        assert(s.is_locked());
    }

    // Sustained pull-back on right stick (+ry) for kBreakFrames cancels hard lock!
    for (int i = 0; i < Session::kBreakFrames; ++i) {
        hc.sample_pad(false, false, stick_back);
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    }
    assert(!s.is_locked());

    // Re-lock via Middle Mouse, wait past engage grace, then pull mouse back smoothly -> cancels!
    hc.sample_pad(false, false, neutral);
    hc.note_middle_click();
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked());
    for (int i = 0; i < Session::kLockEngageGraceFrames; ++i) {
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    }
    for (int i = 0; i < 3; ++i) {
        hc.add_mouse_motion(0.0f, 40.0f); // 3 * 40 = 120 >= kMouseBreakPx (110)
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    }
    assert(!s.is_locked());
}

void set_moa_alternate(std::vector<uint8_t>& m, uint8_t movement) {
    const Layout& l = moa_arena;
    put32(m, l.actor_base, 0x801d8bb0u);
    put32(m, l.actor_base + l.off.actor_ctrl, 0x800889f8u);
    m[l.state + 0x278] = movement;
}

void test_moa_controller_guard() {
    std::vector<uint8_t> m(2 * 1024 * 1024);
    const Layout& l = moa_arena;
    setup_layout(m, l);
    // A tracked rival cannot grant an unknown P1 routine access to the controls.
    put32(m, l.actor_base + l.actor_stride + l.off.actor_ctrl, 0x800889f8u);
    assert(Session::overlay_valid(l, m.data()) && Session::control_overlay_valid(l, m.data()));
    put32(m, l.actor_base + l.off.actor_ctrl, 0x800889f8u);
    assert(!Session::control_overlay_valid(l, m.data()));
    set_moa_alternate(m, 2);
    const auto valid = [&] { return Session::control_overlay_valid(l, m.data()); };
    assert(valid() && !Session::overlay_valid(l, m.data()));
    const auto reject = [&](uint32_t field, uint8_t delta) {
        m[field] ^= delta;
        assert(!valid());
        m[field] ^= delta;
    };
    reject(l.state + 0x278, 2);
    reject(l.state + 0x278, 1);
    reject(l.actor_base, 4);
    reject(0x1d8bba, 1);
    reject(l.actor_base + 0x36, 1);
    reject(l.actor_base + l.off.actor_ctrl + 3, 0x80);
    reject(l.cam3p_pc, 1);
    reject(l.tick_pc, 1);
    assert(valid());
    setup_layout(m, moa_mission);
    put32(m, moa_mission.actor_base + moa_mission.off.actor_ctrl, 0x800889f8u);
    assert(!Session::control_overlay_valid(moa_mission, m.data()));
}

void test_arena_p2_isolation_and_guards(const Profile& prof, const Layout& l, uint32_t p2_offset,
                                        uint8_t movement = 0) {
    std::vector<uint8_t> m(2 * 1024 * 1024);
    setup_layout(m, l);
    if (movement) set_moa_alternate(m, movement);
    set_actor(m, l, 1, 500, -300, 1000, 0);

    Session s;
    s.profile = &prof;
    HostControls hc;
    uint32_t r[32]{};
    const uint8_t neutral[4] = {128, 128, 128, 128};

    hc.sample_pad(false, false, neutral);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);

    hc.sample_pad(true, false, neutral);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked() && s.locked_slot == 1);

    for (auto pc : {l.cam3p_pc, l.cam1p_pc}) {
        put32(m, l.cam_struct + 44, 0);
        s.step(pc, r, m.data(), hc);
        assert(get32(m, l.cam_struct + 44) != 0);
    }

    // When Arena switches active_state_ptr to P2 (AI opponent), pitch_add_pc, camera and
    // reticle must NOT touch P1!
    put32(m, l.active_state_ptr, 0x80000000u | (l.state + p2_offset));
    put16(m, l.state + l.off.elev, 48);
    s.step(0x80000000u | l.pitch_add_pc, r, m.data(), hc);
    assert(gets16(m, l.state + l.off.elev) == 48);
    s.step(0x80000000u | l.reticle_pre_pc, r, m.data(), hc);
    assert(get32(m, l.reticle_color_addr) == kStockReticleColor);

    put32(m, l.cam_struct + 44, 0);
    s.step(l.cam3p_pc, r, m.data(), hc);
    assert(get32(m, l.cam_struct + 44) == 0);

    // When replay flag is set, lock must disengage.
    put32(m, l.active_state_ptr, 0x80000000u | l.state);
    m[l.replay_flag] = 1;
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());

    // A non-default camera mode must block a new lock.
    m[l.replay_flag] = 0;
    put32(m, l.cam_mode_addr, 1);
    hc.note_middle_click();
    s.step(l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());
}

// Mission overlays: lock engages, cutscene input lock releases it, and a cleared
// player controller pointer invalidates the overlay.
void test_mission_release_and_overlay_guard(const Profile& prof, const Layout& l) {
    std::vector<uint8_t> m(2 * 1024 * 1024);
    setup_layout(m, l);
    set_actor(m, l, 1, 300, 0, 2000, 0);
    Session s{};
    s.profile = &prof;
    HostControls hc{};
    uint32_t r[32]{};
    auto tick = [&] { s.step(l.tick_pc, r, m.data(), hc); };
    tick();
    hc.note_middle_click();
    tick();
    assert(s.is_locked() && s.locked_slot == 1);
    assert(read_in(m, l) & binds_for(l)[3]); // turning right toward the target
    s.step(l.cam3p_pc, r, m.data(), hc);
    assert(get32(m, l.cam_struct + 44) != 0);
    put32(m, l.lock_flags, 0x400);
    tick();
    assert(!s.is_locked());
    put32(m, l.actor_base + l.off.actor_ctrl, 0);
    assert(!Session::overlay_valid(l, m.data()));
}

void test_ac6_range_fov_and_los_rules() {
    const Layout& l = pp_mission;
    std::vector<uint8_t> m(2 * 1024 * 1024);
    setup_layout(m, l);

    Session s;
    s.profile = &pp_profile;
    HostControls hc;
    uint32_t r[32]{};
    const uint8_t neutral[4] = {128, 128, 128, 128};

    // Starter/short-range build gets generous AC6-style floor (kMinAcquireDist / kMinKeepDist).
    put16(m, l.state + l.off.radar, 0);
    m[l.state + l.off.wcnt] = 1;
    put16(m, l.state + l.off.wtab + 20u, 5000);
    assert(Session::acquire_range(l, m.data()) == Session::kMinAcquireDist);
    assert(Session::keep_range(l, m.data()) == Session::kMinKeepDist);

    // Enemy beyond starter acquire_range (6000) cannot be acquired without radar.
    set_actor(m, l, 1, 0, 0, 7500, 0);
    hc.sample_pad(false, false, neutral);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    hc.note_middle_click();
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());

    // Equipping radar (8650) extends acquire_range and keep_range (8650 * 1.35 = 11677.5).
    put16(m, l.state + l.off.radar, 8650);
    assert(Session::acquire_range(l, m.data()) == 8650.0);
    hc.note_middle_click();
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked() && s.locked_slot == 1);

    // Escaping beyond keep_range (~11677.5) breaks lock cleanly.
    set_actor(m, l, 2, 0, 0, 2000, 0);
    set_actor(m, l, 1, 0, 0, 12500, 0);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());

    // Enemy outside initial view cone (+90 deg) must NOT be acquired.
    put32(m, l.actor_base + 1u * l.actor_stride, 0);
    set_actor(m, l, 2, 2000, 0, 0, 0);
    hc.note_middle_click();
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());

    // Sandboxed native raycast LOS gate + AC6 Scan-alike radar persistence behind cover.
    set_actor(m, l, 2, 0, 0, 2000, 0);
    put32(m, l.raycast_pc + 0, l.raycast_insn);
    put32(m, l.raycast_pc + 4, 0x3c02801du);
    put32(m, l.raycast_pc + 8, 0x34424334u);
    put32(m, l.raycast_pc + 12, 0x03e00008u);
    put32(m, l.raycast_pc + 16, 0x27bd0028u);
    put32(m, l.raycast_hit_buf + 4, 0x80190000u);
    put16(m, 0x190006u, 0x0001u);

    // Initial acquire still requires clear LOS (refuses locking unseen enemy through wall).
    assert(!Session::has_los(l, m.data(), 2));
    hc.note_middle_click();
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());

    // Clear LOS -> acquires slot 2!
    put16(m, 0x190006u, 0x0030u);
    assert(Session::has_los(l, m.data(), 2));
    hc.note_middle_click();
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked() && s.locked_slot == 2);

    // 1) Mission vis_mask flicker (portal seam) while within radar range must NOT drop lock on frame 1!
    for (int i = 0; i < 8; ++i) put32(m, l.vis_mask + uint32_t(i) * 4u, 0u);
    for (int f = 0; f < 30; ++f) {
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
        assert(s.is_locked() && s.locked_slot == 2);
    }
    // Restoring vis_mask resets cover occlusion counter.
    for (int i = 0; i < 8; ++i) put32(m, l.vis_mask + uint32_t(i) * 4u, 0xFFFFFFFFu);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked() && s.los_blocked_frames == 0);

    // 2) Solid wall behind cover WITH radar (AC6 Scan-alike): holds lock for kRadarLosGraceFrames (300 ticks)!
    put16(m, 0x190006u, 0x0001u);
    for (int f = 0; f < Session::kRadarLosGraceFrames - 1; ++f) {
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
        assert(s.is_locked() && s.locked_slot == 2);
    }
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());

    // 3) Solid wall behind cover WITHOUT radar: holds lock for kLosGraceFrames (60 ticks = 2.0s)!
    put16(m, l.state + l.off.radar, 0);
    put16(m, 0x190006u, 0x0030u);
    hc.note_middle_click();
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked() && s.locked_slot == 2);

    put16(m, 0x190006u, 0x0001u);
    for (int f = 0; f < Session::kLosGraceFrames - 1; ++f) {
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
        assert(s.is_locked() && s.locked_slot == 2);
    }
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());
}

void test_arena_replay_sync(const Profile& prof, const Layout& l, uint8_t movement = 0) {
    std::vector<uint8_t> m(2 * 1024 * 1024);
    setup_layout(m, l);
    if (movement) set_moa_alternate(m, movement);
    const uint16_t* b = binds_for(l);

    put16(m, l.actor_base + 18, 0);
    put16(m, l.state + l.off.pitch, 0);
    set_actor(m, l, 1, -400, -500, 2000, 0, 200);

    Session s;
    s.profile = &prof;
    HostControls hc;
    uint32_t r[32]{};
    const uint8_t neutral[4] = {128, 128, 128, 128};

    // 1) Live match starts with Hard Lock OFF (testing mid-match toggle ON too!).
    hc.note_middle_click();
    m[l.replay_flag] = 0;
    s.step(0x80000000u | l.replay_init_pc, r, m.data(), hc, false);
    assert(!s.is_locked());
    assert(!s.has_replay_log());

    // Frame 0: Hard Lock OFF -> pushes unlocked placeholder frame, leaves pad untouched.
    write_in(m, l, b[4]);
    r[5] = b[4];
    s.step(0x80000000u | l.replay_record_pc, r, m.data(), hc, false);
    assert(!s.is_locked());
    assert(!s.has_replay_log());
    assert(r[5] == b[4]);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc, false);

    // Frame 1: User enables Hard Lock mid-match and presses R3 while holding Fire (b[4]).
    hc.sample_pad(false, false, neutral);
    hc.sample_pad(true, false, neutral);
    write_in(m, l, b[4]);
    put16(m, l.state + l.off.recenter, 9);
    r[5] = b[4];
    s.step(0x80000000u | l.replay_record_pc, r, m.data(), hc, true);
    assert(s.is_locked());
    assert(s.has_replay_log());
    const uint32_t recorded_pad = r[5];
    assert((recorded_pad & b[4]) != 0); // original Fire button preserved
    assert((recorded_pad & b[2]) != 0); // Turn Left injected into RLE a1!
    assert((recorded_pad & b[9]) != 0); // Look Up injected into RLE a1!
    assert(recorded_pad == (read_in(m, l) & l.replay_record_mask));
    assert(gets16(m, l.state + l.off.recenter) == 0);
    const int live_desired_yaw = s.desired_yaw;
    const int live_desired_pitch = s.desired_ac_pitch;

    // Following tick_pc on the same frame must not double-tick or break lock.
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc, true);
    assert(s.is_locked());

    // 2) Replay playback #1 (live_enabled=true) and #2 (live_enabled=false).
    for (int pass = 0; pass < 2; ++pass) {
        const bool live_en = (pass == 0);
        m[l.replay_flag] = 1;
        s.step(0x80000000u | l.replay_init_pc, r, m.data(), hc, live_en);
        assert(!s.is_locked());
        assert(s.has_replay_log());

        // Frame 0 (was unlocked live) -> no recenter clear, no velocity clamp!
        put16(m, l.state + l.off.recenter, 9);
        s.step(0x80000000u | l.replay_play_pc, r, m.data(), hc, live_en);
        assert(gets16(m, l.state + l.off.recenter) == 9);
        put16(m, l.state + l.off.elev, uint16_t(-48));
        s.step(0x80000000u | l.pitch_add_pc, r, m.data(), hc, live_en);
        assert(gets16(m, l.state + l.off.elev) == -48);

        // Frame 1 (was locked live) -> replays exact recenter clear and velocity clamps!
        put16(m, l.state + l.off.recenter, 9);
        s.step(0x80000000u | l.replay_play_pc, r, m.data(), hc, live_en);
        assert(!s.is_locked());
        assert(gets16(m, l.state + l.off.recenter) == 0);

        s.step(0x80000000u | l.tick_pc, r, m.data(), hc, live_en);
        assert(!s.is_locked());

        // Reticle must NOT tint during replay!
        s.step(0x80000000u | l.reticle_pre_pc, r, m.data(), hc, live_en);
        assert(get32(m, l.reticle_color_addr) == kStockReticleColor);

        // Replay must NOT override native replay cameras (VIEW CHANGE).
        put16(m, l.cam_struct + 44, 123);
        put16(m, l.cam_struct + 46, 456);
        s.step(0x80000000u | l.cam3p_pc, r, m.data(), hc, live_en);
        assert(gets16(m, l.cam_struct + 44) == 123);
        assert(gets16(m, l.cam_struct + 46) == 456);

        // Replay MUST apply the exact same anti-overshoot velocity clamps as live!
        put16(m, l.state + l.off.pitch, uint16_t(live_desired_pitch + 9));
        put16(m, l.state + l.off.elev, uint16_t(-48));
        s.step(0x80000000u | l.pitch_add_pc, r, m.data(), hc, live_en);
        assert(gets16(m, l.state + l.off.elev) == -9);

        put16(m, l.actor_base + 18, uint16_t(wrap_u12(live_desired_yaw - 11)));
        put16(m, l.actor_base + 26, 38);
        r[7] = 0x80000000u | l.actor_base;
        s.step(0x80000000u | l.turn_add_pc, r, m.data(), hc, live_en);
        assert(gets16(m, l.actor_base + 26) == 11);

        put16(m, l.actor_base + 18, uint16_t(wrap_u12(live_desired_yaw - 6)));
        put16(m, l.actor_base + l.off.actor_pivot_vel, 38);
        r[16] = 0x80000000u | l.actor_base;
        s.step(0x80000000u | l.pivot_l_pc, r, m.data(), hc, live_en);
        assert(gets16(m, l.actor_base + l.off.actor_pivot_vel) == 6);
    }

    // 3) Starting a new live match clears the previous replay log.
    m[l.replay_flag] = 0;
    s.step(0x80000000u | l.replay_init_pc, r, m.data(), hc, false);
    assert(!s.has_replay_log());
}

} // namespace

int main() {
    test_basic_divorce_and_auto_aim(ac1_profile, ac1_mission);
    test_basic_divorce_and_auto_aim(pp_profile, pp_mission);
    test_basic_divorce_and_auto_aim(pp_profile, pp_arena);
    test_basic_divorce_and_auto_aim(moa_profile, moa_mission);
    test_basic_divorce_and_auto_aim(moa_profile, moa_arena);
    test_target_switch_and_break_and_death();
    test_arena_p2_isolation_and_guards(pp_profile, pp_arena, 0x3a8);
    test_arena_p2_isolation_and_guards(moa_profile, moa_arena, 0x3a0);
    test_mission_release_and_overlay_guard(ac1_profile, ac1_mission);
    test_mission_release_and_overlay_guard(moa_profile, moa_mission);
    test_ac6_range_fov_and_los_rules();
    test_arena_replay_sync(pp_profile, pp_arena);
    test_arena_replay_sync(moa_profile, moa_arena);
    test_moa_controller_guard();
    for (uint8_t movement : {1, 2}) {
        test_arena_p2_isolation_and_guards(moa_profile, moa_arena, 0x3a0, movement);
        test_arena_replay_sync(moa_profile, moa_arena, movement);
    }
    std::puts("test_hard_lock: ALL PASSED");
    return 0;
}
