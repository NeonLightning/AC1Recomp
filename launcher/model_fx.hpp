#pragma once
#include "model_head.hpp"
#include <array>
#include <cstdint>

// Call only for a currently validated player attachment.
// The enclosing renderer owns the active-scene, actor, pose, caller and DMA guards.
namespace acmodel::fx {
using U = std::uint32_t;
using owner_detail::Block;
using owner_detail::Ram;
constexpr U vertices = 512, faces = 512, span = 0x4000;
enum class Lane : std::uint8_t { Unknown, Body, Effect };

struct Capture {
    std::array<U, vertices> xy{};
    std::array<bool, vertices> seen{};
    U count{};
    bool invalid{};

    // Use (sourceAddress - part.begin) / 8 after checking alignment, V0 and pose.
    // Repeated screen points are valid. Repeated input ordinals are not.
    bool add(U ordinal, U sxy) noexcept {
        if (invalid || ordinal >= vertices || seen[ordinal]) {
            invalid = true;
            return false;
        }
        seen[ordinal] = true;
        xy[ordinal] = sxy;
        ++count;
        return true;
    }
};

struct Split {
    std::array<std::uint16_t, faces> command{}; // Byte offset from DMA begin to GP0 word.
    std::array<Lane, faces> lane{};
    U count{}, body{}, effect{}, expected_fx{};
    bool active{}, stock_only_fx{};
    std::array<U, vertices / 32> fx_refs{};
    bool fx_point(U i) const noexcept { return i < vertices && (fx_refs[i / 32] & (1u << (i % 32))); }
    bool complete_fx() const noexcept { return active && effect && effect == expected_fx; }
};

namespace detail {
inline U corners(U op) noexcept {
    return (op & 8) ? 4 : 3;
}
inline U step(U op) noexcept {
    return 1u + !!(op & 4) + !!(op & 16);
}
inline U words(U op) noexcept {
    return corners(op) * step(op) + !(op & 16);
}

struct Key {
    U code;              // Opcode and word count.
    std::array<U, 4> xy; // GP0 vertex order. The fourth word is zero for triangles.
};
struct Entry {
    Key key;
    Lane lane;
    U remaining;
};

// The table is built once per finished descriptor, never during DMA playback.
// Same-lane coincident faces have bounded multiplicity. A cross-lane collision
// can never authorize either substitution.
struct Table {
    std::array<std::uint16_t, 2 * faces> slots{};
    std::array<Entry, faces> entries;
    U used = 0;

    Entry* find(const Key& key, Lane lane = Lane::Unknown) noexcept {
        U hash = key.code;
        for (U v : key.xy)
            hash = (hash ^ v) * 16777619u;
        hash ^= hash >> 16;
        for (U i = 0; i < slots.size(); ++i) {
            auto& id = slots[(hash + i) & (slots.size() - 1)];
            if (!id) {
                if (lane == Lane::Unknown || used == faces)
                    return nullptr;
                entries[used] = {key, lane, 0};
                id = static_cast<std::uint16_t>(++used);
            }
            Entry& entry = entries[id - 1];
            if (entry.key.code == key.code && entry.key.xy == key.xy)
                return &entry;
        }
        return nullptr;
    }
    bool insert(const Key& key, Lane lane) noexcept {
        Entry* e = find(key, lane);
        if (!e)
            return false;
        if (e->lane != lane)
            e->lane = Lane::Unknown;
        ++e->remaining;
        return true;
    }
    Lane take(const Key& key) noexcept {
        Entry* e = find(key);
        // A raw textured body can be emitted with flat or Gouraud modulation.
        // The packet has already passed its own GP0 length/step checks.
        const U dst = key.code & 255u;
        // The raw bit may be cleared on a flat source with optional
        // Gouraud lighting, or on a Gouraud source of the same stride.
        // Keep primitive type and transparency intact in both cases.
        const bool shaded = dst == 0x24 || dst == 0x26 || dst == 0x2c || dst == 0x2e || dst == 0x34 ||
                            dst == 0x36 || dst == 0x3c || dst == 0x3e;
        const U src = shaded ? (dst & ~0x10u) | 1u : 0u;
        const U gouraud = shaded && (dst & 0x10u) ? dst | 1u : 0u;
        for (U candidate : {src, gouraud}) {
            if (!candidate)
                continue;
            Entry* alt = find(Key{candidate | (words(candidate) << 8), key.xy});
            if (alt) {
                // Reject any competing origin, including an exhausted exact
                // entry. Every shaded variant debits the same raw source.
                if (e || alt->lane != Lane::Body)
                    return Lane::Unknown;
                e = alt;
            }
        }
        if (!e || !e->remaining || e->lane == Lane::Unknown)
            return Lane::Unknown;
        --e->remaining;
        return e->lane;
    }
};

struct Format {
    U bytes, first, stride;
};
inline bool format(U mode, U flags, bool tracked_weapon, Format& fmt) noexcept {
    // The alternate tracked right-hand mesh includes unlit texture records.
    // They omit normals, so their vertex offsets differ from shaded records.
    if (flags) {
        if (!tracked_weapon || flags != 1 || (mode != 0x27 && mode != 0x2f))
            return false;
        fmt = mode == 0x27 ? Format{28, 20, 2} : Format{32, 24, 2};
    } else if (tracked_weapon && mode == 0x30)
        fmt = {20, 10, 4};
    else if (mode == 0x20 || mode == 0x22)
        fmt = {16, 10, 2};
    else if (mode >= 0x24 && mode <= 0x27)
        fmt = {24, 18, 2};
    else if (mode == 0x28)
        fmt = {20, 10, 2};
    else if (mode >= 0x2c && mode <= 0x2f)
        fmt = {32, 22, 2};
    else if (mode >= 0x34 && mode <= 0x37)
        fmt = {28, 18, 4};
    else if (mode >= 0x3c && mode <= 0x3f)
        fmt = {36, 22, 4};
    else if (mode == 0xa0)
        fmt = {16, 8, 2};
    else if (mode == 0xa4 || mode == 0xa6)
        fmt = {28, 20, 2};
    else if (mode == 0xac || mode == 0xae)
        fmt = {32, 24, 2};
    else
        return false;
    return true;
}

inline bool linked(const Ram& m, U bank, const Part& a, U begin, U end, Block& src) noexcept {
    constexpr U limit = owner_detail::limit;
    Block combined;
    if (!m.bytes || bank < 0x10000 || bank > limit - 0x400 || (bank & 3) ||
        !m.block(m.ptr(bank + 4 * 0x80), combined) || a.index >= combined.count ||
        combined.at(a.index) != a.descriptor)
        return false;
    const U stride = m.w(combined.list - 12);
    if ((stride != 17 && stride != 23 && stride != 25) || combined.count != 3 * stride ||
        a.index / stride == 1)
        return false;
    const U d = a.descriptor, tag = m.h(d + 22);
    if (tag < 0xe0 || tag > 0xe7 || !m.block(m.ptr(bank + 4 * tag), src) ||
        (src.base < combined.end && combined.base < src.end) || a.source_index >= src.count ||
        (begin < src.end && src.base < end) || (begin < combined.end && combined.base < end) ||
        src.at(a.source_index) != a.source || src.count % 3)
        return false;
    // Only the first source bank retains the target ordinal. Validate the
    // actual descriptor and all payload references in the selected bank.
    const U width = src.count / 3;
    if (!width || width != m.w(src.list - 12) || a.source_index / width != a.index / stride ||
        m.h(src.at(a.source_index % width) + 22) != a.index % stride || !m.same(d, a.source) ||
        ((m.h(d + 14) ^ m.h(a.source + 14)) & 255))
        return false;
    const U size = m.span(d);
    return m.ptr(d) == a.begin && src.payload(a.begin, size) && a.begin + size == a.end &&
           m.ptr(d + 8) == a.normals && src.payload(a.normals, 8 * m.h(d + 12)) &&
           m.ptr(d + 16) == a.primitives && src.payload(a.primitives, 4) && m.ptr(d + 24) == a.extra &&
           src.payload(a.extra, 4);
}

inline bool source(const Ram& m, U bank, const Part& a, const Capture& v, U begin, U end, Table& table,
                   Split& result) noexcept {
    Block src;
    if (v.invalid || !linked(m, bank, a, begin, end, src))
        return false;
    const U d = a.descriptor;
    const U primary = m.h(d + 4), aux = m.h(d + 6), total = primary + aux;
    const U ordinary = m.h(d + 20), effects = m.h(d + 14) & 255;
    const bool tracked_weapon = !aux && !effects && primary == 81 && ordinary == 83 && m.h(d + 12) == 58 &&
                                m.h(d + 22) == 0xe5 && src.count == 3 && a.source_index == 2 &&
                                a.index == 40;
    // A third-pass right foot can have two primary-only quads.
    // Admit the body, but never make these extras eligible for replacement.
    result.stock_only_fx = !aux && effects == 2 && primary == 14 && ordinary == 12 && m.h(d + 22) == 0xe1 &&
                           src.count == 21 && a.source_index == 20 && a.index == 52;
    if (primary < 3 || !ordinary || (primary == 3 && ordinary == 1) || total > vertices ||
        ordinary + effects > faces || (bool(aux) != bool(effects) && !result.stock_only_fx) ||
        (v.count != primary && v.count != total))
        return false;
    for (U i = 0; i < v.count; ++i)
        if (!v.seen[i])
            return false;
    result.active = aux && v.count == total;
    result.expected_fx = effects;

    // Never follow a corrupt length into another source array, including
    // the next descriptor's normals, primitive records or attachment data.
    U p = a.primitives, stop = src.end;
    for (U j = 0; j < src.count; ++j)
        for (U field : {0u, 8u, 16u, 24u}) {
            const U q = m.ptr(src.at(j) + field);
            if (p < q && q < stop)
                stop = q;
        }
    for (U i = 0; i < ordinary + effects; ++i) {
        if (stop - p < 4)
            return false;
        const U header = m.w(p), mode = header >> 24, op = mode & 127u;
        const bool extra = i >= ordinary;
        if (extra && result.stock_only_fx && mode != 0xac)
            return false;
        Format fmt{};
        if (!format(mode, (header >> 16) & 255, tracked_weapon, fmt) || extra != bool(mode & 128) ||
            (header & 255) != words(op) || 4 * (1 + ((header >> 8) & 255)) != fmt.bytes ||
            fmt.bytes > stop - p)
            return false;
        Key key{op | (words(op) << 8), {}};
        bool projected = true;
        U first = vertices, second = vertices;
        bool distinct = false;
        for (U j = 0; j < corners(op); ++j) {
            const U index = m.h(p + fmt.first + fmt.stride * j);
            const U ordinal = index >> 4; // Loaded indices are 16-byte offsets.
            if ((index & 15) || ordinal >= (extra ? total : primary))
                return false;
            if (extra && result.active)
                result.fx_refs[ordinal / 32] |= 1u << (ordinal % 32);
            if (first == vertices)
                first = ordinal;
            else if (ordinal != first) {
                if (second == vertices)
                    second = ordinal;
                else if (second != ordinal)
                    distinct = true;
            }
            if (!v.seen[ordinal])
                projected = false;
            else
                key.xy[j] = v.xy[ordinal];
        }
        if (!distinct)
            return false; // Reject malformed indices, not coincident pixels.
        // A small set of weapon effects references only body points. Retain
        // those keys even when dormant, so they never become body evidence.
        if (projected && !table.insert(key, extra ? Lane::Effect : Lane::Body))
            return false;
        p += fmt.bytes;
    }
    return !effects || p == stop;
}
} // namespace detail

// On false, out is empty. On success, it describes every complete polygon
// in the bounded allocation, in allocation order. Submission order may differ.
// Any unmatched packet, overclaim or ambiguous tuple restores the whole group.
inline bool resolve(const Ram& m, U bank, const Part& a, const Capture& v, U begin, U end,
                    Split& out) noexcept {
    out = {};
    if (!begin || end <= begin || end > owner_detail::limit || end - begin > span || ((begin | end) & 3))
        return false;
    detail::Table table;
    Split result;
    if (!detail::source(m, bank, a, v, begin, end, table, result))
        return false;
    for (U p = begin; p < end;) {
        const U n = m.w(p) >> 24;
        if (n < 4 || n > 12 || 4 * (1 + n) > end - p || result.count == faces)
            return false;
        const U op = m.w(p + 4) >> 24;
        if (op < 0x20 || op > 0x3f || n != detail::words(op))
            return false;
        detail::Key key{op | (n << 8), {}};
        for (U j = 0; j < detail::corners(op); ++j)
            key.xy[j] = m.w(p + 8 + 4 * detail::step(op) * j);
        const Lane lane = table.take(key);
        if (lane == Lane::Unknown || (lane == Lane::Effect && !result.active && !result.stock_only_fx))
            return false;
        result.command[result.count] = static_cast<std::uint16_t>(p + 4 - begin);
        result.lane[result.count++] = lane;
        if (lane == Lane::Body)
            ++result.body;
        else
            ++result.effect;
        p += 4 * (n + 1);
    }
    out = result;
    return true;
}
} // namespace acmodel::fx
