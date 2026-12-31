#include "model_test_rig.hpp"
namespace {
void normal(U stride, bool integrated, std::array<bool, acmodel::pieces>& coverage) {
    Rig f(stride, integrated);
    const auto original = f.bytes;
    for (U i = 0; i < stride; ++i) {
        const Row& r = f.rows[i];
        const U w = f.width(r.tag);
        const auto m =
            locate(stride, r.tag, w, r.j, integrated ? WeaponLayout::Jointed : WeaponLayout::None);
        EXPECT_PART(m.slot == r.slot && (r.slot == S::None || m.index == i));
        for (U pass = 0; pass < 3; ++pass) {
            const auto* b = f.rig.find(f.at(i, pass), f.owner);
            const bool skip = pass == 1 || r.slot == S::None;
            if (skip) {
                EXPECT_PART(!b);
                continue;
            }
            const U k = pass * w + r.j;
            EXPECT_PART(b && b->slot == r.slot && b->tag == r.tag && b->width == w);
            EXPECT_PART(b->base == Rig::base(r.tag) && b->primary == 6);
            EXPECT_PART(b->part.source_index == k && b->part.index == i + pass * stride);
            EXPECT_PART(b->part.source == f.src(i, pass) && b->part.descriptor == f.at(i, pass));
            EXPECT_PART(b->part.begin == Rig::data_at(r.tag, k) && b->part.end == b->part.begin + 56);
            EXPECT_PART(b->valid(f.ram(), f.owner));
            coverage[size_t(b->slot)] = true;
        }
    }
    EXPECT_PART(!f.rig.find(f.at(0) - 28, f.owner) && !f.rig.find(f.at(0) + 4, f.owner));
    EXPECT_PART(!f.rig.find(f.at(0, 3), f.owner) && !f.rig.find(f.src(0), f.owner));
    // A one-slot request must not keep bindings from the previous request.
    for (size_t slot = 0; slot <= acmodel::pieces; ++slot) {
        const auto only = static_cast<S>(slot);
        f.rig.build(f.owner, f.ram(), [only](S s) { return only != S::None && s == only; });
        for (U i = 0; i < stride; ++i) {
            const S role = f.rows[i].slot;
            const bool selectable = role != S::None;
            const bool selected =
                role == only || (!integrated && only == S::BladeLeft && role == S::ForearmLeft);
            for (U pass : {0u, 1u, 2u})
                EXPECT_PART(f.bound(i, pass) == (selectable && selected && pass != 1));
        }
    }
    EXPECT_PART(original == f.bytes);
}

void widths() {
    for (U stride : {17u, 23u, 25u}) {
        for (U tag = 0xe0; tag <= 0xe7; ++tag) {
            const U standard[] = {1, stride == 17 ? 1u : stride == 23 ? 7u : 9u, 1, 7, 2, 1, 2, 2};
            for (U w = 0; w <= 10; ++w) {
                const bool allowed = w == standard[tag - 0xe0] || (tag == 0xe3 && w == 8);
                if (!allowed)
                    EXPECT_PART(locate(stride, tag, w, 0).slot == S::None);
                EXPECT_PART(locate(stride, tag, w, w).slot == S::None);
            }
        }
        EXPECT_PART(locate(stride, 0xf0, 1, 0).slot == S::None);
        EXPECT_PART(locate(stride, 0xe3, 8, 7).slot == S::None);
        EXPECT_PART(locate(stride, 0xe3, 8, 3).slot == S::None);
        EXPECT_PART(locate(stride, 0xe3, 8, 0).slot == S::None);
    }
    for (U stride : {0u, 16u, 18u, 22u, 24u, 26u})
        EXPECT_PART(locate(stride, 0xe0, 1, 0).slot == S::None);

    Rig f(23);
    const U arm = f.index(S::ShoulderLeft), base = Rig::base(0xe3);
    auto rejected = [&] {
        f.rebuild();
        EXPECT_PART(!f.bound(arm) && !f.bound(arm, 2) && f.bound(f.index(S::Torso)));
    };
    f.word(base + 12, 8); // Count still describes seven rows.
    rejected();
    f.word(base + 12, 7);
    for (U count : {0u, 20u, 22u, 30u}) {
        f.word(base + 20, count);
        rejected();
    }
    f.header(base, 6); // Self-consistent but unsupported.
    rejected();
    f.header(base, 7);
    f.rebuild();
    EXPECT_PART(f.bound(arm) && f.bound(arm, 2));
    auto absent = f.owner;
    absent.count = 0;
    f.rig.build(absent, f.ram(), [](S) { return true; });
    EXPECT_PART(!f.bound(arm) && !f.bound(f.index(S::Head)));
}

void optional_slots(U stride, std::array<bool, acmodel::pieces>& coverage) {
    Rig w(stride, true);
    const auto right = stride - 11, left = stride - 7;
    const auto gun = w.index(S::WeaponShoulderLeft), mirrored = w.index(S::WeaponShoulderRight);
    EXPECT_PART(!w.ram().ptr(Rig::entry(0xe5)) && !w.bound(right) && !w.bound(left));
    const auto segmented = *w.rig.find(w.at(gun), w.owner);
    EXPECT_PART(segmented.owned(w.ram(), w.owner));
    // A width-eight bank containing a hand or a one-sided joint is ambiguous.
    for (U i : {right, left}) {
        w.shape(i, 0, 6, 2);
        w.rebuild();
        EXPECT_PART(!w.bound(i) && !w.bound(gun) && !w.bound(mirrored, 2));
        w.shape(i, 0, 3, 1);
    }
    w.shape(w.index(S::WeaponUpperArmLeft), 0, 3, 1);
    w.rebuild();
    EXPECT_PART(!w.bound(gun) && !w.bound(mirrored) && !w.bound(gun, 2));
    // One-piece guns have no joint, hand, blade or independent rifle.
    for (S slot :
         {S::WeaponUpperArmLeft, S::WeaponUpperArmRight, S::WeaponForearmLeft, S::WeaponForearmRight})
        for (U pass : {0u, 2u})
            w.shape(w.index(slot), pass, 3, 1);
    w.rebuild();
    EXPECT_PART(!segmented.owned(w.ram(), w.owner));
    for (U pass : {0u, 2u}) {
        EXPECT_PART(!w.bound(right, pass) && !w.bound(left, pass));
        for (U i : {gun, mirrored}) {
            const auto* b = w.rig.find(w.at(i, pass), w.owner);
            EXPECT_PART(b && b->slot == (i == gun ? S::WeaponArmLeft : S::WeaponArmRight));
            EXPECT_PART(b->valid(w.ram(), w.owner) && b->owned(w.ram(), w.owner));
            coverage[size_t(b->slot)] = true;
        }
        EXPECT_PART(!w.bound(w.index(S::WeaponForearmLeft), pass));
    }
    w.rig.build(w.owner, w.ram(), [](S s) { return s == S::WeaponArmRight; });
    EXPECT_PART(!w.bound(gun) && w.bound(mirrored) && !w.bound(mirrored, 1) && w.bound(mirrored, 2));
    w.rig.build(w.owner, w.ram(), [](S s) {
        return s == S::ShoulderLeft || s == S::WeaponShoulderRight || s == S::BladeLeft;
    });
    EXPECT_PART(!w.bound(gun) && !w.bound(mirrored) && !w.bound(left));
    w.shape(w.index(S::WeaponForearmRight), 0, 2, 3);
    w.rebuild();
    EXPECT_PART(!w.bound(gun) && !w.bound(mirrored, 2));

    Rig f(stride);
    const U rifle = f.index(S::RifleRight), back = f.index(S::BackSecondaryRight);
    f.word(Rig::entry(0xe5), 0);
    f.word(Rig::entry(0xe4), 0);
    f.rebuild();
    EXPECT_PART(!f.bound(rifle) && !f.bound(rifle, 2) && f.bound(f.index(S::ForearmRight)));
    EXPECT_PART(!f.bound(f.index(S::BoosterLeft)) && !f.bound(f.index(S::BoosterRight)));
    f.shape(back, 0, 3, 1);
    f.shape(back, 2, 0, 0);
    f.rebuild();
    EXPECT_PART(!f.bound(back) && !f.bound(back, 2) && f.bound(f.index(S::BackWeaponRight)));
    f.shape(back, 0, 0, 2);
    f.shape(back, 2, 6, 0);
    f.rebuild();
    EXPECT_PART(!f.bound(back) && !f.bound(back, 2));
    f.shape(back, 0, 3, 2);
    f.shape(back, 2, 6, 1);
    f.rebuild();
    EXPECT_PART(f.bound(back) && f.bound(back, 2));
}

void attachment_and_pass() {
    Rig f(25);
    const U i = f.index(S::QuadLowerRearRight), other = f.index(S::QuadUpperRearRight);
    EXPECT_PART(i == 0 && f.bound(i) && f.bound(i, 2));
    // Retagging of a later source is irrelevant, but row zero governs both passes.
    f.half(f.src(i, 2) + 22, 1);
    f.rebuild();
    EXPECT_PART(f.bound(i, 2));
    f.half(f.src(i) + 22, other);
    f.rebuild();
    EXPECT_PART(!f.bound(i) && !f.bound(i, 2) && f.bound(other) && f.bound(other, 2));
    f.half(f.src(i) + 22, i);
    f.half(f.at(i, 2) + 22, 0xf1);
    f.rebuild();
    EXPECT_PART(f.bound(i) && !f.bound(i, 2));
    f.half(f.at(i, 2) + 22, 0xe1);
    const U p = f.ram().ptr(f.src(i, 2));
    // Same tag is insufficient if a later pass points at another ordinal.
    for (U off : {0u, 8u, 16u, 24u})
        f.word(f.at(i, 2) + off, f.ram().w(f.src(other, 2) + off));
    f.rebuild();
    EXPECT_PART(f.bound(i) && !f.bound(i, 2) && f.bound(other, 2));
    for (U off : {0u, 8u, 16u, 24u})
        f.word(f.at(i, 2) + off, f.ram().w(f.src(i, 2) + off));
    f.paired_link(other, 0, p + 48, 2); // Partial overlap in the extras only.
    f.rebuild();
    EXPECT_PART(!f.bound(i, 2) && !f.bound(other, 2) && f.bound(i) && f.bound(other));
    f.paired_link(other, 0, p + 56, 2);
    f.rebuild();
    EXPECT_PART(f.bound(i, 2) && f.bound(other, 2)); // Half-open ranges can touch.
    f.paired_link(other, 0, p, 1);                   // A shadow can still make ownership ambiguous.
    f.rebuild();
    EXPECT_PART(!f.bound(i, 2) && !f.bound(other, 1) && f.bound(other, 2));
}

void invalid_links() {
    Rig f(17);
    const U i = f.index(S::BackWeaponLeft);
    const U base = Rig::base(0xe6), end = base + Rig::block_size;
    EXPECT_PART(f.bound(i));
    const auto saved = *f.rig.find(f.at(i), f.owner);
    for (U off : {0u, 8u, 16u, 24u}) {
        const U was = f.ram().w(f.src(i) + off);
        for (U bad : {0u, base, 0x80000000u + base + 24, 0x80000000u + base + 1025, 0x80000000u + end,
                      0x80200000u, 0xffffffffu}) {
            // Keep same() true so a rejected payload is not just a failed link match.
            for (U d : {f.src(i), f.at(i)})
                f.word(d + off, bad);
            EXPECT_PART(f.ram().same(f.src(i), f.at(i)));
            EXPECT_PART(!saved.valid(f.ram(), f.owner));
            f.rebuild();
            EXPECT_PART(!f.bound(i) && f.bound(i, 2));
        }
        for (U d : {f.src(i), f.at(i)})
            f.word(d + off, was);
        EXPECT_PART(saved.valid(f.ram(), f.owner));
    }
    for (U off : {0u, 8u, 16u}) {
        const U p = f.ram().ptr(f.src(i) + off);
        f.paired_link(i, off, end - 4);
        f.rebuild();
        EXPECT_PART(!f.bound(i));
        f.paired_link(i, off, p);
    }
    f.half(f.at(i) + 4, 5);
    EXPECT_PART(!saved.valid(f.ram(), f.owner));
    f.half(f.at(i) + 4, 6);
    for (U p : {Rig::model, acmodel::owner_detail::limit - 4, base + 1}) {
        f.link(Rig::entry(0xe6), p);
        EXPECT_PART(!saved.valid(f.ram(), f.owner));
        f.rebuild();
        EXPECT_PART(!f.bound(i) && !f.bound(i, 2));
    }
    f.link(Rig::entry(0xe6), base);
    f.rebuild();
    EXPECT_PART(f.bound(i) && f.bound(i, 2));
}

void unrelated_actors() {
    Rig f(23);
    const U arm = f.index(S::ForearmRight), p = f.ram().ptr(f.src(arm));
    const U torso = f.index(S::Torso);
    auto rejects_arm = [&] {
        f.rebuild();
        EXPECT_PART(!f.bound(arm) && !f.bound(arm, 2) && f.bound(torso));
    };
    f.link(Rig::entry(0xf3), Rig::base(0xe3));
    rejects_arm();
    f.word(Rig::entry(0xf3), 0);
    f.header(Rig::peer, 1);
    f.link(Rig::entry(0x81), Rig::peer);
    const U foreign = Rig::descriptor(Rig::peer, 0);
    f.half(foreign + 4, 4);
    for (U off : {0u, 8u, 16u, 24u}) {
        f.link(foreign + off, p + 4);
        rejects_arm();
        f.word(foreign + off, 0);
    }
    // The other actor may be live even when its model has no matching bank entry.
    f.word(Rig::entry(0x81), 0);
    const U actor = f.owner.actor + f.scene.actor_stride;
    f.word(actor, 1);
    f.link(actor + f.owner.pose_offset, Rig::pose2);
    f.link(Rig::pose2 + 0x1c, Rig::peer);
    f.link(foreign, p);
    rejects_arm();
    f.link(foreign, Rig::peer + 512);
    f.rebuild();
    EXPECT_PART(f.bound(arm) && f.bound(arm, 2) && !f.rig.find(foreign, f.owner));
    f.link(actor + f.owner.pose_offset, f.owner.pose);
    Block head;
    EXPECT_PART(f.ram().block(f.owner.head, head));
    EXPECT_PART(!f.ram().exclusive(f.owner, head, f.scene));
}
} // namespace

int main() {
    std::array<bool, acmodel::pieces> seen{};
    for (U stride : {17u, 23u, 25u}) {
        normal(stride, false, seen);
        normal(stride, true, seen);
        optional_slots(stride, seen);
    }
    for (size_t slot = 0; slot < seen.size(); ++slot)
        EXPECT_PART(seen[slot] == (slot != size_t(S::BladeLeft))); // Effect, not a standalone descriptor.
    widths();
    attachment_and_pass();
    invalid_links();
    unrelated_actors();
    return 0;
}
