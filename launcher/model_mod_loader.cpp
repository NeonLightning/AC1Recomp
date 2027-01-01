// Installed, data-only appearance mods. Resolve the player's assembled parts
// read-only, then substitute host geometry for its validated GP0 commands.
// No addresses or executable callbacks are ever taken from the mod package.
#include "ac_model.h"
#include "model_glb.hpp"
#include "model_albedo.hpp"
#include "model_parts.hpp"
#include "model_fx.hpp"
#include "model_shadow.hpp"
#include "mod_plugins.h"
#include "mod_runtime.h"
#include "gte.h"
#include "gpu_render.h"
#include "gpu_primitive_reject.h"
#include "psx_cycle_freeze.h"
#include "sio.h"

#include <cstdio>
#include <cstdlib>

extern "C" {
extern uint64_t s_frame_count;
uint8_t* memory_get_ram_ptr();
uint8_t* memory_get_scratchpad_ptr();
int psx_netplay_active(void);
int ac_model_enabled = 0;
}

namespace acmodel {
namespace {
using State = PSXRecomp::GTE::GTEState;
using U = uint32_t;
using I = int32_t;
using owner_detail::Ram;
constexpr U Invalid = UINT32_MAX;
// Each pass submits independent mounts through one ordering table. Use a
// bounded ring, indexed by packet address, so capture doesn't evict siblings
// or require a linear scan of every joint on each emulated GPU command.
constexpr U historySlots = 96;
struct Extents {
    I lo[3] = {32767, 32767, 32767}, hi[3] = {-32768, -32768, -32768};
    void add(const State& g) {
        for (int k = 0; k < 3; ++k) {
            lo[k] = std::min(lo[k], I(g.V0[k]));
            hi[k] = std::max(hi[k], I(g.V0[k]));
        }
    }
    float mid(int k) const { return float(lo[k] + hi[k]) * 0.5f; }
    float range(int k) const { return float(hi[k] - lo[k]); }
};
struct Projection {
    rig::Binding binding;
    U descriptor{}, pool{}, begin{}, frame{};
    Extents body, emitter;
    I tip = -32768;
    fx::Capture samples;
    State pose{};
    U jointCursor{}; // Nonzero only during a verified P1 floor pass.
    shadow::Depth depth;
    rig::Binding caster;
};
struct Vertex {
    float x, y, z;
    I fx, fy;
};
struct DrawGroup {
    shadow::Outline<Vertex> outline;
    Projection capture;
    U end{}, matched{}, sequence{}, casterSequence{};
    bool fresh() const {
        return capture.descriptor && U(s_frame_count) - capture.frame <= 6;
    }
    fx::Split split;
    // Each lane is committed separately. A failed or absent replacement
    // always leaves every native packet in that lane untouched.
    enum Status : uint8_t { Pending, Deferred, Rendered, Stock };
    bool castsFloor = false;
    Status status[2]{};
    std::array<bool, fx::faces> consumed{};
    std::array<U, fx::span / 4> original{};
};
struct Projected {
    uint16_t a, b, c, color;
    float z;
    const Face* face;
    float light;
};

AlbedoSet<pieces> albedos;

struct Batch {
    std::vector<Vertex> vertices;
    std::vector<Projected> visible;
    void reserve(const Mesh& mesh) {
        vertices.resize(std::max(vertices.size(), mesh.positions.size()));
        visible.reserve(mesh.triangles.size());
    }
};

struct Replacement {
    Mesh mesh;
    shadow::Silhouette silhouette;
    // At most one pending contact draw per slot. A second instance
    // uses the ordinary scratch batch without overwriting this one.
    Batch contact;
    U waiting = Invalid;
    I dx{}, dy{};
    U shadows{};
    uint64_t albedo = 0;
    U shown = 0, skipped = 0;
    // Active installed packages have unique positive ranks. A claimed rank
    // with an empty mesh blocks lower ranks after a duplicate slot declaration.
    int priority = 0;
    bool active() const { return !mesh.triangles.empty(); }
};
struct Cache {
    Disc disc = Disc::Unknown;
    std::array<Replacement, pieces> parts{};
    Head owner{};
    rig::Assembly rig;
    U frame = Invalid, lastPlayable = Invalid;
    bool recent(U now) const {
        // Keep the normal draw lifetime and cap a continuous exit at five seconds.
        return owner.count && now - frame <= 6 && now - lastPlayable <= 300;
    }
    U groups{}, hits{}, shown{}, skipped{};
    Projection pending;
    std::vector<DrawGroup> history;
    std::vector<uint8_t> byAddress;
    Batch scratch;
    bool trace = false;
    bool active(Slot s) const { return s != Slot::None && parts[size_t(s)].active(); }
    void forget_draws() {
        pending.descriptor = 0;
        for (auto& g : history)
            g.capture.descriptor = 0;
    }
};

Cache& cache() {
    static Cache c;
    return c;
}
void reset() {
    ac_model_enabled = 0;
    albedos.clear();
    cache() = Cache{};
}

// Keep the neck origin and physical scale for heads. Normalize the other
// rigid meshes once on load. In combat each uses its own posed local bounds.
bool normalize(Mesh& mesh, Slot slot) {
    if (slot == Slot::Head)
        return true;
    Point lo{8, 8, 8}, hi{-8, -8, -8};
    for (auto v : mesh.positions) {
        lo.x = std::min(lo.x, v.x);
        lo.y = std::min(lo.y, v.y);
        lo.z = std::min(lo.z, v.z);
        hi.x = std::max(hi.x, v.x);
        hi.y = std::max(hi.y, v.y);
        hi.z = std::max(hi.z, v.z);
    }
    const float x = hi.x - lo.x, y = hi.y - lo.y, z = hi.z - lo.z;
    if (x < 0.00001f || y < 0.00001f || z < 0.00001f)
        return false;
    const bool blade = slot == Slot::BladeLeft;
    for (auto& v : mesh.positions) {
        v.x = (v.x - (lo.x + hi.x) * 0.5f) / (blade ? y : x);
        v.y = ((blade ? hi.y : (lo.y + hi.y) * 0.5f) - v.y) / y;
        v.z = ((lo.z + hi.z) * 0.5f - v.z) / (blade ? y : z);
        if (blade && (std::abs(v.x) > 2 || std::abs(v.z) > 2))
            return false;
    }
    return true;
}

void enable(bool head) {
    using namespace PSXRecompV4;
    std::string feature;
    const auto* pkg = mod_runtime_active_owner(feature);
    if (!pkg || pkg->origin != ModPackageOrigin::Installed)
        return;
    const int priority = mod_runtime_active_priority();
    if (priority <= 0)
        return;
    auto& c = cache();
    for (size_t j = head ? 0 : 1; j < (head ? 1 : pieces); ++j) {
        auto& part = c.parts[j];
        if (priority < part.priority)
            continue;
        const Slot slot = Slot(j);
        const auto path = pkg->root / filenames[j];
        std::error_code ec;
        if (!head && !std::filesystem::exists(std::filesystem::symlink_status(path, ec)))
            continue;
        Mesh mesh;
        if (!glb::load(path, mesh) || !normalize(mesh, slot)) {
            std::fprintf(stderr, "Player model rejected invalid %s for %s\n", filenames[j],
                         pkg->id.c_str());
            continue;
        }
        // A rejected mesh never displaces a valid supplier. Retire the entire
        // previous slot, including contacts and any references into its mesh.
        const bool duplicate = priority == part.priority;
        if (part.active()) {
            c.forget_draws();
            c.scratch.visible.clear();
            albedos.clear(j, j + 1);
            part = Replacement{};
        }
        part.priority = priority;
        if (duplicate) {
            std::fprintf(stderr, "Player model conflict: package %s claims %s more than once. Keeping stock.\n",
                         pkg->id.c_str(), filenames[j]);
            continue;
        }
        c.scratch.reserve(mesh);
        if (shadow::contact(slot))
            part.contact.reserve(mesh);
        std::fprintf(stderr, "Player model loaded %s/%s faces=%zu slot=%s\n", pkg->id.c_str(),
                     feature.c_str(), mesh.triangles.size(), filenames[j]);
        if (std::any_of(mesh.triangles.begin(), mesh.triangles.end(), [](const Face& f) { return f.mapped; })) {
            part.albedo = albedos.load(j, path);
            if (part.albedo)
                std::fprintf(stderr, "Player model albedo loaded slot=%s\n", filenames[j]);
        }
        if (slot != Slot::BladeLeft)
            part.silhouette = shadow::support(mesh, slot);
        part.mesh = std::move(mesh);
    }
    const char* trace = std::getenv("AC1_MODEL_TRACE");
    c.trace = trace && !std::strcmp(trace, "1");
}
void enable_head() {
    enable(true);
}
void enable_parts() {
    enable(false);
}

inline U offset(U address) {
    return address >= 0x80010000 && address < 0x80200000 ? address - 0x80000000 : 0;
}

inline U cursor(const Ram& m, U pool) {
    return pool && pool <= owner_detail::limit - 12 ? m.ptr(pool + 8) : 0;
}

bool same_owner(const Cache& c, const Ram& m, const rig::Binding& binding) {
    const auto& a = c.owner;
    const auto* current = c.rig.find(binding.part.descriptor, a);
    using Gate = AcHardLock::Session;
    return a.count && current && binding.matches(*current) &&
           AcPresentation::combat_scene(*a.layout, m.bytes, a.stride) &&
           (Gate::can_lock_now(*a.layout, m.bytes) || (c.recent(U(s_frame_count)) && exit_pose(*a.layout, m.bytes))) &&
           Gate::is_p1_active(*a.layout, m.bytes) &&
           m.ptr(a.actor + a.layout->off.actor_ctrl) == a.controller &&
           m.ptr(a.actor + a.pose_offset) == a.pose && m.ptr(a.pose + 0x1c) == a.combined &&
           m.ptr(a.bank + 4 * 0x80) == a.combined && m.ptr(a.bank + 4 * 0xe2) == a.head &&
           binding.valid(m, a);
}

// Projection caller -> source vertex register. Only observed part passes
// qualify. The floor has a separate caller and stricter ownership checks.
U input_register(Disc disc, bool arena, U link) {
    if (disc == Disc::MoA) {
        if (arena) {
            if (link == 0x5f124 || link == 0x5f150 || link == 0x6b73c)
                return 6;
            if (link == 0x60240)
                return 24;
            if (link == 0x6ca28)
                return 25;
        } else {
            if (link == 0x6ac48 || link == 0x6ac7c || link == 0x5e12c || link == 0x5e158)
                return 6;
            if (link == 0x5f248)
                return 24;
            if (link == 0x6bf68)
                return 25;
        }
    } else if (disc != Disc::PP) {
        switch (link) {
        case 0x58134:
        case 0x58168:
            return 5;
        case 0x59270:
            return 14;
        case 0x64eac:
        case 0x64ef0:
            return 6;
        case 0x661e4:
            return 24;
        }
    } else if (arena) {
        switch (link) {
        case 0x57500:
        case 0x5752c:
        case 0x63a28:
        case 0x63a5c:
            return 6;
        case 0x5861c:
            return 24;
        case 0x64d48:
            return 25;
        }
    } else {
        switch (link) {
        case 0x5648c:
        case 0x564b8:
        case 0x62ed8:
        case 0x62f0c:
            return 6;
        case 0x575a8:
            return 24;
        case 0x641f8:
            return 25;
        }
    }
    return 0;
}

// The original head plugin has only one lane. Require exact projected
// vertices, preserving support for older head-only models.
bool head_packets(fx::Split& split, const Projection& b, const Ram& m, U end) {
    U count = 0;
    for (U p = b.begin; p < end;) {
        const U words = m.w(p) >> 24;
        if (words < 4 || words > 12 || (end - p) < 4 * (words + 1) || count >= fx::faces)
            return false;
        const U op = m.w(p + 4) >> 24;
        if (op < 0x20 || op > 0x3f || words != fx::detail::words(op))
            return false;
        for (U i = 0; i < fx::detail::corners(op); ++i) {
            const U v = m.w(p + 8 + 4 * i * fx::detail::step(op));
            bool found = false;
            const auto& samples = b.samples;
            for (U k = 0; k < std::min<U>(fx::vertices, (b.binding.part.end - b.binding.part.begin) / 8);
                 ++k)
                if (samples.seen[k] && samples.xy[k] == v) {
                    found = true;
                    break;
                }
            if (!found)
                return false;
        }
        split.command[count] = uint16_t(p + 4 - b.begin);
        split.lane[count++] = fx::Lane::Body;
        p += 4 * (words + 1);
    }
    split.count = split.body = count;
    split.effect = 0;
    return true;
}

// The beam starts at both the near auxiliary points and the ordinary
// emitter corners used by the verified FX list. The last point is the tip.
bool beam_root(const Projection& b, const fx::Split& split, const Ram& m, Extents& root) {
    const auto& part = b.binding.part;
    const U primary = b.binding.primary, total = (part.end - part.begin) / 8;
    if (total <= primary || total > fx::vertices)
        return false;
    const U aux = total - primary;
    if (aux != 3 && aux != 5 && aux != 7)
        return false;
    if (split.expected_fx != 8 && !(aux == 3 && (split.expected_fx == 2 || split.expected_fx == 4)))
        return false;
    for (U i = primary; i < total; ++i)
        if (!split.fx_point(i))
            return false;
    root = b.emitter;
    for (U i = 0; i < primary; ++i)
        if (split.fx_point(i)) {
            for (U k = 0; k < 3; ++k) {
                const U u = m.h(part.begin + 8 * i + 2 * k);
                const I v = I(u) - (u & 0x8000u ? 65536 : 0);
                root.lo[k] = std::min(root.lo[k], v);
                root.hi[k] = std::max(root.hi[k], v);
            }
        }
    return root.lo[1] <= root.hi[1] && b.tip > root.hi[1];
}

// Project the same physical part that supplied the current body dimensions.
// The middle bank is a collection of crude contact boxes, never a scale source.
DrawGroup* caster_for(Cache& c, const Projection& b, const Ram& m) {
    const auto& a = c.owner;
    DrawGroup* found = nullptr;
    for (auto& group : c.history) {
        const auto& body = group.capture;
        if (!body.descriptor || body.jointCursor || body.pool != b.pool || group.end > b.begin ||
            b.frame - body.frame > 1 || body.binding.slot != b.binding.slot ||
            body.binding.part.index % a.stride != b.binding.part.index % a.stride ||
            body.binding.base != b.binding.base || group.status[0] == DrawGroup::Stock ||
            body.samples.count < body.binding.primary ||
            !same_owner(c, m, body.binding))
            continue;
        if (!found || body.begin > found->capture.begin)
            found = &group;
    }
    return found;
}

bool capture_group(Cache& c, DrawGroup& out, const Projection& b, const Ram& m, U end) {
    if (!b.begin || end <= b.begin || end > owner_detail::limit || end - b.begin > fx::span || !b.pose.H ||
        b.samples.invalid || b.samples.count < 3 || !same_owner(c, m, b.binding))
        return false;
    DrawGroup* caster = nullptr;
    auto depth = b.depth;
    if (b.jointCursor) {
        caster = caster_for(c, b, m);
        if (!caster || !shadow::flattened(b.pose.RT) ||
            !shadow::joint(c.owner, b.binding, m, b.jointCursor) ||
            !shadow::packets(m, b.binding, b.samples, b.begin, end, depth, out.split))
            return false;
    } else if (b.binding.slot == Slot::Head) {
        if (!head_packets(out.split, b, m, end))
            return false;
    } else if (!fx::resolve(m, c.owner.bank, b.binding.part, b.samples, b.begin, end, out.split))
        return false;
    // Beam effects are allowed only on the left forearm of ordinary arms,
    // with the complete active strip and its projected tip. Preserve all
    // other effects even when replacing the body of the same component.
    const auto& split = out.split;
    Extents root;
    const bool blade = b.binding.slot == Slot::ForearmLeft && b.binding.width == 7 &&
                       c.active(Slot::BladeLeft) && split.complete_fx() && beam_root(b, split, m, root);
    out.status[0] = c.active(b.binding.slot) && split.body ? DrawGroup::Pending : DrawGroup::Stock;
    out.status[1] = blade ? DrawGroup::Pending : DrawGroup::Stock;
    if (out.status[0] == DrawGroup::Stock && !blade)
        return false;
    out.capture = b;
    out.sequence = c.groups;
    out.castsFloor = false;
    if (caster) {
        caster->castsFloor = true;
        out.casterSequence = caster->sequence;
        out.capture.caster = caster->capture.binding;
        out.capture.body = caster->capture.body;
        out.capture.depth = depth;
    }
    if (blade)
        out.capture.emitter = root;
    out.end = end;
    out.matched = 0;
    std::fill_n(out.consumed.begin(), split.count, false);
    std::memcpy(out.original.data(), m.bytes + b.begin, end - b.begin);
    return true;
}

void finish(Cache& c, const Ram& m, U nextLink) {
    auto& b = c.pending;
    const U last = cursor(m, b.pool);
    const U end = b.jointCursor ? shadow::floor_end(m, b.binding, b.begin, last, nextLink) : last;
    if (b.begin && last > b.begin) {
        for (auto& prev : c.history)
            if (prev.capture.descriptor && prev.capture.begin < last && b.begin < prev.end)
                prev.capture.descriptor = 0;
    }
    // A blade-only mod observes the arm to find the beam. With a dormant
    // emitter there is nothing to replace or report as a failed draw.
    if (b.binding.slot == Slot::ForearmLeft && !c.active(Slot::ForearmLeft) &&
        b.samples.count == b.binding.primary) {
        b.descriptor = 0;
        return;
    }
    const size_t index = c.groups % c.history.size();
    auto& next = c.history[index];
    next.capture.descriptor = 0;
    if (capture_group(c, next, b, m, end)) {
        for (U i = 0; i < next.split.count; ++i)
            c.byAddress[(b.begin + next.split.command[i]) / 4] = uint8_t(index + 1);
        ++c.groups;
    } else {
        ++c.skipped;
        auto& part = c.parts[size_t(b.binding.slot)];
        ++part.skipped;
        if (c.trace && (part.skipped == 1 || part.skipped % 120 == 0))
            std::fprintf(stderr, "Player model kept stock slot=%s count=%u sampled=%u primary=%u span=%u\n",
                         filenames[size_t(b.binding.slot)], part.skipped, b.samples.count,
                         b.binding.primary, b.begin && end > b.begin ? end - b.begin : 0);
    }
    b.descriptor = 0;
}

uint16_t paint(U color, float light) {
    const auto c = [&](unsigned bit) -> unsigned {
        return unsigned(std::round(((color >> bit) & 255) * light * (31.f / 255.f)));
    };
    return uint16_t(c(0) | (c(8) << 5) | (c(16) << 10));
}
// Diagnostics are opt-in. An unavailable transform or an expired capture
// must defer to the game before drawing any replacement triangles.
bool fallback(Cache& c, Slot slot, const char* why) {
    if (c.trace && (c.skipped < 24 || c.skipped % 120 == 0))
        std::fprintf(stderr, "Player model fallback slot=%s reason=%s frame=%u\n", filenames[size_t(slot)],
                     why, U(s_frame_count));
    return false;
}

bool prepare(Cache& c, DrawGroup& group, Slot slot, I dx, I dy, Batch& batch) {
    const auto& b = group.capture;
    const auto& g = b.pose;
    auto& part = c.parts[size_t(slot)];
    const auto& mesh = part.mesh;
    Point anchor{b.body.mid(0), b.body.mid(1), b.body.mid(2)};
    Point scale{b.body.range(0), b.body.range(1), b.body.range(2)};
    if (slot == Slot::Head) {
        anchor.y = float(b.body.hi[1]);
        scale = {54.f, -54.f, -54.f};
    } else if (slot == Slot::BladeLeft) {
        anchor = {b.emitter.mid(0), float(b.emitter.lo[1]), b.emitter.mid(2)};
        const float length = float(b.tip) - anchor.y;
        scale = {length, length, length};
    } else if (scale.x <= 0 || scale.y <= 0 || scale.z <= 0)
        return fallback(c, slot, "flat-bounds");
    else
        mesh.fit.apply(anchor, scale);
    const auto project = [&](Point v, Vertex& p) -> bool {
        const float a = anchor.x + scale.x * v.x, b = anchor.y + scale.y * v.y,
                    d = anchor.z + scale.z * v.z;
        const auto camera = [&](int k) -> float {
            return g.TR[k] + (g.RT[k][0] * a + g.RT[k][1] * b + g.RT[k][2] * d) / 4096.f;
        };
        p.z = camera(2);
        if (!(p.z >= g.H * 0.5f + 1 && p.z < 65535))
            return fallback(c, slot, "depth-limit");
        const float factor = g.H / p.z;
        p.x = g.OFX / 65536.f + factor * camera(0) + dx;
        p.y = g.OFY / 65536.f + factor * camera(1) + dy;
        if (!(p.x >= -1024 && p.x < 2048 && p.y >= -1024 && p.y < 1536))
            return fallback(c, slot, "screen-limit");
        p.fx = I(std::round(p.x * 65536.f));
        p.fy = I(std::round(p.y * 65536.f));
        return true;
    };
    if (b.jointCursor) {
        if (!group.outline.prepare(part.silhouette, project, b.depth, group.split.count,
                                   shadow::contact(slot)))
            return fallback(c, slot, "shadow-outline");
        ++part.shadows;
        if (c.trace && (part.shadows == 1 || part.shadows % 60 == 0))
            std::fprintf(stderr, "Player model shadow slot=%s count=%u frame=%u row=%u faces=%u outline=%u\n",
                         filenames[size_t(slot)], part.shadows, b.frame, b.binding.part.index,
                         group.split.count, group.outline.count);
        return true;
    }
    for (size_t j = 0; j < mesh.positions.size(); ++j)
        if (!project(mesh.positions[j], batch.vertices[j]))
            return false;
    batch.visible.clear();
    for (const auto& tri : mesh.triangles) {
        const auto& p = batch.vertices[tri.a];
        const auto& q = batch.vertices[tri.b];
        const auto& r = batch.vertices[tri.c];
        const float a = q.x - p.x, b = q.y - p.y, d = r.x - p.x, e = r.y - p.y;
        const float area = a * e - b * d;
        if (std::abs(area) < 0.0001f || (!tri.doubleSided && area >= 0))
            continue;
        // Custom faces go straight to the renderer. Apply the same integer
        // size guard as ordinary GPU packets before emitting any triangle.
        const I xs[] = {p.fx >> 16, q.fx >> 16, r.fx >> 16};
        const I ys[] = {p.fy >> 16, q.fy >> 16, r.fy >> 16};
        if (psx_gpu_triangle_oversize(xs, ys, 0, 1, 2))
            return fallback(c, slot, "primitive-size");
        const float dz = q.z - p.z, ez = r.z - p.z, k = g.H / p.z;
        const float nx = (b * ez - e * dz) * k, ny = (d * dz - a * ez) * k, nz = a * e - b * d;
        const float light =
            0.66f + 0.34f * std::clamp((area < 0 ? 1.f : -1.f) * (-0.32f * nx - 0.69f * ny - 0.64f * nz) /
                                           std::sqrt(nx * nx + ny * ny + nz * nz),
                                       0.f, 1.f);
        batch.visible.push_back({tri.a, tri.b, tri.c, paint(tri.rgb, light), p.z + q.z + r.z, &tri, light});
    }
    if (batch.visible.empty())
        return fallback(c, slot, "no-visible-faces");
    std::sort(batch.visible.begin(), batch.visible.end(), [](auto& p, auto& q) { return p.z > q.z; });
    return true;
}

void draw(Cache& c, const DrawGroup& group, Slot slot, const Batch& batch) {
    const auto& b = group.capture;
    auto& part = c.parts[size_t(slot)];
    gr_set_semi_transparency(0, 0);
    gr_set_perspective_triangle(0, 0, 0, 0);
    for (auto& tri : batch.visible) {
        const auto& p = batch.vertices[tri.a];
        const auto& q = batch.vertices[tri.b];
        const auto& r = batch.vertices[tri.c];
        gr_set_precise_triangle(1, p.fx, p.fy, q.fx, q.fy, r.fx, r.fy);
        gr_set_depth_triangle(1, p.z, q.z, r.z);
        if (part.albedo && tri.face->mapped) {
            GrModelTriangle t{};
            t.image = part.albedo;
            t.flat = tri.color;
            t.light = tri.light;
            const auto* uv = tri.face->uv;
            const Vertex* corners[] = {&p, &q, &r};
            const float nearest = std::min({p.z, q.z, r.z});
            for (int k = 0; k < 3; ++k) {
                t.x[k] = corners[k]->fx >> 16;
                t.y[k] = corners[k]->fy >> 16;
                t.u[k] = uv[k].u;
                t.v[k] = uv[k].v;
                t.q[k] = nearest / corners[k]->z;
            }
            gr_draw_model_triangle(&t);
        } else {
            gr_draw_flat_triangle(p.fx >> 16, p.fy >> 16, q.fx >> 16, q.fy >> 16, r.fx >> 16, r.fy >> 16,
                                  tri.color);
        }
    }
    ++c.shown;
    ++part.shown;
    if (c.trace && (part.shown == 1 || part.shown % 60 == 0))
        std::fprintf(stderr,
                     "Player model draw shown=%u groups=%u skipped=%u packets=%u visible=%zu item=%d "
                     "arena=%d slot=%s count=%u stride=%u row=%u\n",
                     c.shown, c.groups, c.skipped, c.hits, batch.visible.size(), c.owner.item,
                     int(c.owner.arena), filenames[size_t(slot)], part.shown, c.owner.stride,
                     b.binding.part.index);
}

// DMA links may change when the ordering table is assembled. Check
// every captured payload before suppressing even one native command.
bool complete(const DrawGroup& group, const Ram& m) {
    const auto& split = group.split;
    const U start = group.capture.begin;
    for (U i = 0; i < split.count; ++i) {
        const U offset = split.command[i];
        if (offset < 4 || offset >= group.end - start || (offset & 3))
            return false;
        const auto* original = group.original.data() + offset / 4;
        const U n = original[-1] >> 24;
        if (n < 4 || n > 12 || n * 4 > group.end - start - offset ||
            (m.w(start + offset - 4) >> 24) != n ||
            std::memcmp(original, m.bytes + start + offset, 4 * n))
            return false;
    }
    return true;
}
} // namespace

void invalidate() {
    Cache& c = cache();
    c.frame = c.lastPlayable = Invalid;
    c.owner = {};
    c.forget_draws();
}

void bind(Disc disc) {
    auto& c = cache();
    invalidate();
    c.disc = disc;
    ac_model_enabled = 0;
    if (disc == Disc::Unknown ||
        std::none_of(c.parts.begin(), c.parts.end(), [](const auto& p) { return p.active(); }))
        return;
    const bool body =
        std::any_of(c.parts.begin() + 1, c.parts.end(), [](const auto& p) { return p.active(); });
    c.history.resize(body ? historySlots : 6u);
    c.byAddress.resize(owner_detail::limit / 4);
    ac_model_enabled = 1;
}

// Observe live RTPS inputs. A later RTPS or RTPT advances the descriptor
// cursor. A field boundary alone cannot finish a group (notably on MoA).
void project(const U* r, const State& g, bool single) {
    if (g_psx_render_pass_active)
        return;
    Cache& c = cache();
    const U now = U(s_frame_count);
    const Ram m{memory_get_ram_ptr()};
    const auto* scratch = memory_get_scratchpad_ptr();
    if (!m.bytes || !scratch) {
        invalidate();
        return;
    }

    U raw;
    std::memcpy(&raw, scratch + 16, sizeof(raw));
    const U d = offset(raw);
    const U link = r[31] & 0x1fffffu;
    auto& b = c.pending;
    if (b.descriptor) {
        // Never promote a timed-out or reallocated candidate.
        if (now - b.frame > 2 || b.pool != m.ptr(c.owner.bank - 16))
            b.descriptor = 0;
        // The last floor descriptor can remain in scratch for the first
        // projection of an effect. Close it before its cursor drifts. All
        // packet, joint and caster checks still run on the full group.
        else if (b.descriptor != d || (b.jointCursor && single && shadow::following_effect(link)))
            finish(c, m, single && b.descriptor != d ? link : 0);
    }
    const U tag = single && d && d <= owner_detail::limit - 28 && !(d & 3) ? m.h(d + 22) : 0;
    const bool candidate = tag >= 0xe0 && tag <= 0xe7;
    if (now != c.frame || (!c.owner.count && candidate)) {
        Head current;
        if (sio1_link_active || psx_netplay_active() ||
            !resolve(m.bytes, owner_detail::limit, c.disc, current, c.recent(now) ? &c.owner : nullptr)) {
            invalidate();
            c.frame = now;
            return;
        }
        if (!current.same_attachment(c.owner))
            c.forget_draws();
        c.frame = now;
        if (AcHardLock::Session::can_lock_now(*current.layout, m.bytes))
            c.lastPlayable = now;
        c.owner = current;
        c.rig.build(c.owner, m, [&](Slot s) { return c.active(s); });
        if (shadow::supported(c.disc))
            shadow::include_proxies(c.rig, c.owner, m);
    }
    if (!candidate || !c.owner.count)
        return;
    const auto& a = c.owner;
    const auto* mount = c.rig.find(d, a);
    if (!mount || mount->tag != tag)
        return;
    const bool ground = shadow::middle(a, *mount);
    if (ground && (link != shadow::caller || !shadow::joint(a, *mount, m, offset(r[16])))) {
        if (b.descriptor)
            b.begin = 0;
        return;
    }
    const U reg = ground ? 5 : input_register(c.disc, a.arena, link);
    if (!reg)
        return;
    const Part& part = mount->part;
    if (!b.descriptor) {
        b = Projection{};
        b.frame = now;
        b.binding = *mount;
        b.descriptor = d;
        b.pose = g;
        if (ground)
            b.jointCursor = offset(r[16]);
        b.pool = m.ptr(a.bank - 16);
        b.begin = cursor(m, b.pool);
    }
    if (!b.begin)
        return;
    const U p = offset(r[reg]);
    if (p < part.begin || p + 6 > part.end || (p - part.begin) % 8 || std::memcmp(m.bytes + p, g.V0, 6) ||
        std::memcmp(b.pose.RT, g.RT, sizeof(g.RT)) || std::memcmp(b.pose.TR, g.TR, sizeof(g.TR)) ||
        b.pose.H != g.H || b.pose.OFX != g.OFX || b.pose.OFY != g.OFY) {
        b.begin = 0;
        return;
    }
    const U ordinal = (p - part.begin) / 8;
    if (!b.samples.add(ordinal, U(g.SXY[2]))) {
        b.begin = 0;
        return;
    }
    if (ground) {
        if (ordinal >= b.depth.vertex.size() || offset(r[16]) != b.jointCursor)
            b.begin = 0;
        else
            b.depth.vertex[ordinal] = g.SZ[3];
        return;
    }
    if (ordinal < mount->primary || mount->slot == Slot::Head)
        b.body.add(g);
    else if (p + 8 == part.end)
        b.tip = I(g.V0[1]);
    else
        b.emitter.add(g);
}

static int face(U addr, const U* packet, int words, I dx, I dy) {
    if (addr == Invalid || !packet || words < 4 || words > 12 || g_psx_render_pass_active)
        return 0;
    auto& c = cache();
    addr &= 0x1fffffffu;
    if (!c.owner.count || addr >= owner_detail::limit || (addr & 3) || c.history.empty())
        return 0;
    const auto id = c.byAddress[addr / 4];
    if (!id || id > c.history.size())
        return 0;
    auto& group = c.history[id - 1];
    const auto& split = group.split;
    auto& b = group.capture;
    if (!group.fresh() || addr < b.begin + 4 || addr >= group.end ||
        U(words) * 4 > group.end - addr)
        return 0;
    const auto first = split.command.begin(), last = first + split.count;
    const auto it = std::lower_bound(first, last, addr - b.begin);
    if (it == last || *it != addr - b.begin)
        return 0;
    const U j = U(it - first);
    if (group.consumed[j])
        return 0;
    const bool effect = split.lane[j] == fx::Lane::Effect;
    auto& status = group.status[effect];
    group.consumed[j] = true;
    if (status != DrawGroup::Stock) {
        const Ram m{memory_get_ram_ptr()};
        const U* expected = group.original.data() + (addr - b.begin) / 4;
        if (!m.bytes || (expected[-1] >> 24) != U(words) || (m.w(addr - 4) >> 24) != U(words) ||
            std::memcmp(packet, expected, 4 * words) || std::memcmp(packet, m.bytes + addr, 4 * words) ||
            sio1_link_active || psx_netplay_active() || !same_owner(c, m, b.binding) ||
            (status == DrawGroup::Pending && !b.binding.owned(m, c.owner))) {
            fallback(c, b.binding.slot, "changed-draw");
            b.descriptor = 0;
            ++c.skipped;
            return 0;
        }
        if (b.jointCursor) {
            // The caster can be rejected after projection but before the
            // ordering table reaches its shadow. Keep both paths stock.
            const auto& caster = c.history[group.casterSequence % c.history.size()];
            if (!shadow::joint(c.owner, b.binding, m, b.jointCursor) || !same_owner(c, m, b.caster) ||
                (status == DrawGroup::Pending &&
                 (caster.sequence != group.casterSequence || caster.status[0] == DrawGroup::Stock ||
                  (caster.status[0] != DrawGroup::Rendered && (!caster.fresh() || !complete(caster, m))) ||
                  !b.caster.owned(m, c.owner)))) {
                b.descriptor = 0;
                return 0;
            }
        }
        const Slot slot = effect ? Slot::BladeLeft : b.binding.slot;
        auto& part = c.parts[size_t(slot)];
        if (status == DrawGroup::Pending) {
            // The first face is often the far edge of a tread. The game
            // draws the floor between its far and near faces. Validate and
            // prepare now, then issue the opaque contact piece at its near
            // face. Never postpone a blade, FX lane or unrelated object.
            const bool wait = group.castsFloor && split.count > 1 && split.count == split.body &&
                              shadow::contact(slot) &&
                              (part.waiting >= c.history.size() ||
                               !c.history[part.waiting].fresh() ||
                               c.history[part.waiting].capture.binding.slot != slot ||
                               c.history[part.waiting].status[0] != DrawGroup::Deferred);
            if ((wait || b.jointCursor) && !complete(group, m)) {
                b.descriptor = 0;
                return 0;
            }
            Batch& batch = wait ? part.contact : c.scratch;
            if (!c.active(slot) || !prepare(c, group, slot, dx, dy, batch)) {
                status = DrawGroup::Stock;
                ++c.skipped;
            } else if (wait) {
                part.waiting = U(id - 1);
                part.dx = dx;
                part.dy = dy;
                status = DrawGroup::Deferred;
            } else {
                if (!b.jointCursor)
                    draw(c, group, slot, batch);
                status = DrawGroup::Rendered;
            }
        } else if (status == DrawGroup::Deferred && group.matched + 1 == split.count) {
            if (part.waiting != U(id - 1) || dx != part.dx || dy != part.dy ||
                !b.binding.owned(m, c.owner) || !complete(group, m)) {
                b.descriptor = 0;
                ++c.skipped;
                return 0;
            }
            draw(c, group, slot, part.contact);
            part.waiting = Invalid;
            status = DrawGroup::Rendered;
        }
    }
    if (++group.matched == split.count)
        b.descriptor = 0;
    if (status == DrawGroup::Stock)
        return 0;
    if (b.jointCursor) {
        const U pass = shadow::contact(b.binding.slot) ? group.matched - 1 : j;
        group.outline.emit(pass, [](const Vertex& p, const Vertex& q, const Vertex& r) {
            gr_set_semi_transparency(0, 0);
            gr_set_perspective_triangle(0, 0, 0, 0);
            gr_set_precise_triangle(1, p.fx, p.fy, q.fx, q.fy, r.fx, r.fy);
            gr_set_depth_triangle(1, p.z, q.z, r.z);
            gr_draw_flat_triangle(p.fx >> 16, p.fy >> 16, q.fx >> 16, q.fy >> 16,
                                  r.fx >> 16, r.fy >> 16, shadow::shade);
        });
    }
    ++c.hits;
    return 1;
}
} // namespace acmodel

extern "C" int ac_model_face(uint32_t src, const uint32_t* data, int n, int x, int y) {
    return acmodel::face(src, data, n, x, y);
}

PSX_MOD_CONSTRUCTOR(register_player_models) {
    using namespace PSXRecompV4;
    for (const auto* id : {"ac.model.head.v1", "ac.model.parts.v1"}) {
        mod_register_session_reset_plugin(id, acmodel::reset);
        mod_register_savestate_plugin(id, acmodel::invalidate);
    }
    mod_register_activation_plugin("ac.model.head.v1", acmodel::enable_head, true);
    mod_register_activation_plugin("ac.model.parts.v1", acmodel::enable_parts, true);
}

extern "C" int gr_acquire_model_image(uint64_t image, GpuHdTextureImage* out) {
    return acmodel::albedos.acquire(image, out);
}
extern "C" void gr_release_model_image(GpuHdTextureImage* image) {
    acmodel::AlbedoSet<acmodel::pieces>::release(image);
}
