// Synthetic layouts only. No disc, snapshot or renderer required.
#include "model_test_rig.hpp"
#include "model_shadow.hpp"
#include <vector>
// Minimal host stubs for exercising the registered hook with synthetic RAM.
// All game layouts use fake actor and mesh records built by check() below.
#include "mod_runtime.h"
#include "gte.h"
#include "gpu_render.h"
#include "gpu_hd_textures.h"
#include "texture_image_decode.h"
#include <chrono>
#include <cstdio>
#include <fstream>

namespace {
uint8_t* memory;
uint8_t scratch[1024];
unsigned triangles;
uint64_t drawn_image;
int package_priority = 1;
bool allow_image;
int online;
void (*activate_parts)(), (*activate)(), (*reset_mods)(), (*restored)();
PSXRecompV4::ModPackage installed;
} // namespace
// Only the priority fixture may decode an image. The ordinary sample
// meshes must still use the flat draw path exclusively.
bool texture_image_probe(const uint8_t* bytes, size_t n, size_t, TextureImageProbe& probe, std::string&) {
    EXPECT_PART(allow_image && n == 1 && bytes[0] == 'P');
    probe = {1, 1, TextureImageFormat::Png};
    return true;
}
bool texture_image_decode(const uint8_t*, size_t, size_t, DecodedTextureImage& out, std::string&) {
    EXPECT_PART(allow_image);
    out.width = out.height = 1;
    out.allocate();
    std::memset(out.rgba.get(), 255, 4);
    return true;
}
extern "C" void gr_draw_model_triangle(const GrModelTriangle* tri) {
    EXPECT_PART(allow_image && tri && tri->image);
    drawn_image = tri->image;
    ++triangles;
}

namespace PSXRecompV4 {
int mod_runtime_active_priority() {
    return package_priority;
}
const ModPackage* mod_runtime_active_owner(std::string& feature) {
    feature = "head";
    return &installed;
}
bool mod_register_activation_plugin(const std::string& id, void (*fn)(), bool shared) {
    if (id == "ac.model.parts.v1" && shared) {
        activate_parts = fn;
        return true;
    }
    if (id != "ac.model.head.v1" || !shared)
        return false;
    activate = fn;
    return true;
}
bool mod_register_session_reset_plugin(const std::string& id, void (*fn)()) {
    if (id != "ac.model.head.v1" && id != "ac.model.parts.v1")
        return false;
    reset_mods = fn;
    return true;
}
bool mod_register_savestate_plugin(const std::string& id, void (*fn)()) {
    if (id != "ac.model.head.v1" && id != "ac.model.parts.v1")
        return false;
    restored = fn;
    return true;
}
} // namespace PSXRecompV4
extern "C" {
int g_psx_render_pass_active, sio1_link_active;
uint64_t s_frame_count;
int psx_netplay_active() {
    return online;
}
uint8_t* memory_get_ram_ptr() {
    return memory;
}
uint8_t* memory_get_scratchpad_ptr() {
    return scratch;
}
void gr_set_precise_triangle(int, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t) {}
void gr_set_depth_triangle(int, float, float, float) {}
void gr_set_perspective_triangle(int, float, float, float) {}
void gr_set_semi_transparency(int, int) {}
void gr_draw_flat_triangle(int, int, int, int, int, int, uint16_t) {
    ++triangles;
}
}

namespace {
using namespace acmodel;
using Gate = AcHardLock::Session;

bool check(Disc disc, const AcHardLock::Layout& layout, uint32_t bank, bool arena, uint32_t stride = 23) {
    std::vector<uint8_t> data(0x200000);
    auto* ram = data.data();
    auto word = [&](uint32_t a, uint32_t v) { Gate::put_u32(ram, a, v); };
    auto half = [&](uint32_t a, uint16_t v) { Gate::put_u16(ram, a, v); };
    auto link = [&](uint32_t a, uint32_t p) { word(a, 0x80000000u + p); };
    const uint32_t actor = layout.actor_base;
    constexpr uint32_t pose = 0x105000, model = 0x110000, head = 0x120000;
    word(layout.tick_pc, layout.tick_insn);
    word(layout.cam3p_pc, layout.cam3p_insn);
    word(actor, 1);
    link(actor + layout.off.actor_ctrl, layout.controller_pc);
    half(actor + layout.off.actor_ap, 1);
    half(layout.state + layout.off.alive, 1);
    if (arena)
        link(layout.active_state_ptr, layout.state);
    const auto item = layout.state + (disc == Disc::PP ? 0x285u : disc == Disc::MoA ? 0x27du : 0x27fu);
    const auto pose_offset = disc == Disc::MoA ? 0x68u : 0x60u;
    ram[item] = 5;
    link(actor + pose_offset, pose);
    link(pose + 0x1c, model);
    link(bank + 4 * 0x80, model);
    link(bank + 4 * 0xe2, head);
    word(model, 4096);
    word(model + 8, 12);
    word(model + 12, stride);
    word(model + 20, 3 * stride);
    word(head, 4096);
    word(head + 8, 12);
    word(head + 20, 3);
    for (uint32_t j = 0; j < 3; ++j) {
        const uint32_t src = head + 24 + j * 28;
        const uint32_t dst = model + 24 + (stride * (j + 1) - 1) * 28;
        const uint32_t v = head + 256 + j * 96;
        for (auto d : {src, dst}) {
            link(d, v);
            half(d + 4, 2);
            half(d + 6, 1);
            link(d + 8, v + 24);
            half(d + 12, 1);
            link(d + 16, v + 32);
            half(d + 20, 1);
            link(d + 24, v + 48);
        }
        half(dst + 14, 1);
        half(dst + 22, 0xe2);
    }
    Head h;
    const auto original = data;
    if (!resolve(ram, data.size(), disc, h) || data != original || h.count != 3 || h.arena != arena ||
        h.item != 5 || h.actor != actor || h.pose != pose || h.combined != model || h.head != head)
        return false;
    for (uint32_t j = 0; j < h.count; ++j) {
        const auto& p = h.parts[j];
        if (p.index != stride * (j + 1) - 1 || p.source_index != j || p.begin != head + 256 + 96 * j ||
            p.end != p.begin + 24)
            return false;
        for (uint32_t k = 0; k < j; ++k)
            if (p.begin < h.parts[k].end && h.parts[k].begin < p.end)
                return false;
    }
    // A single polygon with an attached ordering-table tag. Project it, then
    // make host and guest packet views identical again after a DMA overwrite.
    // A loader that only compares those two views would swallow the new face.
    memory = ram;
    acmodel::bind(disc);
    if (!ac_model_enabled)
        return false;
    constexpr uint32_t pool = 0x125000, tag = 0x126000;
    const uint32_t descriptor = model + 24 + (stride - 1) * 28;
    link(bank - 16, pool);
    uint32_t packet[4] = {0x200000ff, 0x00600060, 0x00600070, 0x00700070};
    uint32_t regs[32]{};
    const bool ac = disc == Disc::Ac10 || disc == Disc::Ac11;
    regs[31] = ac ? 0x58134 : disc == Disc::PP ? (arena ? 0x5752c : 0x564b8) : (arena ? 0x5f150 : 0x5e158);
    PSXRecomp::GTE::GTEState g;
    g.H = 256;
    g.RT[0][0] = g.RT[1][1] = g.RT[2][2] = 4096;
    g.TR[2] = 640;
    g.OFX = g.OFY = 100 * 65536;
    auto make_group = [&](unsigned fields = 0) {
        ++s_frame_count;
        Gate::put_u32(scratch, 16, 0x80000000u + descriptor);
        link(pool + 8, tag);
        word(tag, 4u << 24);
        for (uint32_t k = 0; k < 4; ++k)
            word(tag + 4 + 4 * k, packet[k]);
        for (uint32_t i = 0; i < 3; ++i) {
            regs[ac ? 5 : 6] = 0x80000000u + head + 256 + i * 8;
            std::memcpy(g.V0, ram + head + 256 + i * 8, 6);
            g.SXY[2] = int32_t(packet[i + 1]);
            if (i == 1)
                s_frame_count += fields;
            acmodel::project(regs, g, true);
        }
        link(pool + 8, tag + 20);
        Gate::put_u32(scratch, 16, 0);
        acmodel::project(regs, g, false);
    };
    auto draw = [&]() { return ac_model_face(tag + 4, packet, 4, 0, 0); };
    make_group(1);
    auto before = data;
    triangles = 0;
    if (!draw() || !triangles || draw() || data != before)
        return false;
    // Only AC1 may carry the exact same player into a control-locked exit.
    word(layout.lock_flags, 0x500);
    triangles = 0;
    make_group();
    if (bool(draw()) != ac || bool(triangles) != ac)
        return false;
    restored();
    make_group();
    if (draw())
        return false;
    if (ac) {
        auto play_then_lock = [&] {
            word(layout.lock_flags, 0);
            make_group();
            word(layout.lock_flags, 0x500);
        };
        play_then_lock();
        ram[item] = 6;
        make_group();
        if (draw())
            return false;
        ram[item] = 5;
        play_then_lock();
        half(actor + layout.off.actor_ap, 0);
        make_group();
        if (draw())
            return false;
        half(actor + layout.off.actor_ap, 1);
        play_then_lock();
        s_frame_count += 6;
        make_group();
        if (draw())
            return false;
        play_then_lock();
        for (int tick = 0; tick < 300; ++tick)
            make_group();
        if (!draw())
            return false;
        make_group();
        if (draw())
            return false;
    }
    word(layout.lock_flags, 0);
    triangles = 0;
    make_group();
    packet[1] ^= 1;
    word(tag + 8, packet[1]);
    if (draw())
        return false;
    make_group();
    restored();
    if (!ac_model_enabled || draw())
        return false;
    make_group();
    link(pose + 0x1c, model + 128);
    if (draw())
        return false;
    link(pose + 0x1c, model);
    make_group();
    s_frame_count += 7;
    if (draw())
        return false;
    make_group();
    online = 1;
    if (draw())
        return false;
    online = 0;
    make_group();
    sio1_link_active = 1;
    if (draw())
        return false;
    sio1_link_active = 0;
    g_psx_render_pass_active = 1;
    make_group();
    if (draw())
        return false;
    g_psx_render_pass_active = 0;
    if (draw() || triangles)
        return false;
    make_group();
    if (!draw() || !triangles)
        return false;
    memory = nullptr;
    acmodel::invalidate();
    data = original;
    ram = data.data();
    if (!resolve(ram, data.size(), disc, h))
        return false;
    ram[item] = 255;
    if (!resolve(ram, data.size(), disc, h) || h.item != -1 || h.count != 3)
        return false;
    ram[item] = 5;
    if (resolve(nullptr, data.size(), disc, h) || h.count || h.actor || h.item != -1 ||
        resolve(ram, data.size() - 1, disc, h) ||
        resolve(ram, data.size(), disc == Disc::PP ? Disc::Ac10 : Disc::PP, h))
        return false;
    auto rejects = [&](uint32_t a, uint32_t v) {
        auto prev = Gate::u32(ram, a);
        word(a, v);
        const bool closed = !resolve(ram, data.size(), disc, h) && !h.count && !h.head;
        word(a, prev);
        return closed;
    };
    if (!rejects(actor + layout.off.actor_ctrl, 0) || !rejects(actor + pose_offset, 0x801ffffc) ||
        !rejects(layout.lock_flags, 0x400) || !rejects(pose + 0x1c, 0) || !rejects(model + 12, 42) ||
        !rejects(head, 0xffffffffu) || !rejects(head + 8, 4092) || !rejects(head + 20, 127) ||
        !rejects(head + 24, 0) || !rejects(descriptor + 16, 0) || !rejects(descriptor + 20, 0xf20001u) ||
        !rejects(bank + 4 * 0xf2, 0x80000000u + head) || !rejects(bank + 4 * 0x81, 0x80000000u + model))
        return false;
    if (arena && (!rejects(layout.replay_flag, 1) || !rejects(layout.active_state_ptr, 0)))
        return false;
    // Keep source and destination links equal so only the range check
    // catches a partial overlap with the first head record.
    const uint32_t second = model + 24 + (2 * stride - 1) * 28;
    link(head + 24 + 28, head + 264);
    if (!rejects(second, 0x80000000u + head + 264))
        return false;
    link(head + 24 + 28, head + 352);
    if (!resolve(ram, data.size(), disc, h))
        return false;

    constexpr uint32_t foreign = 0x130000, other_pose = pose + 0x100;
    const uint32_t other = actor + layout.actor_stride;
    word(other, 1);
    if (!rejects(other + pose_offset, 0x80000000u + pose))
        return false;
    link(other + pose_offset, other_pose);
    if (!rejects(other_pose + 0x1c, 0x80000000u + model))
        return false;
    link(other_pose + 0x1c, foreign);
    word(foreign, 4096);
    word(foreign + 8, 12);
    word(foreign + 20, 1);
    half(foreign + 24 + 4, 1);
    link(foreign + 24, foreign + 256);
    if (!resolve(ram, data.size(), disc, h) || !rejects(foreign + 24, 0x80000000u + head + 264))
        return false;
    half(model + 24 + 4, 1);
    return rejects(model + 24, 0x80000000u + head + 264);
}
} // namespace

namespace {
constexpr uint32_t table = 0x1a5f34;
void scene(Rig& f, unsigned mode = 0) {
    const auto& l = AcHardLock::ac1_mission;
    std::memcpy(f.bytes.data() + table, f.bytes.data() + Rig::bank, 1024);
    f.word(l.tick_pc, l.tick_insn);
    f.word(l.cam3p_pc, l.cam3p_insn);
    f.word(l.actor_base, 1);
    f.link(l.actor_base + l.off.actor_ctrl, mode ? 0x8238cu : l.controller_pc);
    f.half(l.actor_base + l.off.actor_ap, 1);
    f.half(l.state + l.off.alive, 1);
    f.bytes[l.state + 0x27a] = uint8_t(mode);
    f.link(l.actor_base + 0x60, f.owner.pose);
}

bool mode_pair(unsigned stride, unsigned mode) {
    Rig f(stride);
    scene(f, mode);
    acmodel::Head h;
    return acmodel::resolve(f.bytes.data(), f.bytes.size(), acmodel::Disc::Ac10, h);
}

enum class Change { Control, Alias, Retarget, SameFieldAlias, SameFieldStride, Oversize };

bool draw(Change change, S target = S::ForearmRight) {
    Rig f(23);
    scene(f);
    memory = f.bytes.data();
    triangles = 0;
    drawn_image = 0;
    acmodel::bind(acmodel::Disc::Ac10);
    EXPECT_PART(ac_model_enabled);
    const auto i = f.index(target);
    const auto d = f.at(i);
    const auto p = f.ram().ptr(d);
    const auto prim = f.ram().ptr(d + 16);
    f.paired_link(i, 24, prim + 24);
    f.shape(i, 0, 6, 1);
    for (auto a : {d, f.src(i)}) {
        f.half(a + 6, 0);
        f.half(a + 14, 0);
    }
    // One plain synthetic quad, six unique projected vertices, no effect lane.
    f.word(prim, 0x28000405);
    for (unsigned j = 0; j < 4; ++j)
        f.half(prim + 10 + 2 * j, 16 * j);
    constexpr uint32_t pool = 0x60000, begin = 0x60100;
    constexpr uint32_t packet[] = {0x280000ff, 0x00600060, 0x00600070, 0x00700070, 0x00700060};
    f.link(table - 16, pool);
    f.link(pool + 8, begin);
    f.word(begin, 5u << 24);
    std::memcpy(memory + begin + 4, packet, sizeof(packet));
    uint32_t regs[32]{};
    regs[31] = 0x58134;
    PSXRecomp::GTE::GTEState g{};
    g.H = 256;
    g.RT[0][0] = g.RT[1][1] = g.RT[2][2] = 4096;
    g.TR[2] = 640;
    g.OFX = g.OFY = 100 * 65536;
    ++s_frame_count;
    Gate::put_u32(scratch, 16, 0x80000000u + d);
    for (unsigned j = 0; j < 6; ++j) {
        for (unsigned k = 0; k < 3; ++k)
            f.half(p + 8 * j + 2 * k, (j >> k & 1u) * (change == Change::Oversize && k == 1 ? 3400 : 10));
        regs[5] = 0x80000000u + p + 8 * j;
        std::memcpy(g.V0, memory + p + 8 * j, 6);
        g.SXY[2] = int32_t(j < 4 ? packet[j + 1] : 0x00800080u + j);
        acmodel::project(regs, g, true);
    }
    f.link(pool + 8, begin + 24);
    Gate::put_u32(scratch, 16, 0);
    acmodel::project(regs, g, false);

    if (change == Change::Alias || change == Change::SameFieldAlias)
        f.link(table + 4 * 0xf3, Rig::base(0xe3));
    if (change == Change::Retarget)
        f.half(f.src(i) + 22, i + 1);
    if (change == Change::SameFieldStride)
        f.word(Rig::model + 12, 25);
    if (change == Change::Alias || change == Change::Retarget || change == Change::Control) {
        ++s_frame_count;
        acmodel::project(regs, g, false);
    }
    const int replaced = ac_model_face(begin + 4, packet, 5, 0, 0);
    EXPECT_PART(bool(replaced) == bool(triangles));
    memory = nullptr;
    acmodel::invalidate();
    return replaced != 0;
}

// Synthetic GTE samples and ordering-table packets. A failed validation must
// preserve every native shadow packet, including quads consumed out of order.
enum class ShadowFault {
    None,
    BodyAbsent,
    NotFlat,
    WrongJoint,
    WrongLink,
    MutatedGP0,
    MutatedShape,
    Invalidated,
    Peer,
    Online,
    WrongIndex,
    MissVertex,
    WrongColor,
    Aged,
    WrongController
};
struct ShadowLayout {
    U vertices, quads, triangles;
};
// An effect can project vertices with the previous floor descriptor still
// in scratch. Only allow a known boundary after a complete floor group.
enum class Tail {
    Clear, PointA, PointB, Partial, Extra, BadJoint, Unknown, Recycled, TimedOut,
    Reserve32, Reserve40, BadMarker, BadSize, SameDescriptor, UnknownReservation
};

enum class ContactCase { Single, Interleaved, Corrupt, PeerAfterFirst, ChangedOffset, Expired, Restored, NextTilted };

void check_shadow(ShadowFault fault, unsigned s, S part, Disc disc = Disc::Ac10,
                  ShadowLayout layout = {8, 6, 0}, ContactCase test = ContactCase::Single,
                  Tail tail = Tail::Clear) {
    const bool interleave = test != ContactCase::Single;
    const bool corrupt = test == ContactCase::Corrupt;
    Rig f(s);
    scene(f, s == 23 ? 0 : s == 17 ? 1 : 2);
    memory = f.bytes.data();
    triangles = 0;
    const bool tilted = test == ContactCase::NextTilted;
    if (!tilted)
        acmodel::bind(disc);
    EXPECT_PART(ac_model_enabled);
    const U i = f.index(part), d = f.at(i), p = f.ram().ptr(d);
    const U prim = Rig::base(0xe1) + 0x1300;
    f.paired_link(i, 16, prim);
    f.paired_link(i, 24, prim + 48);
    f.shape(i, 0, 6, interleave ? 2 : 1);
    for (auto x : {d, f.src(i)}) {
        f.half(x + 6, 0);
        f.half(x + 14, 0);
    }
    f.word(prim, 0x28000405);
    for (U j = 0; j < 4; ++j)
        f.half(prim + 10 + 2 * j, 16 * j);
    constexpr U pool = 0x60000, first = 0x81000;
    const U tag = tilted ? 0x60600 : 0x60100;
    const U jnt = first + 124 * (s - 1 - i), sh = f.at(i, 1), q = Rig::base(0xe1) + 0x1540, shape = q + 0x180;
    f.link(f.owner.pose + 32, first);
    f.half(jnt + 18, i);
    for (U a : {f.src(i, 1), sh}) {
        f.word(a + 4, layout.vertices);
        f.word(a + 12, 1);
        f.half(a + 20, layout.quads + layout.triangles);
        f.link(a, q);
        f.link(a + 8, q + 192);
        f.link(a + 16, shape);
    }
    f.link(table - 16, pool);
    f.link(pool + 8, tag);
    f.word(tag, 5u << 24);
    const U body[] = {0x280000ff, 0x00600060, 0x00600070, 0x00700070, 0x00700060};
    std::memcpy(memory + tag + 4, body, sizeof body);
    const U nearFace[] = {0x280000ff, body[2], body[1], body[4], body[3]};
    if (interleave) {
        f.word(prim + 20, 0x28000405);
        for (U j = 0; j < 4; ++j)
            f.half(prim + 30 + 2 * j, 16 * (j ^ 1));
        f.word(tag + 24, 5u << 24);
        std::memcpy(memory + tag + 28, nearFace, sizeof nearFace);
    }
    U regs[32]{};
    regs[31] = 0x58134;
    PSXRecomp::GTE::GTEState g;
    g.H = 256;
    g.RT[0][0] = g.RT[1][1] = g.RT[2][2] = 4096;
    g.TR[2] = 640;
    g.OFX = g.OFY = 100 * 65536;
    ++s_frame_count;
    Gate::put_u32(scratch, 16, 0x80000000u + d);
    if (fault != ShadowFault::BodyAbsent) {
        for (U j = 0; j < 6; ++j) {
            for (U k = 0; k < 3; ++k)
                f.half(p + 8 * j + 2 * k, (j >> k & 1u) * 100);
            regs[5] = 0x80000000u + p + 8 * j;
            std::memcpy(g.V0, memory + p + j * 8, 6);
            g.SXY[2] = int32_t(j < 4 ? body[1 + j] : 0x00800080u + j);
            acmodel::project(regs, g, true);
        }
    }
    Gate::put_u32(scratch, 16, 0x80000000u + sh);
    const U start = tag + (interleave ? 48 : 24);
    f.link(pool + 8, start);
    regs[31] = fault == ShadowFault::WrongLink ? 0x58134 : 0x57a84;
    regs[16] = 0x80000000u + jnt + 56 + (fault == ShadowFault::WrongJoint ? 124 : 0);
    if (fault != ShadowFault::NotFlat)
        g.RT[1][1] = 0;
    if (tilted) {
        g.RT[1][2] = -1024;
        g.RT[2][2] = 3966;
    }
    g.TR[1] = 210;
    U xy[20]{};
    for (U j = 0; j < layout.vertices; ++j) {
        for (U k = 0; k < 3; ++k)
            f.half(q + 8 * j + 2 * k, (j >> k & 1u) * 170);
        regs[5] = 0x80000000u + q + 8 * j;
        std::memcpy(g.V0, memory + q + j * 8, 6);
        g.SZ[3] = uint16_t(g.TR[2] + g.RT[2][2] * g.V0[2] / 4096);
        const auto y = g.TR[1] + g.RT[1][2] * g.V0[2] / 4096;
        xy[j] = (100 + y * g.H / g.SZ[3]) * 65536 + 100 + g.V0[0] * g.H / g.SZ[3];
        g.SXY[2] = int32_t(xy[j]);
        if (j || fault != ShadowFault::MissVertex)
            acmodel::project(regs, g, true);
    }
    // Extra triangle records are not part of the native floor pass.
    for (U j = 0; j < layout.triangles; ++j)
        f.word(shape + 16 * j, 0x20000304);
    const U firstQuad = shape + 16 * layout.triangles;
    for (U j = 0; j < layout.quads; ++j) {
        const U a = start + 24 * j, t = firstQuad + 20 * j;
        f.word(t, 0x28000405);
        f.word(a, 0x05000000);
        f.word(a + 4, (fault == ShadowFault::WrongColor && j == 4) ? 0x28070707 : 0x280a0a0a);
        for (U k = 0; k < 4; ++k) {
            const U v = (j + k * 3) % layout.vertices;
            f.half(t + 10 + 2 * k, 16 * v);
            f.word(a + 8 + 4 * k, xy[v]);
        }
    }
    if (fault == ShadowFault::WrongIndex)
        f.half(firstQuad + 10, 16 * layout.vertices);
    const U end = start + 24 * layout.quads;
    f.link(pool + 8, end);
    const bool reserve = tail == Tail::Reserve32 || tail == Tail::Reserve40;
    if (reserve || tail == Tail::BadMarker || tail == Tail::BadSize ||
        tail == Tail::SameDescriptor || tail == Tail::UnknownReservation) {
        const U length = tail == Tail::Reserve40 || tail == Tail::BadSize ? 40 : 32;
        f.word(end + 4, tail == Tail::BadMarker ? 0x00808081 : 0x00808080);
        f.link(pool + 8, end + length);
        if (tail != Tail::SameDescriptor)
            Gate::put_u32(scratch, 16, 0);
        regs[31] = tail == Tail::Reserve40 ? 0x60950 : tail == Tail::UnknownReservation ? 0x77770 : 0x60a8c;
        acmodel::project(regs, g, true);
    } else if (tail != Tail::Clear) {
        if (tail == Tail::Partial)
            f.link(pool + 8, end - 24);
        if (tail == Tail::Extra)
            f.link(pool + 8, end + 32);
        if (tail == Tail::TimedOut)
            s_frame_count += 3;
        if (tail == Tail::Recycled)
            f.link(table - 16, pool + 256);
        regs[31] = tail == Tail::PointB ? 0x61eb8 :
                   tail == Tail::BadJoint ? 0x57a84 : tail == Tail::Unknown ? 0x77770 : 0x61d10;
        regs[16] += 124;
        acmodel::project(regs, g, true);
        // Unrelated packets appended to the same pool must remain native.
        f.link(pool + 8, end + 40);
        f.link(table - 16, pool);
    }
    Gate::put_u32(scratch, 16, 0);
    acmodel::project(regs, g, false);
    if (fault == ShadowFault::Peer)
        f.link(table + 4 * 0xf3, Rig::base(0xe1));
    if (fault == ShadowFault::Invalidated)
        restored();
    if (fault == ShadowFault::MutatedGP0)
        f.word(start + 8, 0x99);
    if (fault == ShadowFault::MutatedShape)
        f.half(f.src(i, 1) + 4, 7);
    if (fault == ShadowFault::Online)
        online = 1;
    if (fault == ShadowFault::Aged)
        s_frame_count += 7;
    if (fault == ShadowFault::WrongController)
        f.word(AcHardLock::ac1_mission.actor_base + AcHardLock::ac1_mission.off.actor_ctrl, 0);
    // Issue the last allocated body quad first, then shadow quads in
    // reverse order, then the near body quad, as in a guest ordering table.
    if (corrupt)
        f.word(tag + 8, 0x99);
    if (interleave) {
        EXPECT_PART(ac_model_face(tag + 28, nearFace, 5, 0, 0) == !corrupt);
        EXPECT_PART(triangles == 0);
        if (test == ContactCase::PeerAfterFirst)
            f.link(table + 4 * 0xf3, Rig::base(0xe1));
        if (test == ContactCase::Expired)
            s_frame_count += 7;
        if (test == ContactCase::Restored)
            restored();
    }
    const bool recognized = reserve || tail == Tail::Clear || tail == Tail::PointA || tail == Tail::PointB;
    const bool floorAllowed = recognized && fault == ShadowFault::None &&
                              (!interleave || tilted || test == ContactCase::Interleaved ||
                               test == ContactCase::ChangedOffset);
    const auto frozen = f.bytes;
    unsigned replaced = 0;
    for (U j = layout.quads; j-- > 0;) {
        U cmd[5];
        U ptr = start + 24 * j + 4;
        std::memcpy(cmd, memory + ptr, sizeof cmd);
        const unsigned before = triangles;
        replaced += ac_model_face(ptr, cmd, 5, 0, 0);
        if (interleave && floorAllowed)
            EXPECT_PART(j + 1 == layout.quads ? triangles > before : triangles == before);
        EXPECT_PART(!ac_model_face(ptr, cmd, 5, 0, 0));
    }
    online = 0;
    EXPECT_PART(replaced == (floorAllowed ? layout.quads : 0));
    EXPECT_PART((triangles > 0) == floorAllowed);
    if (interleave) {
        const unsigned floor = triangles;
        const bool draw = tilted || test == ContactCase::Interleaved;
        EXPECT_PART(ac_model_face(tag + 4, body, 5, test == ContactCase::ChangedOffset, 0) == draw);
        EXPECT_PART(draw ? triangles > floor : triangles == floor);
        EXPECT_PART(!ac_model_face(tag + 4, body, 5, 0, 0));
    }
    if (reserve) {
        U extra[7];
        std::memcpy(extra, memory + end + 4, sizeof extra);
        EXPECT_PART(!ac_model_face(end + 4, extra, 7, 0, 0));
    }
    EXPECT_PART(frozen == f.bytes);
    // An expired, unfinished batch must not reserve the same slot on
    // the next field. Use a new DMA range without resetting the session.
    if (test == ContactCase::Expired)
        check_shadow(fault, s, part, disc, layout, ContactCase::NextTilted);
    acmodel::invalidate();
    memory = nullptr;
}

// Two isolated tread pads. No support polygon may fill the open
// space between them. The unindexed registration point cannot cast.
void check_tread_gap() {
    Mesh mesh;
    mesh.positions = {{-.5f, 0, -.4f}, {-.16f, 0, -.4f}, {-.5f, 0, .4f}, {-.16f, 0, .4f},
                      { .5f, 0, -.4f}, { .16f, 0, -.4f}, { .5f, 0, .4f}, { .16f, 0, .4f},
                      {  8.f, 0, 8.f}};
    mesh.triangles = {{0, 1, 2, 0, true}, {1, 2, 3, 0, true},
                      {4, 5, 6, 0, true}, {5, 6, 7, 0, true}};
    const auto bands = shadow::support(mesh, Slot::TankBase);
    EXPECT_PART(bands.size() == 4);
    struct V { int32_t fx, fy; float z; };
    shadow::Outline<V> outline;
    const auto project = [](Point p, V& v) {
        v = {int32_t(p.x * 64 * 65536), int32_t(p.z * 64 * 65536), 512.f};
        return true;
    };
    EXPECT_PART(outline.prepare(bands, project, {}, 6, true));
    unsigned left = 0, right = 0;
    for (U k = 0; k < 6; ++k)
        outline.emit(k, [&](V a, V b, V c) {
            EXPECT_PART(k == 0);
            EXPECT_PART((a.fx < 0) == (b.fx < 0) && (b.fx < 0) == (c.fx < 0));
            EXPECT_PART(std::abs(b.fx) <= 32 * 65536 && std::abs(c.fx) <= 32 * 65536);
            ++(a.fx < 0 ? left : right);
        });
    EXPECT_PART(left && right && left + right == outline.count);
    EXPECT_PART(!shadow::contact(Slot::Head) && !shadow::contact(Slot::BladeLeft));
}
// A mapped triangle is distinguishable from the flat Solstice forearm at
// the actual draw hook. The production decoder has its own image tests.
void mapped_arm(const std::filesystem::path& root) {
    std::string json = R"({
        "asset":{"version":"2.0"},"nodes":[{"mesh":0}],"materials":[{"doubleSided":true}],
        "meshes":[{"primitives":[{"attributes":{"POSITION":0,"TEXCOORD_0":1},"indices":2,"material":0}]}],
        "buffers":[{"byteLength":64}],
        "bufferViews":[{"buffer":0,"byteLength":60,"byteStride":20},
                       {"buffer":0,"byteOffset":60,"byteLength":3}],
        "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},
                     {"bufferView":0,"byteOffset":12,"componentType":5126,"count":3,"type":"VEC2"},
                     {"bufferView":1,"componentType":5121,"count":3,"type":"SCALAR"}]
    })";
    while (json.size() % 4)
        json += ' ';
    const uint32_t header[] = {0x46546c67, 2, uint32_t(json.size() + 92), uint32_t(json.size()), 0x4e4f534a};
    const uint32_t bin[] = {64, 0x004e4942};
    const float points[][5] = {{0, 0, 0, 0, 0}, {1, 0, 0, 1, 0}, {0, 1, 1, 0, 1}};
    const uint8_t indices[] = {0, 1, 2, 0};
    std::ofstream file(root / "forearm-right.glb", std::ios::binary);
    auto put = [&](const auto& block) { file.write(reinterpret_cast<const char*>(&block), sizeof(block)); };
    put(header);
    file << json;
    put(bin);
    put(points);
    put(indices);
    EXPECT_PART(file.good());
    std::ofstream(root / "forearm-right.albedo.png", std::ios::binary).put('P');
}

void check_priority(const std::filesystem::path& examples) {
    namespace fs = std::filesystem;
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root = fs::temp_directory_path() / ("ac1-model-priority-" + std::to_string(nonce));
    EXPECT_PART(fs::create_directory(root));
    mapped_arm(root);
    EXPECT_PART(fs::create_directory(root / "bad"));
    std::ofstream(root / "bad" / "forearm-right.glb", std::ios::binary) << "invalid";
    const auto arms = examples / "solstice-arms";
    unsigned serial = 0;
    auto offer = [&](const fs::path& path, int priority) {
        installed.id = "fixture.pack-" + std::to_string(++serial);
        installed.root = path;
        package_priority = priority;
        activate_parts();
    };
    reset_mods();
    allow_image = true;
    // The runtime assigns every installed package a unique, positive rank.
    offer(examples / "solstice-core", 1);
    offer(root, 2);
    EXPECT_PART(draw(Change::Control) && triangles == 1 && drawn_image);
    const auto low = drawn_image;
    GpuHdTextureImage lease{}, unused{};
    EXPECT_PART(gr_acquire_model_image(low, &lease));
    offer(arms, 100000);
    EXPECT_PART(draw(Change::Control) && triangles > 1 && !drawn_image);
    EXPECT_PART(!gr_acquire_model_image(low, &unused) && lease.rgba[0] == 255);
    gr_release_model_image(&lease);
    activate_parts(); // Duplicate registration by the same owner.
    offer(root, 3);
    EXPECT_PART(!draw(Change::Control) && draw(Change::Control, S::Torso));
    offer(root, 100001);
    EXPECT_PART(draw(Change::Control) && triangles == 1 && drawn_image && drawn_image != low);
    const auto high = drawn_image;
    offer(arms, 1024);
    offer(root / "bad", 2000000000);
    restored();
    EXPECT_PART(draw(Change::Control) && drawn_image == high);
    offer(root, 100002);
    EXPECT_PART(draw(Change::Control) && drawn_image && drawn_image != high);
    EXPECT_PART(!gr_acquire_model_image(high, &unused));
    const auto duplicate = drawn_image;
    activate_parts();
    EXPECT_PART(!draw(Change::Control) && !gr_acquire_model_image(duplicate, &unused));
    offer(arms, 2000000001);
    EXPECT_PART(draw(Change::Control) && triangles > 1 && !drawn_image);
    EXPECT_PART(draw(Change::Control, S::Torso));
    reset_mods();
    offer(root, 1);
    EXPECT_PART(draw(Change::Control) && drawn_image);
    const auto last = drawn_image;
    reset_mods();
    EXPECT_PART(!gr_acquire_model_image(last, &unused));
    allow_image = false;
    fs::remove_all(root);
}

void check_shadows(const std::filesystem::path& examples) {
    reset_mods();
    installed.root = examples / "solstice-legs";
    installed.id = "fixture.duplicate-legs";
    package_priority = 1;
    activate_parts();
    activate_parts();
    acmodel::bind(Disc::Ac10);
    EXPECT_PART(!ac_model_enabled);
    // A later owner can replace the rejected duplicate, including floor contacts.
    installed.id = "fixture.legs";
    package_priority = 2;
    activate_parts();
    for (unsigned k = 0; k <= unsigned(ShadowFault::WrongController); ++k) {
        const auto fault = ShadowFault(k);
        check_shadow(fault, 23, S::ShinLeft);
        check_shadow(fault, 25, S::QuadLowerRearRight);
        check_shadow(fault, 17, S::TankBase);
    }
    constexpr ShadowLayout profiles[] = {{8, 5, 0},   {8, 6, 0},   {10, 7, 2}, {12, 10, 0},
                                         {14, 11, 2}, {16, 12, 0}, {20, 16, 4}};
    for (Disc disc : {Disc::Ac10, Disc::Ac11})
        for (const auto& profile : profiles) {
            check_shadow(ShadowFault::None, 23, S::ShinLeft, disc, profile);
            check_shadow(ShadowFault::WrongIndex, 23, S::ShinLeft, disc, profile);
        }
    for (Disc disc : {Disc::Ac10, Disc::Ac11}) {
        for (auto test : {ContactCase::Corrupt, ContactCase::PeerAfterFirst, ContactCase::ChangedOffset,
                          ContactCase::Restored, ContactCase::Expired, ContactCase::Interleaved})
            check_shadow(ShadowFault::None, 17, S::TankBase, disc, {14, 11, 2}, test);
        check_shadow(ShadowFault::None, 25, S::QuadLowerRearRight, disc, {8, 6, 0}, ContactCase::Interleaved);
        for (auto tail : {Tail::PointA, Tail::PointB, Tail::Reserve32, Tail::Reserve40}) {
            check_shadow(ShadowFault::None, 25, S::QuadLowerRearRight, disc, {8, 6, 0}, ContactCase::Interleaved, tail);
            for (auto fault : {ShadowFault::MissVertex, ShadowFault::WrongColor, ShadowFault::WrongJoint,
                               ShadowFault::WrongLink, ShadowFault::MutatedGP0, ShadowFault::Peer})
                check_shadow(fault, 25, S::QuadLowerRearRight, disc, {8, 6, 0}, ContactCase::Single, tail);
        }
        for (auto tail : {Tail::Partial, Tail::Extra, Tail::BadJoint, Tail::Unknown, Tail::Recycled, Tail::TimedOut,
                          Tail::BadMarker, Tail::BadSize, Tail::SameDescriptor, Tail::UnknownReservation})
            check_shadow(ShadowFault::None, 25, S::QuadLowerRearRight, disc, {8, 6, 0}, ContactCase::Single, tail);
        check_shadow(ShadowFault::None, 23, S::ShinLeft, disc, {8, 6, 0}, ContactCase::Interleaved);
    }
    reset_mods();
    std::fprintf(stderr, "PASS player shadow ownership and packet checks\n");
}
} // namespace

bool check_ownership(const std::filesystem::path& examples) {
    reset_mods();
    installed.id = "fixture.arms";
    package_priority = 2;
    installed.root = examples / "solstice-arms";
    activate_parts();
    installed.id = "fixture.core";
    package_priority = 1;
    installed.root = examples / "solstice-core";
    activate_parts();
    EXPECT_PART(draw(Change::Control, S::Torso));
    EXPECT_PART(draw(Change::Control));
    EXPECT_PART(mode_pair(17, 1) && mode_pair(25, 2));
    unsigned failures = 0;
    auto reject = [&](const char* name, bool accepted) {
        std::fprintf(stderr, "%s %s\n", accepted ? "FAIL" : "PASS", name);
        failures += unsigned(accepted);
    };
    reject("oversized body primitive", draw(Change::Oversize));
    reject("next-field peer alias", draw(Change::Alias));
    reject("next-field changed target", draw(Change::Retarget));
    reject("same-field peer alias", draw(Change::SameFieldAlias));
    reject("same-field corrupt stride", draw(Change::SameFieldStride));
    reject("compact mode with quad stride", mode_pair(25, 1));
    reject("quad mode with compact stride", mode_pair(17, 2));
    // An overlapping package wins its own slots without affecting the torso.
    installed.id = "fixture.second-arms";
    installed.root = examples / "solstice-arms";
    package_priority = 3;
    activate_parts();
    EXPECT_PART(draw(Change::Control));
    activate_parts(); // A malformed duplicate affects only the repeated slots.
    EXPECT_PART(!draw(Change::Control));
    EXPECT_PART(draw(Change::Control, S::Torso));
    reset_mods();
    return !failures;
}

int main(int argc, char** argv) {
    using acmodel::Disc;
    if (argc != 2 || !reset_mods || !activate || !activate_parts || !restored)
        return 2;
    if (!check_ownership(std::filesystem::path(argv[1]).parent_path()))
        return 6;
    check_tread_gap();
    check_priority(std::filesystem::path(argv[1]).parent_path());
    check_shadows(std::filesystem::path(argv[1]).parent_path());
    installed.id = "fixture.head";
    installed.root = argv[1];
    reset_mods();
    package_priority = 0; // No active installed rank.
    activate();
    acmodel::bind(Disc::Ac10);
    EXPECT_PART(!ac_model_enabled);
    package_priority = 1;
    activate();
    acmodel::bind(Disc::Unknown);
    if (ac_model_enabled)
        return 3;
    activate();
    acmodel::bind(Disc::Ac10);
    if (ac_model_enabled)
        return 4;
    reset_mods();
    acmodel::bind(Disc::Ac10);
    if (ac_model_enabled)
        return 5;
    activate();
    return check(Disc::Ac10, AcHardLock::ac1_mission, 0x1a5f34, false, 17) &&
                   check(Disc::Ac10, AcHardLock::ac1_mission, 0x1a5f34, false, 25) &&
                   check(Disc::Ac10, AcHardLock::ac1_mission, 0x1a5f34, false) &&
                   check(Disc::Ac11, AcHardLock::ac1_mission, 0x1a5f34, false) &&
                   check(Disc::PP, AcHardLock::pp_mission, 0x1a16d4, false) &&
                   check(Disc::PP, AcHardLock::pp_arena, 0x193b8c, true) &&
                   check(Disc::MoA, AcHardLock::moa_mission, 0x1b3e54, false) &&
                   check(Disc::MoA, AcHardLock::moa_arena, 0x1a686c, true)
               ? 0
               : 1;
}
