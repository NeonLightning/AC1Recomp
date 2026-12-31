#pragma once
// Offline C++17 test for the component selector. Invented layout and zeroed RAM only.
// Exercise ordinary and alternate passes without signatures, renderers, or disc input.
#include "../launcher/model_parts.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {
using S = acmodel::Slot;
using U = uint32_t;
using acmodel::owner_detail::Block;
using acmodel::owner_detail::Ram;
using acmodel::rig::Assembly;
using acmodel::rig::locate;
using acmodel::rig::WeaponLayout;
using Gate = AcHardLock::Session;

void require(bool value, int line, const char* expression) {
    if (!value) {
        std::fprintf(stderr, "model_parts_test:%d: %s\n", line, expression);
        std::exit(EXIT_FAILURE);
    }
}
#define EXPECT_PART(expr) require(bool(expr), __LINE__, #expr)

// Independent table, in combined order from index zero. Repeated owner tags have
// their own local ordinal. The right-hand position belongs to E3/7 for integrated
// weapons, and has no accessory role in that case.
struct Row {
    U tag, j;
    S slot;
};
std::vector<Row> layout(U stride, bool integrated) {
    std::vector<Row> rows;
    if (stride == 25) {
        rows = {{0xe1, 8, S::QuadLowerRearRight},
                {0xe1, 7, S::QuadUpperRearRight},
                {0xe1, 6, S::QuadLowerRearLeft},
                {0xe1, 5, S::QuadUpperRearLeft}};
    }
    rows.insert(rows.end(), {{0xe7, 1, S::BackSecondaryRight},
                             {0xe4, 1, S::BoosterRight},
                             {0xe4, 0, S::BoosterLeft},
                             {0xe6, 1, S::BackSecondaryLeft},
                             {0xe6, 0, S::BackWeaponLeft},
                             {0xe7, 0, S::BackWeaponRight}});
    if (stride == 23) {
        rows.insert(rows.end(), {{0xe1, 6, S::FootRight},
                                 {0xe1, 5, S::ShinRight},
                                 {0xe1, 4, S::ThighRight},
                                 {0xe1, 3, S::FootLeft},
                                 {0xe1, 2, S::ShinLeft},
                                 {0xe1, 1, S::ThighLeft}});
    } else if (stride == 25) {
        rows.insert(rows.end(), {{0xe1, 4, S::QuadLowerFrontRight},
                                 {0xe1, 3, S::QuadUpperFrontRight},
                                 {0xe1, 2, S::QuadLowerFrontLeft},
                                 {0xe1, 1, S::QuadUpperFrontLeft}});
    }
    rows.push_back(integrated ? Row{0xe3, 7, S::None} : Row{0xe5, 0, S::RifleRight});
    rows.insert(rows.end(), {{0xe3, 6, S::ForearmRight},
                             {0xe3, 5, S::UpperArmRight},
                             {0xe3, 4, S::ShoulderRight},
                             {0xe3, 3, S::HandLeft},
                             {0xe3, 2, S::ForearmLeft},
                             {0xe3, 1, S::UpperArmLeft},
                             {0xe3, 0, S::ShoulderLeft},
                             {0xe1, 0, stride == 17 ? S::TankBase : S::Pelvis},
                             {0xe0, 0, S::Torso},
                             {0xe2, 0, S::Head}});
    if (integrated) {
        constexpr S guns[] = {
            S::WeaponForearmRight, S::WeaponUpperArmRight, S::WeaponShoulderRight, S::None,
            S::WeaponForearmLeft,  S::WeaponUpperArmLeft,  S::WeaponShoulderLeft};
        for (U i = 0; i < 7; ++i)
            rows[stride - 10 + i].slot = guns[i];
    }
    EXPECT_PART(rows.size() == stride);
    return rows;
}

struct Rig {
    static constexpr U bank = 0x11000, model = 0x12000, block_size = 0x2000;
    static constexpr U peer = 0x50000, pose2 = 0x54000;
    static U base(U tag) { return 0x20000 + (tag - 0xe0) * block_size; }
    static U entry(U tag) { return bank + 4 * tag; }
    static U descriptor(U block, U i) { return block + 24 + 28 * i; }
    static U data_at(U tag, U k) { return base(tag) + 0x400 + 128 * k; }

    std::vector<uint8_t> bytes;
    AcHardLock::Layout scene{};
    acmodel::Head owner{};
    Assembly rig{};
    U stride;
    std::vector<Row> rows;
    std::array<U, 8> widths{};
    Ram ram() const { return {bytes.data()}; }
    U width(U tag) const { return widths[tag - 0xe0]; }
    U at(U i, U pass = 0) const { return descriptor(model, i + pass * stride); }
    U src(U i, U pass = 0) const {
        const Row& r = rows[i];
        return descriptor(base(r.tag), r.j + pass * width(r.tag));
    }
    U index(S s) const {
        for (U i = 0; i < stride; ++i)
            if (rows[i].slot == s)
                return i;
        EXPECT_PART(false);
        return 0;
    }
    void word(U a, U value) { Gate::put_u32(bytes.data(), a, value); }
    void half(U a, U value) { Gate::put_u16(bytes.data(), a, uint16_t(value)); }
    void link(U a, U p) { word(a, 0x80000000u + p); }
    void header(U p, U w) {
        word(p, block_size);
        word(p + 8, 12);
        word(p + 12, w);
        word(p + 20, 3 * w);
    }
    void shape(U i, U pass, U vertices, U faces) {
        for (U d : {at(i, pass), src(i, pass)}) {
            half(d + 4, vertices);
            half(d + 20, faces);
        }
    }
    void paired_link(U i, U offset, U p, U pass = 0) {
        for (U d : {at(i, pass), src(i, pass)})
            link(d + offset, p);
    }
    void rebuild() {
        rig.build(owner, ram(), [](S) { return true; });
    }
    bool bound(U i, U pass = 0) const { return rig.find(at(i, pass), owner) != nullptr; }

    explicit Rig(U s, bool integrated = false)
        : bytes(acmodel::owner_detail::limit), stride(s), rows(layout(s, integrated)) {
        scene.actor_count = 2;
        scene.actor_stride = 0x100;
        owner.layout = &scene;
        owner.actor = 0x16000;
        owner.pose = 0x18000;
        owner.pose_offset = 0x30;
        owner.bank = bank;
        owner.stride = stride;
        owner.combined = model;
        owner.combined_end = model + block_size;
        owner.head = base(0xe2);
        owner.head_end = owner.head + block_size;
        owner.list = descriptor(model, 0);
        word(owner.actor, 1);
        link(owner.actor + owner.pose_offset, owner.pose);
        link(owner.pose + 0x1c, model);
        header(model, stride);
        link(entry(0x80), model);
        for (auto r : rows)
            ++widths[r.tag - 0xe0];
        for (U t = 0xe0; t <= 0xe7; ++t) {
            if (!width(t))
                continue;
            link(entry(t), base(t));
            header(base(t), width(t));
        }
        for (U pass = 0; pass < 3; ++pass) {
            for (U i = 0; i < stride; ++i) {
                const Row& r = rows[i];
                const U k = pass * width(r.tag) + r.j;
                const U p = data_at(r.tag, k);
                paired_link(i, 0, p, pass);
                paired_link(i, 8, p + 64, pass);
                paired_link(i, 16, p + 96, pass);
                paired_link(i, 24, p + 112, pass);
                const bool dummy = integrated && r.tag == 0xe3 && (r.j == 3 || r.j == 7);
                shape(i, pass, dummy ? 3 : 6, dummy ? 1 : 2);
                for (U d : {at(i, pass), src(i, pass)}) {
                    half(d + 6, 1); // Extras never turn a dummy into a real role.
                    half(d + 12, 3);
                }
                half(at(i, pass) + 14, 0x105);
                half(src(i, pass) + 14, 5);
                half(at(i, pass) + 22, r.tag);
                // Only the first bank gives the attachment ordinal.
                half(src(i, pass) + 22, pass == 0 ? i : 0xdead);
            }
        }
        Block combined, head;
        const auto m = ram();
        EXPECT_PART(m.block(model, combined) && m.block(owner.head, head));
        EXPECT_PART(m.collect(owner, combined, head) && owner.count == 3);
        EXPECT_PART(m.exclusive(owner, head, scene));
        rebuild();
    }
    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;
};

} // namespace
