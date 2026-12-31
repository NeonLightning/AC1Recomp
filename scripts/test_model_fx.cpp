// Purely synthetic ownership and tuple fixtures, no saved content.
#include "../launcher/model_fx.hpp"
#include <cstdio>
#include <cstdlib>

namespace {
using namespace acmodel;
using fx::Lane;
using fx::U;
std::array<std::uint8_t, owner_detail::limit> ram{};
constexpr U bank = 0x17000, model = 0x20000, source = 0x30000, v = 0x31000, normal = 0x32000,
            prim = 0x33000, packets = 0x48000;
constexpr U row = source + 24, d = model + 24 + 12 * 28;
constexpr U key[6] = {0x100010u, 0x300020u, 0x100040u, 0x200070u, 0x100010u, 0x900040u};
#define CHECK(test)                                                                                        \
    do {                                                                                                   \
        if (!(test)) {                                                                                     \
            std::fprintf(stderr, "check failed at %d\n", __LINE__);                                        \
            std::abort();                                                                                  \
        }                                                                                                  \
    } while (0)
void h(U a, U x) {
    ram[a] = std::uint8_t(x);
    ram[a + 1] = std::uint8_t(x >> 8);
}
void w(U a, U x) {
    h(a, x);
    h(a + 2, x >> 16);
}
void ptr(U a, U x) {
    w(a, 0x80000000u + x);
}
void block(U p, U stride) {
    w(p, 0x4000);
    w(p + 8, 12);
    w(p + 12, stride);
    w(p + 20, 3 * stride);
}
void polygon(U p, U op, U a, U b, U c) {
    w(p, (op << 24) | (op == 0xa6 ? 0x607u : 0x507u));
    const U offset = p + (op == 0xa6 ? 20u : 18u);
    h(offset, 16 * a);
    h(offset + 2, 16 * b);
    h(offset + 4, 16 * c);
}
void packet(U p, U a, U b, U c) {
    w(p, 7u << 24);
    w(p + 4, 0x26123456u);
    w(p + 8, key[a]);
    w(p + 16, key[b]);
    w(p + 24, key[c]);
}
Part fixture() {
    ram.fill(0);
    ptr(bank + 4 * 0x80, model);
    ptr(bank + 4 * 0xe5, source);
    block(model, 23);
    block(source, 1);
    for (auto p : {d, row}) {
        ptr(p, v);
        h(p + 4, 4);
        h(p + 6, 2);
        ptr(p + 8, normal);
        h(p + 12, 1);
        h(p + 14, p == d ? 0x8001 : 0x2001);
        ptr(p + 16, prim);
        h(p + 20, 2);
        h(p + 22, p == d ? 0xe5 : 12);
        ptr(p + 24, prim + 76);
    }
    polygon(prim, 0x26, 0, 1, 2);
    polygon(prim + 24, 0x26, 1, 2, 3);
    polygon(prim + 48, 0xa6, 2, 1, 4);
    packet(packets, 1, 2, 3);
    packet(packets + 32, 2, 1, 4);
    packet(packets + 64, 0, 1, 2);
    return {12, 0, d, row, v, v + 48, normal, prim, prim + 76};
}
fx::Capture points(U count) {
    fx::Capture cap;
    while (count) {
        --count;
        CHECK(cap.add(count, key[count]));
    }
    return cap;
}
} // namespace
int main() {
    const owner_detail::Ram m{ram.data()};
    Part part = fixture();
    fx::Capture cap = points(6);
    fx::Split out;
    auto run = [&](U bytes = 96) { return fx::resolve(m, bank, part, cap, packets, packets + bytes, out); };
    auto reject = [&]() { CHECK(!run() && !out.count && !out.body && !out.effect && !out.complete_fx()); };
    // The two lanes have identical opcodes and sets of screen coordinates.
    // Their ordered screen triples differ. Input and DMA order both vary.
    CHECK(run() && out.count == 3 && out.body == 2 && out.effect == 1 && out.complete_fx());
    // Active FX references both ordinary vertices and one extra. A body
    // vertex sharing the same screen address is not an emitter reference.
    CHECK(!out.stock_only_fx && out.fx_point(2) && out.fx_point(1) && out.fx_point(4));
    CHECK(!out.fx_point(0) && !out.fx_point(3) && !out.fx_point(5));
    CHECK(!out.fx_point(fx::vertices) && !out.fx_point(0xffffffffu));
    CHECK(out.command[0] == 4 && out.command[1] == 36 && out.command[2] == 68);
    CHECK(out.lane[0] == Lane::Body && out.lane[1] == Lane::Effect && out.lane[2] == Lane::Body);
    CHECK(run(32) && !out.complete_fx() && out.active);
    CHECK(!run(92) && out.count == 0);
    CHECK(!out.fx_point(1) && !out.fx_point(4) && !out.stock_only_fx);
    CHECK(!cap.add(1, key[1]));
    reject();
    cap = points(5);
    reject();
    cap = points(4);
    CHECK(run(32) && !out.active && !out.effect);
    CHECK(!out.fx_point(1) && !out.fx_point(4) && !out.stock_only_fx);
    reject();
    cap = points(6);
    // Same screen point, distinct source ordinal, full cross-lane collision.
    polygon(prim + 48, 0xa6, 4, 1, 2);
    packet(packets + 32, 4, 1, 2);
    reject();
    // A source-tagged effect can use only primary vertices.
    polygon(prim + 48, 0xa6, 0, 2, 3);
    packet(packets + 32, 0, 2, 3);
    CHECK(run() && out.complete_fx());
    cap = points(4);
    reject();
    cap = points(6);
    part = fixture();
    // A repeated packet consumes at most the source multiplicity.
    packet(packets, 0, 1, 2);
    reject();
    polygon(prim + 24, 0x26, 0, 1, 2);
    CHECK(run() && out.body == 2);
    part = fixture();
    h(d + 22, 0xf5);
    reject();
    h(d + 22, 0xe5);
    h(row + 22, 11);
    reject();
    h(row + 22, 12);
    h(d + 14, 0x8002);
    reject();
    part = fixture();
    h(prim + 18, 17);
    reject();
    h(prim + 18, 16 * 4);
    reject();
    part = fixture();
    w(prim + 48, 0x26000607u);
    reject();
    part = fixture();
    w(packets + 4, 0x24123456u);
    reject();
    part = fixture();
    w(packets, 8u << 24);
    reject();
    part = fixture();
    ptr(row + 28 + 8, prim + 60);
    reject();
    part = fixture();
    part.index += 23;
    part.descriptor += 23 * 28;
    reject();
    part = fixture();
    CHECK(!fx::resolve(m, bank, part, cap, packets, owner_detail::limit + 4, out));
    CHECK(!fx::resolve(m, 0xfffffffc, part, cap, packets, packets + 96, out));
    CHECK(!fx::resolve(owner_detail::Ram{nullptr}, bank, part, cap, packets, packets + 96, out));
    polygon(prim, 0x26, 0, 0, 1);
    packet(packets + 64, 0, 0, 1);
    reject();
    part = fixture();
    for (U i = 0; i < 96; ++i)
        ram[source + 0x2200 + i] = ram[packets + i];
    CHECK(!fx::resolve(m, bank, part, cap, source + 0x2200, source + 0x2260, out));

    // Known input header formats. Test output GP0 lengths and vertex steps
    // independently; dynamic lighting/UV words are checked by the renderer.
    struct Kind {
        U mode, size, first, stride, n, step, words;
    };
    constexpr Kind cases[] = {
        {0x20, 16, 10, 2, 3, 1, 4},  {0x22, 16, 10, 2, 3, 1, 4},  {0x24, 24, 18, 2, 3, 2, 7},
        {0x25, 24, 18, 2, 3, 2, 7},  {0x26, 24, 18, 2, 3, 2, 7},  {0x27, 24, 18, 2, 3, 2, 7},
        {0x28, 20, 10, 2, 4, 1, 5},  {0x2c, 32, 22, 2, 4, 2, 9},  {0x2d, 32, 22, 2, 4, 2, 9},
        {0x2e, 32, 22, 2, 4, 2, 9},  {0x2f, 32, 22, 2, 4, 2, 9},  {0x34, 28, 18, 4, 3, 3, 9},
        {0x35, 28, 18, 4, 3, 3, 9},  {0x36, 28, 18, 4, 3, 3, 9},  {0x37, 28, 18, 4, 3, 3, 9},
        {0x3c, 36, 22, 4, 4, 3, 12}, {0x3d, 36, 22, 4, 4, 3, 12}, {0x3e, 36, 22, 4, 4, 3, 12},
        {0x3f, 36, 22, 4, 4, 3, 12}, {0xa0, 16, 8, 2, 3, 1, 4},   {0xa4, 28, 20, 2, 3, 2, 7},
        {0xa6, 28, 20, 2, 3, 2, 7},  {0xac, 32, 24, 2, 4, 2, 9},  {0xae, 32, 24, 2, 4, 2, 9},
    };
    for (auto c : cases) {
        part = fixture();
        const bool extra = c.mode >= 0x80;
        const U b0 = extra ? 24 : c.size;
        const U at = extra ? prim + 48 : prim;
        const U tail = prim + b0 + 24 + (extra ? c.size : 28);
        const U ord[4] = {extra ? 5u : 0u, 1u, 2u, 3u};
        polygon(prim + b0, 0x26, 1, 2, 3);
        if (!extra)
            polygon(prim + b0 + 24, 0xa6, 2, 1, 4);
        w(at, (c.mode << 24) | ((c.size / 4 - 1) << 8) | c.words);
        w(packets, c.words << 24);
        w(packets + 4, (c.mode & 127u) << 24);
        for (U i = 0; i < c.n; ++i) {
            h(at + c.first + c.stride * i, ord[i] * 16);
            w(packets + 8 + 4 * c.step * i, key[ord[i]]);
        }
        part.extra = tail;
        ptr(d + 24, tail);
        ptr(row + 24, tail);
        CHECK(run(4 * (1 + c.words)));
        CHECK(out.count == 1 && out.lane[0] == (extra ? Lane::Effect : Lane::Body));
        CHECK(out.complete_fx() == extra);
        w(packets + 8, key[3]);
        CHECK(!run(4 * (1 + c.words)) && out.count == 0);
    }
    // The actual GP0 output stride and length are independent of the source.
    // Keep the test dimensions explicit, separate from the resolver formulas.
    auto issue = [&](U at, U op, U words, U n, U step) {
        w(at, words << 24);
        w(at + 4, (op << 24) | 0x123456u);
        for (U j = 0; j < n; ++j)
            w(at + 8 + 4 * step * j, key[j]);
        return at + 4 * (1 + words);
    };
    struct Change {
        U src, dst, words, n, step;
    };
    constexpr Change pairs[] = {{0x25, 0x24, 7, 3, 2},  {0x25, 0x34, 9, 3, 3}, {0x2d, 0x2c, 9, 4, 2},
                                {0x2d, 0x3c, 12, 4, 3}, {0x27, 0x26, 7, 3, 2}, {0x27, 0x36, 9, 3, 3},
                                {0x2f, 0x2e, 9, 4, 2},  {0x2f, 0x3e, 12, 4, 3}};
    for (auto c : pairs) {
        part = fixture();
        const U size = c.n == 3 ? 24 : 32;
        const U first = c.n == 3 ? 18 : 22;
        const U tail = prim + size + 24 + 28;
        w(prim, (c.src << 24) | (c.n == 3 ? 0x507u : 0x709u));
        for (U j = 0; j < c.n; ++j)
            h(prim + first + 2 * j, 16 * j);
        polygon(prim + size, 0x26, 1, 2, 3);
        polygon(prim + size + 24, 0xa6, 2, 1, 4);
        ptr(d + 24, tail);
        ptr(row + 24, tail);
        part.extra = tail;
        U next = issue(packets, c.dst, c.words, c.n, c.step);
        packet(next, 2, 1, 4);
        const U bytes = next + 32 - packets;
        CHECK(run(bytes) && out.body == 1 && out.effect == 1 && out.complete_fx());
        CHECK(out.command[0] == 4 && out.command[1] == next - packets + 4);
        CHECK(out.lane[0] == Lane::Body && out.lane[1] == Lane::Effect);
        cap = points(4);
        CHECK(run(next - packets) && !out.active && out.body == 1);
        cap = points(6);
        w(packets + 8, key[1]);
        w(packets + 8 + 4 * c.step, key[0]);
        CHECK(!run(bytes) && !out.count); // reversed winding
        issue(packets, c.dst, c.words, c.n, c.step);
        w(packets, (c.words - 1) << 24);
        CHECK(!run(bytes) && !out.count);
        w(packets, c.words << 24);
        w(packets + 4, (c.dst ^ 2u) << 24);
        CHECK(!run(bytes) && !out.count); // transparency
        w(packets + 4, (c.dst ^ 4u) << 24);
        CHECK(!run(bytes) && !out.count); // texturing
        w(packets + 4, c.dst << 24);
        w(next + 4, 0x24000000u);
        CHECK(!run(bytes) && !out.count); // effect change
        packet(next, 2, 1, 4);
        w(packets + 4, (c.src | 0x10u) << 24);
        CHECK(!run(bytes) && !out.count); // no raw Gouraud output
    }
    part = fixture();
    polygon(prim, 0x24, 0, 1, 2);
    issue(packets, 0x25, 7, 3, 2);
    CHECK(!run(32)); // no inverse
    issue(packets, 0x34, 9, 3, 3);
    CHECK(!run(40)); // only a raw source can change
    polygon(prim, 0x25, 0, 1, 2);
    issue(packets, 0x24, 7, 3, 2);
    issue(packets + 32, 0x34, 9, 3, 3);
    CHECK(!run(72) && !out.count); // one source split between two shade forms
    polygon(prim + 24, 0x25, 0, 1, 2);
    CHECK(run(72) && out.body == 2);
    issue(packets + 72, 0x25, 7, 3, 2);
    CHECK(!run(104) && !out.count);
    issue(packets, 0x25, 7, 3, 2);
    CHECK(run(72) && out.body == 2);
    CHECK(!run(104) && !out.count);
    polygon(prim + 24, 0x24, 0, 1, 2);
    issue(packets, 0x24, 7, 3, 2);
    CHECK(!run(32) && !out.count); // exact and converted body both plausible

    // One A4 effect and one regular 25 share all ordered screen points.
    // An exact effect match must not win over a converted body candidate,
    // even after the 25 was consumed, nor while that effect is dormant.
    part = fixture();
    polygon(prim, 0x25, 0, 1, 2);
    polygon(prim + 48, 0xa6, 4, 1, 2);
    w(prim + 48, 0xa4000607u);
    issue(packets, 0x24, 7, 3, 2);
    CHECK(!run(32) && !out.count);
    issue(packets, 0x25, 7, 3, 2);
    issue(packets + 32, 0x24, 7, 3, 2);
    CHECK(run(32) && out.body == 1 && !out.effect);
    CHECK(!run(64) && !out.count);
    h(prim + 48 + 20, 0); // a projected all-primary FX key still counts when dormant
    cap = points(4);
    CHECK(!run(64) && !out.count);
    cap = points(6);
    part = fixture();
    polygon(prim + 48, 0xa6, 4, 1, 2);
    w(prim + 48, 0xa4000607u);
    issue(packets, 0x34, 9, 3, 3);
    CHECK(!run(40) && !out.count); // cannot shade a source effect
    issue(packets, 0x24, 7, 3, 2);
    CHECK(run(32) && out.complete_fx() && !out.body);

    // Keep the new back-weapon mapping directional. An AE effect must
    // remain a distinct candidate even after exhausting the regular 2F.
    {
        part = fixture();
        auto quad = [&](U at, U mode, U first) {
            w(at, (mode << 24) | 0x709u);
            const U x = at + ((mode & 128u) ? 24 : 22);
            h(x, first * 16);
            h(x + 2, 16);
            h(x + 4, 32);
            h(x + 6, 48);
        };
        quad(prim, 0x2f, 0);
        polygon(prim + 32, 0x26, 1, 2, 3);
        quad(prim + 56, 0xae, 4);
        part.extra = prim + 88;
        ptr(row + 24, part.extra);
        ptr(d + 24, part.extra);
        issue(packets, 0x2e, 9, 4, 2);
        CHECK(!run(40) && !out.count);
        issue(packets, 0x2f, 9, 4, 2);
        issue(packets + 40, 0x2e, 9, 4, 2);
        CHECK(run(40) && out.body == 1 && !out.effect);
        CHECK(!run(80) && !out.count);
        cap = points(4);
        issue(packets, 0x2e, 9, 4, 2);
        CHECK(run(40) && out.body == 1 && !out.active);
        CHECK(!run(80) && !out.count);
        issue(packets, 0x3e, 12, 4, 3);
        CHECK(run(52) && out.body == 1); // also observed under Gouraud modulation
        quad(prim, 0x2e, 0);
        issue(packets, 0x2f, 9, 4, 2);
        CHECK(!run(40));
        cap = points(6);
        part = fixture();
        polygon(prim, 0x27, 0, 1, 2);
        issue(packets, 0x26, 7, 3, 2);
        CHECK(run(32) && out.body == 1);
        issue(packets + 32, 0x27, 7, 3, 2);
        CHECK(!run(64));
        issue(packets, 0x36, 9, 3, 3);
        CHECK(run(40) && out.body == 1);
        issue(packets, 0x34, 9, 3, 3);
        CHECK(!run(40)); // never drop blending
    }

    // Raw Gouraud triangles and quads may also be shaded in place.
    // Reject an alternate flat origin even if already used by another packet.
    for (auto c : {Change{0x35, 0x34, 9, 3, 3}, Change{0x37, 0x36, 9, 3, 3}, Change{0x3d, 0x3c, 12, 4, 3},
                   Change{0x3f, 0x3e, 12, 4, 3}}) {
        part = fixture();
        const U first = c.n == 3 ? 18 : 22;
        const U length = c.n == 3 ? 28 : 36;
        w(prim, c.src << 24 | (length / 4 - 1) << 8 | c.words);
        for (U j = 0; j < c.n; ++j)
            h(prim + first + 4 * j, j * 16);
        polygon(prim + length, 0x26, 1, 2, 3);
        polygon(prim + length + 24, 0xa6, 2, 1, 4);
        part.extra = prim + length + 52;
        ptr(d + 24, part.extra);
        ptr(row + 24, part.extra);
        const U next = issue(packets, c.dst, c.words, c.n, c.step);
        CHECK(run(next - packets) && out.body == 1);
        const U after = issue(next, c.src, c.words, c.n, c.step);
        CHECK(!run(after - packets));
        issue(packets, c.dst ^ 2u, c.words, c.n, c.step);
        CHECK(!run(next - packets));
        issue(packets, c.dst, c.words, c.n, c.step);
        if (c.n == 3) {
            const U flat = c.src & ~0x10u;
            polygon(prim + length, flat, 0, 1, 2);
            CHECK(!run(next - packets));
            issue(packets, flat, 7, 3, 2);
            issue(packets + 32, c.dst, 9, 3, 3);
            CHECK(!run(72));
        }
    }

    // Row 1 of a two-row source in the third bank. Its live data pointers
    // remain authoritative but its target ordinal may be cleared.
    part = fixture();
    block(source, 2);
    const U third = d + 2 * 23 * 28, current = row + 5 * 28;
    for (U j = 0; j < 28; ++j) {
        ram[current + j] = ram[row + j];
        ram[row + j] = 0;
        ram[third + j] = ram[d + j];
        ram[d + j] = 0;
    }
    part.index += 46;
    part.descriptor = third;
    part.source_index = 5;
    part.source = current;
    h(row + 28 + 22, 12);
    h(current + 22, 0);
    CHECK(run() && out.complete_fx());
    h(row + 22, 12);
    h(row + 28 + 22, 11);
    h(current + 22, 12);
    reject(); // matching third word or the wrong first-bank row cannot rescue it
    h(row + 28 + 22, 12);
    ptr(current + 16, prim + 4);
    reject(); // only the ordinal comes from the first bank
    ptr(current + 16, prim);
    CHECK(run());
    part.source_index = 1;
    part.source = row + 28;
    reject();

    part = fixture();
    CHECK(!cap.add(fx::vertices, 0));
    reject();
    // Emit an independent set of unique coordinates for the larger rows.
    const auto xy = [](U i) { return 0x100010u + 0x10001u * i; };
    auto cover = [&](U n) {
        cap = {};
        for (U i = 0; i < n; ++i)
            CHECK(cap.add(i, xy(i)));
    };
    auto emit = [&](U at, U op, U first) {
        const U n = (op & 8) ? 4 : 3;
        w(at, (1 + 2 * n) << 24);
        w(at + 4, op << 24);
        for (U j = 0; j < n; ++j)
            w(at + 8 + 8 * j, xy(first + j));
    };
    // An active primary-plus-three emitter crosses mask words. Coordinate
    // aliases cannot substitute for the exact primary or tip ordinals.
    {
        part = fixture();
        for (U q : {d, row}) {
            h(q + 4, 509);
            h(q + 6, 3);
            h(q + 14, 2);
            ptr(q + 24, prim + 104);
        }
        part.end = v + 8 * 512;
        part.extra = prim + 104;
        polygon(prim + 48, 0xa6, 31, 32, 509);
        polygon(prim + 76, 0xa6, 509, 510, 511);
        cover(512);
        emit(packets, 0x26, 0);
        emit(packets + 32, 0x26, 509);
        emit(packets + 64, 0x26, 31);
        w(packets + 64 + 24, xy(509));
        CHECK(run() && out.complete_fx() && out.body == 1 && out.effect == 2);
        CHECK(out.fx_point(31) && out.fx_point(32) && !out.fx_point(30));
        CHECK(out.fx_point(509) && out.fx_point(510) && out.fx_point(511));
        CHECK(!out.fx_point(508) && !out.fx_point(512));
        CHECK(run(64) && out.effect == 1 && !out.complete_fx());
        cover(510);
        CHECK(!run(32) && !out.fx_point(511));
        cover(509);
        CHECK(run(32) && !out.active && !out.fx_point(31) && !out.fx_point(511));
        CHECK(!run(64));
        cover(512);
        h(prim + 76 + 24, 16 * 512);
        CHECK(!run() && !out.fx_point(31) && !out.fx_point(511));
    }

    // A tracked right-hand mesh can have an unlit body in its alternate
    // bank. Flagged polygons elsewhere must still fail as a complete unit.
    {
        constexpr U target = model + 24 + 40 * 28, src = row + 2 * 28;
        constexpr U tri = prim, quad = prim + 28, color = quad + 32, tail = color + 20 + 80 * 24;
        ram.fill(0);
        block(model, 17);
        block(source, 1);
        ptr(bank + 4 * 0x80, model);
        ptr(bank + 4 * 0xe5, source);
        h(row + 22, 6);
        for (U q : {target, src}) {
            ptr(q, v);
            h(q + 4, 81);
            ptr(q + 8, normal);
            h(q + 12, 58);
            ptr(q + 16, prim);
            h(q + 20, 83);
            h(q + 22, q == target ? 0xe5 : 0);
            ptr(q + 24, tail);
        }
        part = {40, 2, target, src, v, v + 8 * 81, normal, prim, tail};
        w(tri, 0x27010607u);
        w(quad, 0x2f010709u);
        w(color, 0x30000406u);
        for (U j = 0; j < 3; ++j) {
            h(tri + 20 + j * 2, j * 16);
            h(color + 10 + j * 4, (7 + j) * 16);
        }
        for (U j = 0; j < 4; ++j)
            h(quad + 24 + j * 2, (3 + j) * 16);
        for (U j = 0; j < 80; ++j)
            polygon(color + 20 + j * 24, 0x24, 11, 12, 13);
        cover(81);
        emit(packets, 0x27, 0);
        emit(packets + 32, 0x2f, 3);
        w(packets + 72, 6u << 24);
        w(packets + 76, 0x30010203u);
        for (U j = 0; j < 3; ++j)
            w(packets + 80 + 8 * j, xy(7 + j));
        CHECK(run(100) && out.body == 3 && !out.active && !out.effect);
        w(quad, 0x2f020709u);
        CHECK(!run(100));
        w(quad, 0x2f010709u);
        h(tri + 20, 81 * 16);
        CHECK(!run(100));
        h(tri + 20, 0);
        h(row + 22, 7);
        CHECK(!run(100));
        h(row + 22, 6);
        h(target + 12, 57);
        h(src + 12, 57);
        CHECK(!run(100));
    }

    // The only zero-aux exception is a third-pass, seven-row right foot.
    // AC references primary corners. It is never eligible for replacement.
    {
        constexpr U foot = model + 24 + 52 * 28, src = row + 20 * 28, front = row + 6 * 28;
        constexpr U q0 = prim + 12 * 24, q1 = q0 + 32, tail = q1 + 32;
        auto reset = [&]() {
            ram.fill(0);
            block(model, 23);
            block(source, 7);
            ptr(bank + 4 * 0x80, model);
            ptr(bank + 4 * 0xe1, source);
            h(front + 22, 6);
            for (U q : {foot, src}) {
                ptr(q, v);
                h(q + 4, 14);
                h(q + 6, 0);
                ptr(q + 8, normal);
                h(q + 12, 1);
                h(q + 14, 2);
                ptr(q + 16, prim);
                h(q + 20, 12);
                h(q + 22, q == foot ? 0xe1 : 0);
                ptr(q + 24, tail);
            }
            part = {52, 20, foot, src, v, v + 8 * 14, normal, prim, tail};
            for (U i = 0; i < 12; ++i)
                polygon(prim + i * 24, 0x24, i, i + 1, i + 2);
            for (U i = 0; i < 2; ++i) {
                const U at = q0 + 32 * i;
                w(at, 0xac000709u);
                for (U j = 0; j < 4; ++j)
                    h(at + 24 + 2 * j, 16 * (4 + 2 * i + j));
            }
            cover(14);
            emit(packets, 0x24, 0);
            emit(packets + 32, 0x2c, 4);
            emit(packets + 72, 0x2c, 6);
        };
        reset();
        CHECK(run(112) && out.stock_only_fx && out.body == 1 && out.effect == 2);
        CHECK(!out.active && !out.complete_fx() && !out.fx_point(4));
        CHECK(out.lane[0] == Lane::Body && out.lane[1] == Lane::Effect && out.lane[2] == Lane::Effect);
        CHECK(run(32) && out.stock_only_fx && out.body == 1 && out.effect == 0);
        CHECK(run(72) && out.effect == 1 && !out.complete_fx());
        emit(packets + 72, 0x2c, 4);
        CHECK(!run(112) && !out.count && !out.stock_only_fx);
        reset();
        w(q1, 0xae000709u);
        emit(packets + 72, 0x2e, 6);
        CHECK(!run(112)); // changing even a valid supplemental opcode is forbidden
        reset();
        h(q1 + 24, 16 * 14);
        CHECK(!run(32)); // invalid source rejected before suppressing any body
        reset();
        h(front + 22, 5);
        CHECK(!run(32));
        reset();
        h(foot + 22, 0xe3);
        ptr(bank + 4 * 0xe3, source);
        CHECK(!run(32));
        reset();
        h(foot + 4, 15);
        h(src + 4, 15);
        part.end += 8;
        cover(15);
        CHECK(!run(32));
        reset();
        h(foot + 14, 1);
        h(src + 14, 1);
        ptr(foot + 24, q1);
        ptr(src + 24, q1);
        part.extra = q1;
        CHECK(!run(32));
        reset();
        for (U j = 0; j < 28; ++j)
            ram[src - 28 + j] = ram[src + j];
        part.source_index = 19;
        part.source = src - 28;
        h(front - 28 + 22, 6);
        CHECK(!run(32));
        reset();
        for (U j = 0; j < 28; ++j)
            ram[foot - 28 + j] = ram[foot + j];
        part.index = 51;
        part.descriptor = foot - 28;
        h(front + 22, 5);
        CHECK(!run(32));
        reset();
        h(foot + 14, 0);
        h(src + 14, 0);
        h(foot + 6, 1);
        h(src + 6, 1);
        part.end += 8;
        cover(15);
        CHECK(!run(32)); // no inverse exception for aux without effects
    }
    std::puts("PASS attachment polygon and effect checks");
}
