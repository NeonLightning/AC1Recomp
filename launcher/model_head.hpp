#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include "hard_lock.hpp"
#include "ac_model.h"

namespace acmodel {

// All addresses are byte offsets in guest RAM. End offsets are exclusive.
struct Part {
    uint32_t index{}, source_index{}, descriptor{}, source{};
    uint32_t begin{}, end{}, normals{}, primitives{}, extra{};
};
struct Head {
    uint32_t actor{}, pose{}, bank{}, combined{}, combined_end{}, head{}, head_end{};
    uint32_t count{}, pose_offset{}, stride{}, list{}, controller{};
    const AcHardLock::Layout* layout{};
    int item = -1; // Equipment menu ordinal only. Never used to select geometry.
    bool arena{};
    std::array<Part, 3> parts{};

    bool same_attachment(const Head& other) const {
        if (!count || count != other.count || layout != other.layout || actor != other.actor ||
            stride != other.stride || list != other.list || controller != other.controller ||
            pose != other.pose || combined != other.combined || combined_end != other.combined_end ||
            bank != other.bank || head != other.head || head_end != other.head_end || item != other.item)
            return false;
        for (uint32_t i = 0; i < count; ++i) {
            const Part& a = parts[i];
            const Part& b = other.parts[i];
            if (a.descriptor != b.descriptor || a.source != b.source || a.begin != b.begin ||
                a.end != b.end || a.normals != b.normals || a.primitives != b.primitives ||
                a.extra != b.extra)
                return false;
        }
        return true;
    }
};

namespace owner_detail {
constexpr uint32_t limit = 0x200000;
struct Block {
    uint32_t base{}, end{}, list{}, count{};
    uint32_t at(uint32_t i) const { return list + 28 * i; }
    bool contains(uint32_t p) const { return base <= p && p < end; }
    bool payload(uint32_t p, uint32_t n) const { return p >= at(count) && p < end && n <= end - p; }
};

struct Ram {
    const uint8_t* bytes;
    uint32_t w(uint32_t a) const { return AcHardLock::Session::u32(bytes, a); }
    uint32_t h(uint32_t a) const { return AcHardLock::Session::u16(bytes, a); }
    uint32_t ptr(uint32_t a) const {
        const uint32_t v = w(a);
        return v >= 0x80010000u && v < 0x80200000u && !(v & 3) ? v - 0x80000000u : 0;
    }
    bool block(uint32_t p, Block& b) const {
        if (!p || p > limit - 12)
            return false;
        const uint32_t n = w(p), t = w(p + 8);
        if (n < 24 || n > limit - p || t < 12 || (t & 3) || t > n - 12)
            return false;
        const uint32_t count = w(p + t + 8);
        if (!count || count > 127 || count > (n - t - 12) / 28)
            return false;
        b = {p, p + n, p + t + 12, count};
        return true;
    }
    uint32_t span(uint32_t d) const { return 8 * (h(d + 4) + h(d + 6)); }

    // In RAM the loader has relocated all four pointers. Two flag words
    // (+14 and +22) are retagged during assembly and need not match.
    bool same(uint32_t d, uint32_t src) const {
        return w(d) == w(src) && w(d + 4) == w(src + 4) && w(d + 8) == w(src + 8) &&
               h(d + 12) == h(src + 12) && w(d + 16) == w(src + 16) && h(d + 20) == h(src + 20) &&
               w(d + 24) == w(src + 24);
    }
    bool touches(uint32_t d, const Block& part) const {
        const uint32_t p = ptr(d);
        return (p && p < part.end && p + span(d) > part.base) || part.contains(ptr(d + 8)) ||
               part.contains(ptr(d + 16)) || part.contains(ptr(d + 24));
    }

    bool collect(Head& out, const Block& model, const Block& part) const {
        // Biped, tracked and quadruped assemblies occupy different numbers
        // of records. The three render banks must agree with the live table.
        const uint32_t stride = w(model.list - 12);
        if ((stride != 17 && stride != 23 && stride != 25) || model.count != 3 * stride ||
            part.count != out.parts.size())
            return false;
        unsigned seen = 0;
        for (uint32_t i = 0; i < model.count; ++i) {
            const uint32_t d = model.at(i);
            if (!touches(d, part))
                continue;
            // Match the last record of each bank through its relocated links.
            if (i % stride != stride - 1 || h(d + 22) != 0xe2 || out.count >= part.count)
                return false;
            uint32_t j = 0;
            while (j < part.count && !same(d, part.at(j)))
                ++j;
            if (j == part.count || (seen & (1u << j)))
                return false;
            const uint32_t p = ptr(d), n = span(d);
            if (!n || !h(d + 20) || !part.payload(p, n) || !part.payload(ptr(d + 8), 8 * h(d + 12)) ||
                !part.payload(ptr(d + 16), 4 * h(d + 20)) || !part.payload(ptr(d + 24), 4))
                return false;
            for (uint32_t k = 0; k < out.count; ++k)
                if (p < out.parts[k].end && out.parts[k].begin < p + n)
                    return false;
            out.parts[out.count++] = {i, j, d, part.at(j), p, p + n, ptr(d + 8), ptr(d + 16), ptr(d + 24)};
            seen |= 1u << j;
        }
        return out.count == part.count;
    }

    // Reject shared vertex ownership, including indirect links from another
    // actor. Empty and unrelated non-PA bank entries have no descriptors.
    bool exclusive(const Head& out, const Block& part, const AcHardLock::Layout& scene,
                   uint32_t self = 0xe2) const {
        const auto shared = [&](uint32_t p) {
            if (!p)
                return false;
            if (p == out.combined || part.contains(p))
                return true;
            Block other;
            if (!block(p, other))
                return false;
            for (uint32_t j = 0; j < other.count; ++j)
                if (touches(other.at(j), part))
                    return true;
            return false;
        };
        // The same foreign model often appears via both a pose and the bank.
        // Only reuse the check inside this sample, never across frames.
        for (uint32_t i = 0; i < 256; ++i) {
            if (i == 0x80 || i == self)
                continue;
            if (shared(ptr(out.bank + 4 * i)))
                return false;
        }
        for (uint32_t i = 1; i < scene.actor_count; ++i) {
            const uint32_t a = out.actor + i * scene.actor_stride;
            if (!w(a))
                continue;
            const uint32_t pose = ptr(a + out.pose_offset);
            if (!pose || pose > limit - 32)
                continue;
            if (pose == out.pose)
                return false;
            const auto foreign = ptr(pose + 0x1c);
            if (i < 0x62 && foreign == ptr(out.bank + 4 * (0x80 + i)))
                continue;
            if (shared(foreign))
                return false;
        }
        return true;
    }
};
} // namespace owner_detail

// The tracked and four-legged control paths have a second callback.
// Require the matching movement mode as well as the scene signatures.
// Keep this separate from targeting and input, which have their own rules.
inline bool live_model_scene(const AcHardLock::Layout& scene, const uint8_t* ram, uint32_t stride = 0) {
    using Gate = AcHardLock::Session;
    if (Gate::overlay_valid(scene, ram))
        return true;
    uint32_t controller, mode;
    switch (scene.controller_pc) {
    case 0x8080c:
        controller = 0x8238c;
        mode = 0x27a;
        break;
    case 0x7e2d0:
        controller = 0x7fe0c;
        mode = 0x280;
        break;
    case 0x7e920:
        controller = 0x804d0;
        mode = 0x280;
        break;
    case 0x86840:
        controller = 0x88364;
        mode = 0x278;
        break;
    case 0x86e30:
        controller = 0x889f8;
        mode = 0x278;
        break;
    default:
        return false;
    }
    const auto id = ram[scene.state + mode];
    if (id != 1 && id != 2)
        return false;
    if (stride && stride != (id == 1 ? 17u : 25u))
        return false;
    auto alternate = scene;
    alternate.controller_pc = controller;
    return Gate::overlay_valid(alternate, ram);
}

// Sample on the owning thread at a stable draw boundary. Never retain offsets
// across a scene, equipment change, state restore or failed resolution.
inline bool resolve(const uint8_t* ram, std::size_t size, Disc disc, Head& out) noexcept {
    using namespace owner_detail;
    using Gate = AcHardLock::Session;
    out = {};
    if (!ram || size < limit ||
        (disc != Disc::Ac10 && disc != Disc::Ac11 && disc != Disc::PP && disc != Disc::MoA))
        return false;
    const bool ac = live_model_scene(AcHardLock::ac1_mission, ram);
    const bool pp = live_model_scene(AcHardLock::pp_mission, ram);
    const bool pp_arena = live_model_scene(AcHardLock::pp_arena, ram);
    const bool moa = live_model_scene(AcHardLock::moa_mission, ram);
    const bool moa_arena = live_model_scene(AcHardLock::moa_arena, ram);
    if (int(ac) + int(pp) + int(pp_arena) + int(moa) + int(moa_arena) != 1 ||
        (pp || pp_arena) != (disc == Disc::PP) || (moa || moa_arena) != (disc == Disc::MoA))
        return false;
    const auto& scene = ac         ? AcHardLock::ac1_mission
                        : pp       ? AcHardLock::pp_mission
                        : pp_arena ? AcHardLock::pp_arena
                        : moa      ? AcHardLock::moa_mission
                                   : AcHardLock::moa_arena;
    if (!Gate::is_p1_active(scene, ram) || !Gate::can_lock_now(scene, ram))
        return false;

    Head next;
    const Ram m{ram};
    next.layout = &scene;
    next.actor = scene.actor_base;
    next.arena = pp_arena || moa_arena;
    next.pose_offset = disc == Disc::MoA ? 0x68 : 0x60;
    next.pose = m.ptr(next.actor + next.pose_offset);
    next.bank = ac ? 0x1a5f34 : pp ? 0x1a16d4 : pp_arena ? 0x193b8c : moa ? 0x1b3e54 : 0x1a686c;
    next.combined = m.ptr(next.bank + 4 * 0x80);
    next.head = m.ptr(next.bank + 4 * 0xe2);
    Block model, part;
    if (!next.pose || next.pose > limit - 32 || m.ptr(next.pose + 0x1c) != next.combined ||
        !m.block(next.combined, model) || !m.block(next.head, part) ||
        (model.base < part.end && part.base < model.end))
        return false;
    next.stride = m.w(model.list - 12);
    next.list = model.list;
    next.controller = m.ptr(next.actor + scene.off.actor_ctrl);
    if (next.controller != scene.controller_pc) {
        Block lower;
        if (!live_model_scene(scene, ram, next.stride) || !m.block(m.ptr(next.bank + 4 * 0xe1), lower) ||
            lower.count != (next.stride == 17 ? 3u : 27u))
            return false;
        const auto hip = model.at(next.stride - 3);
        if (model.count != 3 * next.stride || m.h(hip + 22) != 0xe1 || !m.same(hip, lower.at(0)))
            return false;
    }
    next.combined_end = model.end;
    next.head_end = part.end;
    if (!m.collect(next, model, part) || !m.exclusive(next, part, scene))
        return false;
    const int item = ram[scene.state + (ac ? 0x27f : disc == Disc::PP ? 0x285 : 0x27d)];
    if (item < (ac ? 10 : 18))
        next.item = item;
    out = next;
    return true;
}
} // namespace acmodel
