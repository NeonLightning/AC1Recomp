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
int16_t gets16(const std::vector<uint8_t>& m, uint32_t a) {
    int16_t v; std::memcpy(&v, m.data() + a, 2); return v;
}

void setup_layout(std::vector<uint8_t>& m, const Layout& l) {
    std::fill(m.begin(), m.end(), 0);
    put32(m, l.tick_pc, l.tick_insn);
    put32(m, l.pitch_add_pc, l.pitch_add_insn);
    put32(m, l.turn_add_pc, l.turn_add_insn);
    put32(m, l.pivot_l_pc, l.pivot_insn);
    put32(m, l.pivot_r_pc, l.right_insn ? l.right_insn : l.pivot_insn);
    put32(m, l.cam3p_pc, l.cam3p_insn);
    put32(m, l.cam1p_pc, l.cam1p_insn);
    if (l.active_state_ptr) put32(m, l.active_state_ptr, 0x80000000u | l.state);
    put16(m, l.state + l.ap - 2, 8650);     // starter Head HD-X1487 radar range
    put16(m, l.state + l.ap, 0x8300);
    put16(m, l.state + l.ap + 20, 0x0003); // exclusion mask bits
    m[l.state + l.weapon_count] = 2;              // 2 weapon slots (Rifle + Small Missiles)
    put16(m, l.state + l.weapons + 20, 6100);
    put16(m, l.state + l.weapons + 62 + 20, 8000);

    // Test bindings
    const uint16_t binds[12] = {
        0x1000, 0x4000, 0x8000, 0x2000, 0x0010, 0x0040,
        0x0080, 0x0020, 0x0004, 0x0001, 0x0008, 0x0002
    };
    for (int i = 0; i < 12; ++i) put16(m, l.state + l.ap + 30 + i * 2, binds[i]);

    // Player actor (slot 0)
    put32(m, l.actor_base, 0x801E01E0u);
    put32(m, l.actor_base + 0x54 + l.actor_extra, 0x80000000u | l.controller_pc);
    put16(m, l.actor_base + 0x36, 1);      // team 1
    put16(m, l.actor_base + 0x6c + l.actor_extra, 212);    // height
    put16(m, l.actor_base + 0x160 + l.actor_extra, 33536); // AP

    if (l.vis_mask) {
        for (int i = 0; i < 8; ++i) put32(m, l.vis_mask + i * 4, 0xFFFFFFFFu);
    }
}

void set_actor(std::vector<uint8_t>& m, const Layout& l, int slot,
               int16_t x, int16_t y, int16_t z, int16_t yaw, uint16_t h = 200,
               uint16_t team = 2, uint16_t flags = 0) {
    const uint32_t a = l.actor_base + uint32_t(slot) * l.actor_stride;
    put32(m, a, 0x801E0200u + uint32_t(slot) * 0x20u);
    put16(m, a + 8, uint16_t(x));
    put16(m, a + 10, uint16_t(y));
    put16(m, a + 12, uint16_t(z));
    put16(m, a + 18, uint16_t(yaw));
    put16(m, a + 0x16, 1);
    put16(m, a + 0x36, team);
    put16(m, a + 0x38, flags);
    put16(m, a + 0x6c + l.actor_extra, h);
    put16(m, a + 0x160 + l.actor_extra, 5000);
}

void test_basic_divorce_and_auto_aim(const Layout& l) {
    std::vector<uint8_t> m(2 * 1024 * 1024);
    setup_layout(m, l);

    // Player at origin facing +Z (yaw = 0), level pitch (0).
    put16(m, l.actor_base + 8, 0);
    put16(m, l.actor_base + 10, 0);
    put16(m, l.actor_base + 12, 0);
    put16(m, l.actor_base + 18, 0);
    put16(m, l.state + 544, 0);

    // Enemy 180 degrees BEHIND player (-Z = -2000) -> must NOT acquire on R3 (outside forward FOV)!
    set_actor(m, l, 1, 0, -800, -2000, 0, 200);

    Session s;
    s.profile = &pp_profile;
    HostControls hc;
    uint32_t r[32]{};
    const uint8_t neutral[4] = {128, 128, 128, 128};

    // Stale menu click before entering overlay must be discarded on first tick.
    hc.note_middle_click();
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());

    // Select+R3 must NOT toggle hard lock (rewind hotkey).
    hc.sample_pad(true, true, neutral);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());

    // R3 while enemy is behind camera must NOT lock!
    hc.sample_pad(false, false, neutral);
    hc.sample_pad(true, false, neutral);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());

    // Place enemy IN FRONT (+Z = +2000, above at Y = -800) so it is within forward FOV & range.
    set_actor(m, l, 1, 0, -800, 2000, 0, 200);

    // Pre-populate cam_struct+44/+46 with unsigned 12-bit wrapped negative values
    // (the game's soft-lock writes e.g. 4095 for -1 and 4090 for -6).
    put16(m, l.cam_struct + 44, 4095);
    put16(m, l.cam_struct + 46, 4090);

    // Release and press R3 alone -> engages hard lock on slot 1.
    hc.sample_pad(false, false, neutral);
    hc.sample_pad(true, false, neutral);
    put32(m, l.state + 8, 0);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked());
    assert(s.locked_slot == 1);
    assert(s.cam_pitch <= 0 && s.cam_pitch >= -Session::kCamPitchLimit);

    // Enemy boosts 180 deg BEHIND our AC while already locked: divorced camera tracks 360 deg!
    set_actor(m, l, 1, 0, -800, -2000, 0, 200);

    // Run camera hook while AC is STILL facing yaw=0 (+Z): camera must diverge rapidly toward yaw=2048!
    for (int f = 0; f < 10; ++f) {
        hc.sample_pad(false, false, neutral);
        put32(m, l.state + 8, 0);
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
        s.step(0x80000000u | l.cam3p_pc, r, m.data(), hc);
    }
    const int16_t cam_yaw_off = gets16(m, l.cam_struct + 46);
    const int16_t cam_pitch_off = gets16(m, l.cam_struct + 44);
    // Camera should be pointing nearly 180 deg behind AC (|yaw_off| > 1800) and pitched UP (~-223)!
    assert(std::abs(int(cam_yaw_off)) > 1800);
    assert(cam_pitch_off < -200 && cam_pitch_off > -250);
    // AC yaw itself was untouched by camera hook (still 0).
    assert(gets16(m, l.actor_base + 18) == 0);

    // Input word should inject TURN LEFT or TURN RIGHT and LOOK UP (0x0001).
    const uint32_t mod_in = get32(m, l.state + 8);
    assert((mod_in & (0x8000u | 0x2000u)) != 0); // turning injected
    assert((mod_in & 0x0001u) != 0);             // LOOK UP injected (target is above)
    assert((mod_in & 0x0002u) == 0);             // LOOK DOWN NOT injected

    // Post-physics movement between on_tick and on_camera must be reflected same-frame.
    const int16_t before_post_yaw = gets16(m, l.cam_struct + 46);
    set_actor(m, l, 1, -600, -800, -2000, 0, 200); // strafes horizontally after on_tick
    s.step(0x80000000u | l.cam3p_pc, r, m.data(), hc);
    const int16_t after_post_yaw = gets16(m, l.cam_struct + 46);
    assert(after_post_yaw != before_post_yaw);
    set_actor(m, l, 1, 0, -800, -2000, 0, 200); // restore for remaining checks

    // Test camera-relative movement while divorced (cam_yaw ~ 2048, ac_yaw = 0):
    // Holding Forward (0x1000) toward the enemy behind AC must remap to Back (0x4000)!
    put32(m, l.state + 8, 0x1000u);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    const uint32_t mov_in = get32(m, l.state + 8);
    assert((mov_in & 0x4000u) != 0); // remapped Forward -> Back
    assert((mov_in & 0x1000u) == 0);

    // Holding Strafe Right (0x0008) while facing opposite camera must remap to Strafe Left (0x0004)!
    put32(m, l.state + 8, 0x0008u);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    const uint32_t str_in = get32(m, l.state + 8);
    assert((str_in & 0x0004u) != 0);
    assert((str_in & 0x0008u) == 0);

    // Test anti-overshoot on pitch_add_pc: when pitch is 10 units below desired, vel=-48 clamps to -10!
    put16(m, l.state + 544, uint16_t(s.desired_ac_pitch + 10));
    put16(m, l.state + 546, uint16_t(-48));
    s.step(0x80000000u | l.pitch_add_pc, r, m.data(), hc);
    assert(gets16(m, l.state + 546) == -10);

    // Test anti-overshoot on turn_add_pc: when AC is 12 units away from desired_yaw, vel=+38 clamps to +12!
    put16(m, l.actor_base + 18, uint16_t(wrap_u12(s.desired_yaw - 12)));
    put16(m, l.actor_base + 26, 38);
    r[7] = 0x80000000u | l.actor_base;
    s.step(0x80000000u | l.turn_add_pc, r, m.data(), hc);
    assert(gets16(m, l.actor_base + 26) == 12);

    // Test anti-overshoot on pivot_l_pc!
    put16(m, l.actor_base + 18, uint16_t(wrap_u12(s.desired_yaw - 7)));
    put16(m, l.actor_base + 204, 38);
    r[16] = 0x80000000u | l.actor_base;
    s.step(0x80000000u | l.pivot_l_pc, r, m.data(), hc);
    assert(gets16(m, l.actor_base + 204) == 7);

    // Test Middle Mouse toggle OFF while AC still divorced -> releases lock and starts smooth return.
    put16(m, l.actor_base + 18, 0);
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

    // Player at origin facing +Z (yaw = 0).
    // Remember: facing +Z, -X is LEFT (+yaw), +X is RIGHT (-yaw).
    set_actor(m, l, 1,     0, 0, 2000, 0); // center (yaw = 0)
    set_actor(m, l, 2, -1500, 0, 2000, 0); // left   (yaw > 0)
    set_actor(m, l, 3,  1500, 0, 2000, 0); // right  (yaw < 0)

    Session s;
    s.profile = &pp_profile;
    HostControls hc;
    uint32_t r[32]{};
    const uint8_t neutral[4] = {128, 128, 128, 128};

    // First gameplay tick arms the active overlay (discards stale menu clicks).
    hc.sample_pad(false, false, neutral);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);

    // Click R3 -> locks onto center enemy (slot 1).
    hc.sample_pad(true, false, neutral);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked() && s.locked_slot == 1);

    // Flick right stick LEFT (rx = 20) -> must switch to slot 2 (left enemy)!
    const uint8_t stick_left[4] = {128, 128, 20, 128};
    hc.sample_pad(false, false, stick_left);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked() && s.locked_slot == 2);

    // Return stick to center & let switch cooldown expire.
    for (int i = 0; i < 12; ++i) {
        hc.sample_pad(false, false, neutral);
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    }

    // Flick mouse RIGHT (+30 px) -> must switch right (back to slot 1)!
    hc.add_mouse_motion(30.0f, 0.0f);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked() && s.locked_slot == 1);

    for (int i = 0; i < 12; ++i) {
        hc.sample_pad(false, false, neutral);
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    }

    // Flick right stick RIGHT (rx = 235) -> must switch to slot 3 (right enemy)!
    const uint8_t stick_right[4] = {128, 128, 235, 128};
    hc.sample_pad(false, false, stick_right);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked() && s.locked_slot == 3);

    for (int i = 0; i < 12; ++i) {
        hc.sample_pad(false, false, neutral);
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    }

    // Kill slot 3 (mark untargetable flag 0x10) -> must auto-reacquire live enemy!
    put16(m, l.actor_base + 3 * l.actor_stride + 0x38, 0x0010);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked() && (s.locked_slot == 1 || s.locked_slot == 2));

    for (int i = 0; i < 12; ++i) {
        hc.sample_pad(false, false, neutral);
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    }

    // Sustained right-stick push RIGHT with NO enemy to the right -> breaks hard lock!
    for (int i = 0; i < 6; ++i) {
        hc.sample_pad(false, false, stick_right);
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    }
    assert(!s.is_locked());

    // Re-lock, then strong mouse movement with no target in direction -> breaks lock!
    hc.sample_pad(false, false, neutral);
    hc.note_middle_click();
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked());
    hc.add_mouse_motion(0.0f, -50.0f); // up, no enemies above
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());
}

void test_arena_p2_isolation_and_guards(const Profile& profile, uint32_t p2_offset) {
    assert(profile.count == 2);
    const Layout& l = *profile.layouts[1];
    std::vector<uint8_t> m(2 * 1024 * 1024);
    setup_layout(m, l);
    set_actor(m, l, 1, 500, -300, 1000, 0);

    Session s;
    s.profile = &profile;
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

    // When Arena switches active_state_ptr to P2 (AI opponent), pitch_add_pc must NOT touch P1!
    put32(m, l.active_state_ptr, 0x80000000u | (l.state + p2_offset));
    put16(m, l.state + l.pitch + 2, 48);
    s.step(0x80000000u | l.pitch_add_pc, r, m.data(), hc);
    assert(gets16(m, l.state + l.pitch + 2) == 48);

    put32(m, l.cam_struct + 44, 0);
    s.step(l.cam3p_pc, r, m.data(), hc);
    assert(get32(m, l.cam_struct + 44) == 0);

    // When replay flag is set, lock must disengage.
    put32(m, l.active_state_ptr, 0x80000000u | l.state);
    m[l.replay_flag] = 1;
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());
    m[l.replay_flag] = 0;
    put32(m, l.cam_mode_addr, 1);
    hc.note_middle_click();
    s.step(l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());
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

    // 1) Stat-driven range: short-range FCS (5000), no radar (0).
    put16(m, l.state + 630, 0);
    m[l.state + 734] = 1;
    put16(m, l.state + 736 + 20, 5000);
    assert(Session::acquire_range(l, m.data()) == 5000.0);

    // Enemy in front at dist=6500 (past 5000 FCS range) -> cannot acquire!
    set_actor(m, l, 1, 0, 0, 6500, 0);
    hc.sample_pad(false, false, neutral);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    hc.note_middle_click();
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());

    // Equip Head Radar (8650) -> acquire_range grows to 8650, enemy at 6500 locks!
    put16(m, l.state + 630, 8650);
    assert(Session::acquire_range(l, m.data()) == 8650.0);
    hc.note_middle_click();
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked() && s.locked_slot == 1);

    // Enemy kites past keep_range (8650 * 1.15 = 9947.5) -> breaks lock (no random reacquire).
    set_actor(m, l, 2, 0, 0, 2000, 0);
    set_actor(m, l, 1, 0, 0, 10500, 0);
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());

    // 2) Forward FOV gate: enemy 90 deg to side (X = 2000, Z = 0) -> cannot acquire.
    put32(m, l.actor_base + 1 * l.actor_stride, 0);
    set_actor(m, l, 2, 2000, 0, 0, 0);
    hc.note_middle_click();
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());

    // 3) Sandboxed native raycast LOS gate + grace window.
    // Install a minimal MIPS raycast stub at l.raycast_pc:
    //   addiu sp, sp, -40  (0x27bdffd8 = l.raycast_insn)
    //   lui   v0, 0x801d
    //   ori   v0, v0, 0x4334   -> returns pointer to hit_buf (0x801d4334)
    //   jr    ra
    //   addiu sp, sp, 40
    // Place face ptr at 0x801d4338 -> 0x80190000, face type at 0x80190006.
    set_actor(m, l, 2, 0, 0, 2000, 0);
    put32(m, l.raycast_pc + 0, l.raycast_insn);
    put32(m, l.raycast_pc + 4, 0x3c02801du);  // lui v0, 0x801d
    put32(m, l.raycast_pc + 8, 0x34424334u);  // ori v0, v0, 0x4334
    put32(m, l.raycast_pc + 12, 0x03e00008u); // jr ra
    put32(m, l.raycast_pc + 16, 0x27bd0028u); // addiu sp, sp, 40
    put32(m, l.raycast_hit_buf + 4, 0x80190000u);
    put16(m, 0x190006u, 0x0001u); // solid wall face -> LOS BLOCKED!

    assert(!Session::has_los(l, m.data(), 2));
    hc.note_middle_click();
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked()); // blocked by solid cover!

    // Transparent pass-through face (0x30) -> LOS CLEAR -> lock acquires!
    put16(m, 0x190006u, 0x0030u);
    assert(Session::has_los(l, m.data(), 2));
    hc.note_middle_click();
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(s.is_locked() && s.locked_slot == 2);

    // Enemy ducks behind solid cover (face type 0x01): holds during grace window, breaks on tick 12!
    put16(m, 0x190006u, 0x0001u);
    for (int f = 0; f < Session::kLosGraceFrames - 1; ++f) {
        s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
        assert(s.is_locked());
    }
    s.step(0x80000000u | l.tick_pc, r, m.data(), hc);
    assert(!s.is_locked());
}

} // namespace

int main() {
    for (auto* profile : {&ac1_profile, &moa_profile}) {
        const auto& l = *profile->layouts[0];
        std::vector<uint8_t> m(2097152);
        setup_layout(m, l);
        set_actor(m, l, 1, 300, 0, 2000, 0);
        Session session{};
        session.profile = profile;
        HostControls controls{};
        uint32_t regs[32]{};
        auto tick = [&]{ session.step(l.tick_pc, regs, m.data(), controls); };
        tick();
        controls.note_middle_click();
        tick();
        assert(session.is_locked() && session.locked_slot == 1);
        assert(get32(m, l.state + l.input) & 0x2000);
        session.step(l.cam3p_pc, regs, m.data(), controls);
        assert(get32(m, l.cam_struct + 44) != 0);
        put32(m, l.lock_flags, 0x400);
        tick();
        assert(!session.is_locked());
        put32(m, l.actor_base + 0x54 + l.actor_extra, 0);
        assert(!Session::overlay_valid(l, m.data()));
    }
    test_basic_divorce_and_auto_aim(pp_mission);
    test_basic_divorce_and_auto_aim(pp_arena);
    test_target_switch_and_break_and_death();
    test_arena_p2_isolation_and_guards(pp_profile, 0x3a8);
    test_arena_p2_isolation_and_guards(moa_profile, 0x3a0);
    test_ac6_range_fov_and_los_rules();
    std::puts("test_hard_lock: ALL PASSED");
    return 0;
}
