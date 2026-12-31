#pragma once
#include "model_head.hpp"

namespace acmodel {
// One rigid mesh per articulated component. Only these fixed names are
// accepted. Installed packages never provide indices, pointers or code.
enum class Slot : uint8_t {
    Head,
    Torso,
    Pelvis,
    ThighLeft,
    ShinLeft,
    FootLeft,
    ThighRight,
    ShinRight,
    FootRight,
    TankBase,
    QuadUpperFrontLeft,
    QuadLowerFrontLeft,
    QuadUpperFrontRight,
    QuadLowerFrontRight,
    QuadUpperRearLeft,
    QuadLowerRearLeft,
    QuadUpperRearRight,
    QuadLowerRearRight,
    ShoulderLeft,
    UpperArmLeft,
    ForearmLeft,
    HandLeft,
    ShoulderRight,
    UpperArmRight,
    ForearmRight,
    WeaponArmLeft,
    WeaponArmRight,
    WeaponShoulderLeft,
    WeaponShoulderRight,
    WeaponUpperArmLeft,
    WeaponUpperArmRight,
    WeaponForearmLeft,
    WeaponForearmRight,
    BoosterLeft,
    BoosterRight,
    RifleRight,
    BladeLeft,
    BackWeaponLeft,
    BackSecondaryLeft,
    BackWeaponRight,
    BackSecondaryRight,
    None
};
constexpr size_t pieces = size_t(Slot::None);
inline constexpr std::array<const char*, pieces> filenames = {{"head.glb",
                                                               "torso.glb",
                                                               "pelvis.glb",
                                                               "thigh-left.glb",
                                                               "shin-left.glb",
                                                               "foot-left.glb",
                                                               "thigh-right.glb",
                                                               "shin-right.glb",
                                                               "foot-right.glb",
                                                               "tank-base.glb",
                                                               "quad-upper-front-left.glb",
                                                               "quad-lower-front-left.glb",
                                                               "quad-upper-front-right.glb",
                                                               "quad-lower-front-right.glb",
                                                               "quad-upper-rear-left.glb",
                                                               "quad-lower-rear-left.glb",
                                                               "quad-upper-rear-right.glb",
                                                               "quad-lower-rear-right.glb",
                                                               "shoulder-left.glb",
                                                               "upper-arm-left.glb",
                                                               "forearm-left.glb",
                                                               "hand-left.glb",
                                                               "shoulder-right.glb",
                                                               "upper-arm-right.glb",
                                                               "forearm-right.glb",
                                                               "weapon-arm-left.glb",
                                                               "weapon-arm-right.glb",
                                                               "weapon-shoulder-left.glb",
                                                               "weapon-shoulder-right.glb",
                                                               "weapon-upper-arm-left.glb",
                                                               "weapon-upper-arm-right.glb",
                                                               "weapon-forearm-left.glb",
                                                               "weapon-forearm-right.glb",
                                                               "booster-left.glb",
                                                               "booster-right.glb",
                                                               "rifle-right.glb",
                                                               "blade-left.glb",
                                                               "back-weapon-left.glb",
                                                               "back-secondary-left.glb",
                                                               "back-weapon-right.glb",
                                                               "back-secondary-right.glb"}};

namespace rig {
using U = uint32_t;
using owner_detail::Block;
using owner_detail::Ram;

struct Mount {
    U index;
    Slot slot;
};

// Classify the entire source bank. Hidden or culled joints in a draw
// cannot turn a segmented weapon into a pair of one-piece cannons.
enum class WeaponLayout : uint8_t { None, Single, Jointed };
inline WeaponLayout weapon_layout(const Ram& m, const Block& src) noexcept {
    if (src.count != 24 || m.w(src.list - 12) != 8)
        return WeaponLayout::None;
    U mask = 0;
    for (U j = 0; j < 8; ++j) {
        const U d = src.at(j);
        const U vertices = m.h(d + 4), faces = m.h(d + 20);
        if ((!vertices && !faces) || (vertices == 3 && faces == 1))
            continue;
        if (vertices < 3 || !faces)
            return WeaponLayout::None;
        mask |= 1u << j;
    }
    if (mask == 0x11)
        return WeaponLayout::Single;
    return mask == 0x77 ? WeaponLayout::Jointed : WeaponLayout::None;
}

// The player assembly has three passes. A descriptor is eligible only
// at its exact attachment point and in its actual source bank. In
// particular a built-in arm weapon occupies the normal right gun row.
inline Mount locate(U stride, U tag, U width, U j, WeaponLayout layout = WeaponLayout::None) noexcept {
    using S = Slot;
    const Mount invalid{0, S::None};
    if ((stride != 17 && stride != 23 && stride != 25) || j >= width)
        return invalid;
    const U q = stride == 25 ? 4 : 0;
    switch (tag) {
    case 0xe0:
        if (width == 1)
            return {stride - 2, S::Torso};
        break;
    case 0xe1:
        if (stride == 17 && width == 1)
            return {14, S::TankBase};
        if (stride == 23 && width == 7) {
            constexpr S legs[] = {S::Pelvis,     S::ThighLeft, S::ShinLeft, S::FootLeft,
                                  S::ThighRight, S::ShinRight, S::FootRight};
            return {j ? 12 - j : 20, legs[j]};
        }
        if (stride == 25 && width == 9) {
            constexpr Mount quad[] = {{22, S::Pelvis},
                                      {13, S::QuadUpperFrontLeft},
                                      {12, S::QuadLowerFrontLeft},
                                      {11, S::QuadUpperFrontRight},
                                      {10, S::QuadLowerFrontRight},
                                      {3, S::QuadUpperRearLeft},
                                      {2, S::QuadLowerRearLeft},
                                      {1, S::QuadUpperRearRight},
                                      {0, S::QuadLowerRearRight}};
            return quad[j];
        }
        break;
    case 0xe2:
        if (width == 1)
            return {stride - 1, S::Head};
        break;
    case 0xe3:
        if (width == 7) {
            constexpr S arms[] = {S::ShoulderLeft,  S::UpperArmLeft,  S::ForearmLeft, S::HandLeft,
                                  S::ShoulderRight, S::UpperArmRight, S::ForearmRight};
            return {stride - 4 - j, arms[j]};
        }
        if (width == 8 && layout == WeaponLayout::Single && (j == 0 || j == 4))
            return {stride - 4 - j, j ? S::WeaponArmRight : S::WeaponArmLeft};
        if (width == 8 && layout == WeaponLayout::Jointed && j != 3 && j != 7) {
            constexpr S guns[] = {
                S::WeaponShoulderLeft,  S::WeaponUpperArmLeft,  S::WeaponForearmLeft, S::None,
                S::WeaponShoulderRight, S::WeaponUpperArmRight, S::WeaponForearmRight};
            return {stride - 4 - j, guns[j]};
        }
        break;
    case 0xe4:
        if (width == 2)
            return {q + 2 - j, j ? S::BoosterRight : S::BoosterLeft};
        break;
    case 0xe5:
        if (width == 1)
            return {stride - 11, S::RifleRight};
        break;
    case 0xe6:
        if (width == 2)
            return {q + 4 - j, j ? S::BackSecondaryLeft : S::BackWeaponLeft};
        break;
    case 0xe7:
        if (width == 2)
            return {q + (j ? 0u : 5u), j ? S::BackSecondaryRight : S::BackWeaponRight};
        break;
    }
    return invalid;
}

struct Binding {
    Part part{};
    U tag{}, base{}, width{}, primary{};
    Slot slot = Slot::None;
    U face_count{}, effect_count{}, normal_count{};
    bool matches(const Binding& now) const {
        return slot == now.slot && tag == now.tag && base == now.base && width == now.width &&
               primary == now.primary && face_count == now.face_count && effect_count == now.effect_count &&
               normal_count == now.normal_count && part.index == now.part.index &&
               part.source_index == now.part.source_index && part.source == now.part.source &&
               part.descriptor == now.part.descriptor && part.begin == now.part.begin &&
               part.end == now.part.end && part.normals == now.part.normals &&
               part.primitives == now.part.primitives && part.extra == now.part.extra;
    }
    bool valid(const Ram& m, const Head& owner) const {
        const auto d = part.descriptor;
        if (!d || m.h(d + 22) != tag || m.ptr(owner.bank + 4 * tag) != base || m.ptr(d) != part.begin ||
            m.ptr(d + 8) != part.normals || m.ptr(d + 16) != part.primitives ||
            m.ptr(d + 24) != part.extra || m.h(d + 4) != primary || m.span(d) != part.end - part.begin ||
            m.h(d + 20) != face_count || m.h(d + 12) != normal_count ||
            (m.h(d + 14) & 255) != effect_count || !m.same(d, part.source))
            return false;
        if (slot == Slot::Head)
            return true;
        if (!width || !owner.stride || (m.h(part.source + 14) & 255) != effect_count)
            return false;
        const U first = part.source - 28 * (part.source_index / width) * width;
        return m.h(first + 22) == part.index % owner.stride;
    }

    // The pose can keep the same helmet while a limb is being replaced.
    // Check the live assembly and any peer aliases immediately before
    // committing a lane. Later polygons still require matching bytes.
    bool owned(const Ram& m, const Head& owner) const {
        Block model, src;
        if (!owner.layout || !m.block(owner.combined, model) || model.end != owner.combined_end ||
            model.list != owner.list || model.count != 3 * owner.stride ||
            m.w(model.list - 12) != owner.stride || part.index >= model.count ||
            model.at(part.index) != part.descriptor || !m.block(base, src) ||
            (src.base < model.end && model.base < src.end) || src.count != 3 * width ||
            part.source_index >= src.count || src.at(part.source_index) != part.source ||
            (slot == Slot::Head ? src.end != owner.head_end : m.w(src.list - 12) != width) ||
            !src.payload(part.begin, part.end - part.begin) ||
            !src.payload(part.normals, 8 * normal_count) || !src.payload(part.primitives, 4 * face_count) ||
            !src.payload(part.extra, 4))
            return false;
        if (tag == 0xe3 && width == 8 &&
            locate(owner.stride, tag, width, part.source_index % width, weapon_layout(m, src)).slot != slot)
            return false;
        return m.exclusive(owner, src, *owner.layout, tag);
    }
};

struct Assembly {
    std::array<Binding, 75> rows{};
    const Binding* find(U d, const Head& a) const {
        if (d < a.list || (d - a.list) % 28)
            return nullptr;
        const U i = (d - a.list) / 28;
        if (i >= rows.size() || rows[i].part.descriptor != d)
            return nullptr;
        return &rows[i];
    }
    template <class Requested> void build(const Head& a, const Ram& m, Requested wants) {
        rows = {};
        if (a.count != 3 || !a.layout || (a.stride != 17 && a.stride != 23 && a.stride != 25))
            return;
        if (wants(Slot::Head)) {
            for (U j : {0u, 2u}) {
                const auto& link = a.parts[j];
                const U d = link.descriptor;
                if (link.index >= rows.size())
                    continue;
                rows[link.index] = {link,       0xe2,       a.head,      1,
                                    m.h(d + 4), Slot::Head, m.h(d + 20), m.h(d + 14) & 255,
                                    m.h(d + 12)};
            }
        }
        for (U tag : {0xe0u, 0xe1u, 0xe3u, 0xe4u, 0xe5u, 0xe6u, 0xe7u}) {
            Block src;
            if (!m.block(m.ptr(a.bank + 4 * tag), src) || src.count % 3 || src.count > 27 ||
                (src.base < a.combined_end && a.combined < src.end))
                continue;
            const U width = src.count / 3;
            if (width != m.w(src.list - 12))
                continue;
            const auto weapons = tag == 0xe3 && width == 8 ? weapon_layout(m, src) : WeaponLayout::None;
            bool checked = false;
            for (U j = 0; j < width; ++j) {
                const auto mount = locate(a.stride, tag, width, j, weapons);
                if (mount.slot == Slot::None ||
                    !(wants(mount.slot) ||
                      (width == 7 && mount.slot == Slot::ForearmLeft && wants(Slot::BladeLeft))))
                    continue;
                if (m.h(src.at(j) + 22) != mount.index)
                    continue;
                if (!checked) {
                    if (!m.exclusive(a, src, *a.layout, tag))
                        break;
                    checked = true;
                }
                for (U pass : {0u, 2u}) {
                    const U i = pass * a.stride + mount.index, k = pass * width + j;
                    const U d = a.list + i * 28, source = src.at(k);
                    if (m.h(d + 22) != tag || !m.same(d, source) ||
                        ((m.h(d + 14) ^ m.h(source + 14)) & 255))
                        continue;
                    const U primary = m.h(d + 4), n = m.span(d), faces = m.h(d + 20);
                    const U p = m.ptr(d), normals = m.ptr(d + 8), primitives = m.ptr(d + 16),
                            extra = m.ptr(d + 24);
                    if (primary < 3 || !faces || (primary == 3 && faces == 1) || !src.payload(p, n) ||
                        !src.payload(normals, 8 * m.h(d + 12)) || !src.payload(primitives, 4 * faces) ||
                        !src.payload(extra, 4))
                        continue;
                    // The same range must not be another component's vertex data.
                    bool alias = false;
                    for (U pos = 0; pos < src.count; ++pos) {
                        if (pos == k)
                            continue;
                        const U other = src.at(pos), q = m.ptr(other);
                        if (q && q < p + n && p < q + m.span(other)) {
                            alias = true;
                            break;
                        }
                    }
                    if (alias)
                        continue;
                    rows[i] = {{i, k, d, source, p, p + n, normals, primitives, extra},
                               tag,
                               src.base,
                               width,
                               primary,
                               mount.slot,
                               faces,
                               m.h(d + 14) & 255,
                               m.h(d + 12)};
                }
            }
        }
    }
};
} // namespace rig
} // namespace acmodel
