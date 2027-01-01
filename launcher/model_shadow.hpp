#pragma once
// AC1 projects the middle assembly bank a second time onto the floor. Only
// a complete P1 proxy with a matching body capture may use that transform.
#include "model_fx.hpp"
#include "model_glb.hpp"
#include "model_parts.hpp"
#include "gpu_primitive_reject.h"

namespace acmodel::shadow {
using U = uint32_t;
using owner_detail::Ram;
constexpr U caller = 0x57a84;
constexpr U quad = 0x280a0a0a;
constexpr uint16_t shade = 1 | (1 << 5) | (1 << 10); // Native RGB555 of (10,10,10).

inline bool supported(Disc disc) {
    return disc == Disc::Ac10 || disc == Disc::Ac11;
}

// These AC1 effect callbacks can reuse the scratch entry for the last
// floor joint. They never contribute a vertex to a replacement model.
inline bool following_effect(U link) {
    return link == 0x61d10 || link == 0x61eb8;
}

// Observed proxy topologies across ordinary, light and heavy equipment.
// Some have extra triangle records which do not participate in this pass.
inline U quad_count(U vertices, U faces) {
    switch (vertices) {
    case 8:
        return faces == 5 || faces == 6 ? faces : 0;
    case 10:
        return faces == 9 ? 7 : 0;
    case 12:
        return faces == 10 ? 10 : 0;
    case 14:
        return faces == 13 ? 11 : 0;
    case 16:
        return faces == 12 ? 12 : 0;
    case 20:
        return faces == 20 ? 16 : 0;
    default:
        return 0;
    }
}

// A different descriptor can reserve an effect packet before its first
// projection. Only exclude that exact reservation and neutral start color.
// packets() must still prove every floor vertex, tag and command in order.
inline U floor_end(const Ram& m, const rig::Binding& b, U begin, U cursor, U nextLink) {
    const U reserved = nextLink == 0x60a8c ? 32u : nextLink == 0x60950 ? 40u : 0u;
    const U quads = quad_count(b.primary, b.face_count);
    if (!reserved || !quads || !begin || begin >= cursor || cursor > owner_detail::limit ||
        cursor - begin != 24 * quads + reserved)
        return cursor;
    const U end = cursor - reserved;
    return m.w(end + 4) == 0x00808080 ? end : cursor;
}

inline bool contact(Slot slot) {
    switch (slot) {
    case Slot::TankBase:
    case Slot::ShinLeft:
    case Slot::ShinRight:
    case Slot::FootLeft:
    case Slot::FootRight:
    case Slot::QuadLowerFrontLeft:
    case Slot::QuadLowerFrontRight:
    case Slot::QuadLowerRearLeft:
    case Slot::QuadLowerRearRight:
        return true;
    default:
        return false;
    }
}

inline bool middle(const Head& a, const rig::Binding& b) {
    return b.part.index >= a.stride && b.part.index < 2 * a.stride;
}

// Keep the ordinary mesh and FX validators unchanged. A proxy must be the
// same mount in the same three-bank source block as a verified body.
inline void include_proxies(rig::Assembly& rig, const Head& a, const Ram& m) {
    if (!a.count || !a.stride || a.stride > rig.rows.size() / 3)
        return;
    for (U i = 0; i < a.stride; ++i) {
        const auto& body = rig.rows[i].part.descriptor ? rig.rows[i] : rig.rows[i + 2 * a.stride];
        if (!body.part.descriptor || !body.width || !body.valid(m, a))
            continue;
        owner_detail::Block src;
        if (!m.block(body.base, src) || src.count != body.width * 3)
            continue;
        const U row = i + a.stride, k = body.width + body.part.source_index % body.width;
        const U d = a.list + row * 28, s = src.at(k);
        const U n = m.h(d + 4), faces = m.h(d + 20), p = m.ptr(d);
        const U quads = quad_count(n, faces);
        if (!quads || m.h(d + 6) || (m.h(d + 14) & 255) || (m.h(s + 14) & 255) || !src.payload(p, n * 8))
            continue;
        rig::Binding b{{row, k, d, s, p, p + n * 8, m.ptr(d + 8), m.ptr(d + 16), m.ptr(d + 24)},
                       body.tag,
                       body.base,
                       body.width,
                       n,
                       body.slot,
                       faces,
                       0,
                       m.h(d + 12)};
        if (!b.valid(m, a) || !src.payload(b.part.normals, b.normal_count * 8) ||
            !src.payload(b.part.primitives, 16 * faces + 4 * quads) || !src.payload(b.part.extra, 4))
            continue;
        bool alias = false;
        for (U j = 0; j < src.count; ++j) {
            const U other = src.at(j), q = m.ptr(other);
            if (j != k && q && q < b.part.end && p < q + m.span(other)) {
                alias = true;
                break;
            }
        }
        if (!alias)
            rig.rows[row] = b;
    }
}

// The caller walks player joints in descending attachment order. A foreign
// actor drawing an identical proxy cannot authorize a replacement.
inline bool joint(const Head& a, const rig::Binding& b, const Ram& m, U joint_cursor) {
    if (!middle(a, b) || !a.pose || a.pose > owner_detail::limit - 36)
        return false;
    const U first = m.ptr(a.pose + 32);
    const U i = b.part.index - a.stride;
    const U at = first + 124 * (a.stride - 1 - i);
    return first && at <= owner_detail::limit - 124 && joint_cursor == at + 56 && m.h(at + 18) == i;
}

// A body matrix is full-rank. A ground projection loses one axis even
// for a tilted camera. Allow small fixed-point roundoff in the product.
inline bool flattened(const int16_t (&r)[3][3]) {
    const auto minor = [&](int a, int b) { return int64_t(r[1][a]) * r[2][b] - int64_t(r[1][b]) * r[2][a]; };
    const auto det = r[0][0] * minor(1, 2) - r[0][1] * minor(0, 2) + r[0][2] * minor(0, 1);
    return std::abs(det) < (int64_t(4096) * 4096 * 4096) / 100;
}

struct Depth {
    std::array<uint16_t, 20> vertex{};
    std::array<float, 16> face{};
};

// Reconstruct each native quad in allocation order, including coincident
// screen points. Native triangle records in this pass emit no quads.
inline bool packets(const Ram& m, const rig::Binding& b, const fx::Capture& samples, U start, U end, Depth& z,
                    fx::Split& out) {
    const U n = b.primary;
    const U count = quad_count(n, b.face_count);
    owner_detail::Block src;
    if (!count || !start || end <= start || end > owner_detail::limit || (start & 3) ||
        end - start != 24 * count || samples.invalid || samples.count != n || !m.block(b.base, src) ||
        (start < src.end && end > src.base) || !src.payload(b.part.primitives, 16 * b.face_count + 4 * count))
        return false;
    for (U i = 0; i < n; ++i)
        if (!samples.seen[i] || !z.vertex[i] || z.vertex[i] == 65535)
            return false;
    out = {};
    U record = b.part.primitives;
    for (U i = 0; i < b.face_count; ++i) {
        if (!src.payload(record, 4))
            return false;
        const U code = m.w(record);
        if (count < b.face_count && code == 0x20000304) {
            record += 16;
            continue;
        }
        const U j = out.count, a = start + 24 * j;
        if (j >= count || code != 0x28000405 || !src.payload(record, 20) || (m.w(a) >> 24) != 5 ||
            m.w(a + 4) != quad)
            return false;
        U sum = 0;
        for (U k = 0; k < 4; ++k) {
            const U ref = m.h(record + 10 + 2 * k);
            if ((ref & 15) || ref / 16 >= n || m.w(a + 8 + 4 * k) != samples.xy[ref / 16])
                return false;
            sum += z.vertex[ref / 16];
        }
        z.face[j] = sum * .25f;
        out.command[j] = uint16_t(a + 4 - start);
        out.lane[j] = fx::Lane::Body;
        ++out.count;
        record += 20;
    }
    out.body = out.count;
    return out.count == count;
}

// Keep only support points of indexed faces. Unused POSITION bounds used
// for registering smaller mods must never reintroduce stock-sized shadows.
// This load-time stencil bounds projection work independently of face count.
constexpr U maxSupport = 98; // outer shell of a 5x5x5 direction grid
inline std::vector<Point> shell(const std::vector<Point>& points) {
    std::vector<Point> result;
    result.reserve(maxSupport);
    for (int x = -2; x <= 2; ++x)
        for (int y = -2; y <= 2; ++y)
            for (int z = -2; z <= 2; ++z) {
                if (std::max({std::abs(x), std::abs(y), std::abs(z)}) != 2)
                    continue;
                size_t best = points.size();
                float maximum = 0;
                for (size_t k = 0; k < points.size(); ++k) {
                    const auto v = points[k];
                    const float d = x * v.x + y * v.y + z * v.z;
                    if (best == points.size() || d > maximum) {
                        best = k;
                        maximum = d;
                    }
                }
                if (best == points.size())
                    return {};
                const auto p = points[best];
                if (std::none_of(result.begin(), result.end(),
                                 [&](Point q) { return p.x == q.x && p.y == q.y && p.z == q.z; }))
                    result.push_back(p);
            }
    return result;
}

// One hull across a tracked chassis would fill the cutouts between
// its tracks. Clip at four lateral planes once on load, keeping the
// edge intersections in both adjacent bands to prevent cracks.
constexpr U bands = 5;
using Silhouette = std::vector<std::vector<Point>>;
inline Silhouette support(const Mesh& mesh, Slot slot) {
    std::vector<bool> used(mesh.positions.size());
    for (const auto& f : mesh.triangles)
        used[f.a] = used[f.b] = used[f.c] = true;
    std::vector<Point> points;
    for (size_t i = 0; i < used.size(); ++i)
        if (used[i])
            points.push_back(mesh.positions[i]);
    if (points.empty())
        return {};
    if (slot != Slot::TankBase)
        return {shell(points)};
    auto range = std::minmax_element(points.begin(), points.end(),
                                     [](Point a, Point b) { return a.x < b.x; });
    const float left = range.first->x, width = range.second->x - left;
    if (!(width > 0))
        return {shell(points)};
    std::array<std::vector<Point>, bands> sections;
    for (auto p : points) {
        const auto i = std::min(bands - 1, U((p.x - left) * bands / width));
        sections[i].push_back(p);
    }
    const auto split = [&](Point a, Point b) {
        if (a.x > b.x)
            std::swap(a, b);
        if (a.x == b.x)
            return;
        for (U i = 1; i < bands; ++i) {
            const float x = left + width * (float(i) / bands);
            if (x < a.x || x > b.x)
                continue;
            const float t = (x - a.x) / (b.x - a.x);
            const Point p{x, a.y + t * (b.y - a.y), a.z + t * (b.z - a.z)};
            sections[i - 1].push_back(p);
            sections[i].push_back(p);
        }
    };
    for (const auto& t : mesh.triangles) {
        const auto& p = mesh.positions;
        split(p[t.a], p[t.b]);
        split(p[t.b], p[t.c]);
        split(p[t.c], p[t.a]);
    }
    Silhouette result;
    for (const auto& band : sections) {
        auto hull = shell(band);
        if (hull.size() >= 3)
            result.push_back(std::move(hull));
    }
    return result;
}

template <class V> struct Fan {
    std::array<V, maxSupport> ring{};
    std::array<uint8_t, maxSupport> command{};
    V center{};
    unsigned count{};

    // Match the native ordering table by depth for suspended parts.
    // A contact shadow goes under its opaque tread at the first floor
    // packet, before the game's near edge can paint over the model.
    template <class Project>
    bool prepare(const std::vector<Point>& points, Project project, const Depth& z, U quads, bool ground) {
        if (points.size() < 3 || points.size() > maxSupport || !quads || quads > z.face.size())
            return false;
        std::array<V, maxSupport> projected;
        for (size_t i = 0; i < points.size(); ++i)
            if (!project(points[i], projected[i]))
                return false;
        const auto end = projected.begin() + points.size();
        std::sort(projected.begin(), end,
                  [](const V& a, const V& b) { return a.fx < b.fx || (a.fx == b.fx && a.fy < b.fy); });
        const int n = int(std::unique(projected.begin(), end,
                                      [](const V& a, const V& b) { return a.fx == b.fx && a.fy == b.fy; }) -
                          projected.begin());
        if (n < 3)
            return false;
        std::array<U, 2 * maxSupport> edge;
        U size = 0;
        const auto append = [&](U i, U base) {
            const auto& c = projected[i];
            while (size >= base + 2) {
                const auto& a = projected[edge[size - 2]];
                const auto& b = projected[edge[size - 1]];
                if (int64_t(b.fx - a.fx) * (c.fy - a.fy) > int64_t(b.fy - a.fy) * (c.fx - a.fx))
                    break;
                --size;
            }
            edge[size++] = i;
        };
        for (int i = 0; i < n; ++i)
            append(i, 0);
        const U base = size - 1;
        for (int i = n - 2; i >= 0; --i)
            append(i, base);
        count = size - 1;
        if (count < 3 || count > ring.size())
            return false;
        int64_t sx = 0, sy = 0;
        float invZ = 0;
        for (U i = 0; i < count; ++i) {
            const V& v = ring[i] = projected[edge[i]];
            sx += v.fx;
            sy += v.fy;
            invZ += 1.f / v.z;
        }
        center.fx = int32_t(sx / count);
        center.fy = int32_t(sy / count);
        center.z = count / invZ;
        for (U i = 0; i < count; ++i) {
            const V& a = ring[i];
            const V& b = ring[(i + 1) % count];
            const int32_t x[] = {center.fx >> 16, a.fx >> 16, b.fx >> 16};
            const int32_t y[] = {center.fy >> 16, a.fy >> 16, b.fy >> 16};
            if (psx_gpu_triangle_oversize(x, y, 0, 1, 2))
                return false;
            const float depth = (center.z + a.z + b.z) / 3.f;
            U best = 0;
            for (U j = 1; !ground && j < quads; ++j)
                if (std::abs(depth - z.face[j]) < std::abs(depth - z.face[best]))
                    best = j;
            command[i] = uint8_t(best);
        }
        return true;
    }

    template <class Draw> void emit(U j, Draw draw) const {
        for (U i = 0; i < count; ++i)
            if (command[i] == j)
                draw(center, ring[(i + 1) % count], ring[i]);
    }
};

template <class V> struct Outline {
    std::array<Fan<V>, bands> fans{};
    U size{}, count{};
    template <class Project>
    bool prepare(const Silhouette& sections, Project project, const Depth& z, U quads, bool ground) {
        size = count = 0;
        if (sections.empty() || sections.size() > fans.size())
            return false;
        for (const auto& points : sections) {
            if (!fans[size].prepare(points, project, z, quads, ground))
                return false;
            count += fans[size++].count;
        }
        return true;
    }
    template <class Draw> void emit(U j, Draw draw) const {
        for (U i = 0; i < size; ++i)
            fans[i].emit(j, draw);
    }
};
} // namespace acmodel::shadow
