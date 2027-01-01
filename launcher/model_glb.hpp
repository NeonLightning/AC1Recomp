#pragma once

// Small static mesh profile, intentionally narrower than glTF. No URI access,
// animation, skinning, script, effect, texture upload or mod-provided code.
#include "../psxrecomp/runtime/third_party/json11/json11.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace acmodel {
struct Point {
    float x, y, z;
};
struct TexCoord { float u, v; };
struct Face {
    uint16_t a, b, c;
    uint32_t rgb;
    bool doubleSided;
    bool mapped = false;
    TexCoord uv[3]{};
};
// Optional accessory fit, authored in the mesh's +Y up, +Z forward space.
// The normalised pivot stays fixed when changing the equipment box.
struct RigidFit {
    Point scale{1.f, 1.f, 1.f}, extend{}, pivot{.5f, .5f, .5f};
    bool enabled = false;

    void apply(Point& anchor, Point& span) const {
        if (!enabled)
            return;
        auto axis = [](float& center, float& size, float factor, float add, float fixed) {
            const float length = std::clamp(size * factor + 54.f * add, size / 16.f, size * 1.5f);
            center += (size - length) * fixed;
            size = length;
        };
        axis(anchor.x, span.x, scale.x, extend.x, pivot.x - .5f);
        axis(anchor.y, span.y, scale.y, extend.y, .5f - pivot.y);
        axis(anchor.z, span.z, scale.z, extend.z, .5f - pivot.z);
    }
};
struct Mesh {
    std::vector<Point> positions;
    std::vector<Face> triangles;
    RigidFit fit;
};
namespace glb {
using json11::Json;
static constexpr uint32_t maxBytes = 1024 * 1024, maxVertices = 4096, maxFaces = 4096;

inline uint32_t u32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
inline bool integer(const Json& j, uint32_t limit, uint32_t& out) {
    if (!j.is_number())
        return false;
    const double x = j.number_value();
    if (!std::isfinite(x) || !(x >= 0 && x <= limit) || std::floor(x) != x)
        return false;
    out = static_cast<uint32_t>(x);
    return true;
}
inline bool offset(const Json& j, uint32_t& out) {
    out = 0;
    return j.is_null() || integer(j, maxBytes, out);
}
inline bool index(const Json& j, const Json& entries, uint32_t& out) {
    return integer(j, 1023, out) && out < entries.array_items().size();
}
struct Span {
    const uint8_t* base{};
    unsigned count{}, step{}, size{};
    const uint8_t* at(unsigned n) const { return base + n * step; }
};
struct Data {
    const Json& root;
    const uint8_t* bin;
    uint32_t bytes;
    std::array<uint32_t, 1024> offsets{};
    // Floats are either positions or UVs. Indices are unsigned scalars.
    enum class Field { Indices, Position, UV };
    bool view(const Json& key, Field field, Span& out) const {
        const bool vertex = field != Field::Indices;
        const bool xyz = field == Field::Position;
        uint32_t a, v, count, component, vo, ao, n, stride;
        if (!index(key, root["accessors"], a))
            return false;
        const auto& attr = root["accessors"][a];
        if (!attr["sparse"].is_null() ||
            (!attr["normalized"].is_null() && attr["normalized"] != Json(false)) ||
            !attr["extensions"].is_null() || attr["type"].string_value() != (xyz ? "VEC3" : vertex ? "VEC2" : "SCALAR") ||
            !integer(attr["componentType"], 5126, component) ||
            (vertex ? component != 5126 : (component != 5121 && component != 5123 && component != 5125)) ||
            !integer(attr["count"], vertex ? maxVertices : maxFaces * 3, count) || !count ||
            !offset(attr["byteOffset"], ao) || !index(attr["bufferView"], root["bufferViews"], v))
            return false;
        const auto& obj = root["bufferViews"][v];
        if (obj["buffer"] != Json(0) || !obj["extensions"].is_null() ||
            !integer(obj["byteLength"], bytes, n) || !offset(obj["byteOffset"], vo) || vo > bytes ||
            n > bytes - vo || ao >= n)
            return false;
        const uint32_t elem = xyz ? 12 : vertex ? 8 : (component == 5121 ? 1 : component == 5123 ? 2 : 4);
        const uint32_t align = vertex ? 4 : elem;
        stride = elem;
        if (!obj["byteStride"].is_null() && (!vertex || !integer(obj["byteStride"], 252, stride)))
            return false;
        if (stride < elem || stride % align || ao % align || (vo + ao) % align || elem > n - ao ||
            (count - 1) > (n - ao - elem) / stride)
            return false;
        out = {bin + vo + ao, count, stride, elem};
        return true;
    }
    bool color(const Json& p, uint32_t& rgb, bool& doubleSided) const {
        rgb = 0xffffff;
        if (p["material"].is_null())
            return true;
        uint32_t idx;
        if (!index(p["material"], root["materials"], idx))
            return false;
        const auto& m = root["materials"][idx];
        const auto& base = m["pbrMetallicRoughness"];
        if (!m.is_object() || (!m["alphaMode"].is_null() && m["alphaMode"].string_value() != "OPAQUE") ||
            (!m["doubleSided"].is_null() && !m["doubleSided"].is_bool()) ||
            (!base.is_null() && !base.is_object()) || !m["normalTexture"].is_null() ||
            !m["emissiveTexture"].is_null() || !m["occlusionTexture"].is_null() ||
            !base["baseColorTexture"].is_null() || !base["metallicRoughnessTexture"].is_null())
            return false;
        doubleSided = m["doubleSided"].bool_value();
        const auto& f = base["baseColorFactor"];
        if (f.is_null())
            return true;
        if (f.array_items().size() != 4 || f[3] != Json(1))
            return false;
        rgb = 0;
        for (int k = 0; k < 3; ++k) {
            double x = f[k].number_value();
            if (!f[k].is_number() || !std::isfinite(x) || !(x >= 0 && x <= 1))
                return false;
            x = x <= 0.0031308 ? 12.92 * x : 1.055 * std::pow(x, 1.0 / 2.4) - 0.055;
            rgb |= uint32_t(std::lround(std::clamp(x, 0.0, 1.0) * 255)) << (k * 8);
        }
        return true;
    }
    bool primitive(const Json& p, Mesh& out) {
        uint32_t rgb, accessor;
        bool doubleSided = false;
        Span points, indices;
        if ((!p["mode"].is_null() && p["mode"] != Json(4)) || !p["targets"].is_null() ||
            !p["extensions"].is_null() ||
            !index(p["attributes"]["POSITION"], root["accessors"], accessor) ||
            !view(p["attributes"]["POSITION"], Field::Position, points) || !view(p["indices"], Field::Indices, indices) ||
            indices.count % 3 || out.triangles.size() + indices.count / 3 > maxFaces ||
            !color(p, rgb, doubleSided))
            return false;
        // Different material groups can share one POSITION accessor. Transform
        // a shared vertex once per draw, irrespective of material count.
        if (!offsets[accessor]) {
            if (out.positions.size() + points.count > maxVertices)
                return false;
            offsets[accessor] = uint32_t(out.positions.size() + 1);
            for (unsigned i = 0; i < points.count; ++i) {
                float v[3];
                for (unsigned k = 0; k < 3; ++k) {
                    const uint32_t bits = u32(points.at(i) + 4 * k);
                    if ((bits & 0x7fffffffu) > 0x41000000u)
                        return false; // |x| > 8, Inf or NaN
                    std::memcpy(v + k, &bits, sizeof(float));
                }
                out.positions.push_back({v[0], v[1], v[2]});
            }
        }
        // Optional sidecars keep the v1 flat path for absent, malformed or
        // unsupported UVs. Validate before indexing, including interleaved data.
        // A shared POSITION need not have the same UVs in another primitive.
        Span uv;
        bool mapped = view(p["attributes"]["TEXCOORD_0"], Field::UV, uv) && uv.count == points.count;
        for (unsigned i = 0; mapped && i < uv.count; ++i) {
            float v[2];
            std::memcpy(v, uv.at(i), sizeof(v));
            mapped = v[0] >= 0 && v[0] <= 1 && v[1] >= 0 && v[1] <= 1;
        }
        const uint32_t start = offsets[accessor] - 1;
        for (unsigned i = 0; i < indices.count; i += 3) {
            uint16_t t[3];
            for (unsigned j = 0; j < 3; ++j) {
                const auto* b = indices.at(i + j);
                const uint32_t n = indices.size == 4   ? u32(b)
                                   : indices.size == 2 ? (b[0] | (b[1] << 8))
                                                       : b[0];
                if (n >= points.count)
                    return false;
                t[j] = uint16_t(start + n);
            }
            if (t[0] == t[1] || t[1] == t[2] || t[2] == t[0])
                return false;
            const auto a = out.positions[t[0]], b = out.positions[t[1]], c = out.positions[t[2]];
            const double x = b.x - a.x, y = b.y - a.y, z = b.z - a.z;
            const double u = c.x - a.x, v = c.y - a.y, w = c.z - a.z;
            if (y * w == z * v && z * u == x * w && x * v == y * u)
                return false;
            Face face{t[0], t[1], t[2], rgb, doubleSided};
            if (mapped) {
                for (int j = 0; j < 3; ++j) {
                    float v[2];
                    std::memcpy(v, uv.at(t[j] - start), sizeof(v));
                    face.uv[j] = {v[0], v[1]};
                }
                face.mapped = true;
            }
            out.triangles.push_back(face);
        }
        return true;
    }
};
inline RigidFit rigid_fit(const Json& obj) {
    RigidFit fit;
    if (!obj.is_object() || (obj["scale"].is_null() && obj["extend"].is_null()))
        return fit;
    const auto vec = [](const Json& v, float lo, float hi, Point& dst) {
        if (v.is_null())
            return true;
        if (v.array_items().size() != 3)
            return false;
        for (const auto& x : v.array_items())
            if (!x.is_number() || !(x.number_value() >= lo && x.number_value() <= hi))
                return false;
        dst = {float(v[0].number_value()), float(v[1].number_value()), float(v[2].number_value())};
        return true;
    };
    if (!vec(obj["scale"], 1.f / 16.f, 1.5f, fit.scale) ||
        !vec(obj["extend"], 0.f, 1.5f, fit.extend) ||
        !vec(obj["pivot"], 0.f, 1.f, fit.pivot))
        return {};
    fit.enabled = true;
    return fit;
}
inline bool parse(const uint8_t* p, size_t n, Mesh& out) {
    out = {};
    if (!p || n < 32 || n > maxBytes || u32(p) != 0x46546c67 || u32(p + 4) != 2 || u32(p + 8) != n)
        return false;
    const uint32_t jsonBytes = u32(p + 12);
    if (!jsonBytes || jsonBytes > 131072 || jsonBytes % 4 || jsonBytes > n - 28 ||
        u32(p + 16) != 0x4e4f534a)
        return false;
    const uint8_t* payload = p + 20 + jsonBytes;
    const uint32_t binBytes = u32(payload);
    if (u32(payload + 4) != 0x004e4942 || binBytes % 4 || binBytes != n - jsonBytes - 28)
        return false;
    std::string error;
    const Json root = Json::parse(std::string(reinterpret_cast<const char*>(p) + 20, jsonBytes), error);
    uint32_t declared;
    if (!error.empty() || root["asset"]["version"].string_value() != "2.0" ||
        root["nodes"].array_items().size() != 1 || root["meshes"].array_items().size() != 1 ||
        root["buffers"].array_items().size() != 1 || !root["buffers"][0]["uri"].is_null() ||
        !integer(root["buffers"][0]["byteLength"], binBytes, declared) || binBytes - declared > 3 ||
        !root["images"].is_null() || !root["textures"].is_null() || !root["skins"].is_null() ||
        !root["animations"].is_null() || !root["extensionsRequired"].is_null())
        return false;
    const auto& node = root["nodes"][0];
    if (node["mesh"] != Json(0) || !root["meshes"][0]["weights"].is_null() ||
        !root["meshes"][0]["extensions"].is_null() ||
        (!root["scene"].is_null() && root["scene"] != Json(0)))
        return false;
    if (!root["scenes"].is_null() || !root["scene"].is_null()) {
        const auto& roots = root["scenes"][0]["nodes"];
        if (root["scenes"].array_items().size() != 1 || roots.array_items().size() != 1 ||
            roots[0] != Json(0))
            return false;
    }
    for (const char* x :
         {"scale", "rotation", "matrix", "translation", "skin", "children", "weights", "extensions"})
        if (!node[x].is_null())
            return false;
    const auto& prim = root["meshes"][0]["primitives"].array_items();
    if (prim.empty() || prim.size() > 32)
        return false;
    Mesh ready;
    ready.fit = rigid_fit(root["meshes"][0]["extras"]["ac1Fit"]);
    Data source{root, payload + 8, declared};
    for (const auto& p : prim)
        if (!source.primitive(p, ready))
            return false;
    out = std::move(ready);
    return true;
}
inline bool load(const std::filesystem::path& path, Mesh& out) {
    out = {};
    std::error_code ec;
    if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(path, ec)) || ec)
        return false;
    const auto n = std::filesystem::file_size(path, ec);
    if (ec || n < 32 || n > maxBytes)
        return false;
    std::ifstream in(path, std::ios::binary);
    std::vector<uint8_t> bytes(n);
    if (!in.read(reinterpret_cast<char*>(bytes.data()), n) || in.peek() != std::char_traits<char>::eof())
        return false;
    return parse(bytes.data(), bytes.size(), out);
}
} // namespace glb
} // namespace acmodel
