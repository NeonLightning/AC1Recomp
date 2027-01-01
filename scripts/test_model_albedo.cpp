// Synthetic rigid mesh and image fixtures. No game, image decoder or GPU is required.
#include "../launcher/model_albedo.hpp"
#include "../launcher/model_glb.hpp"
#include <cassert>
#include <iostream>
#include <limits>

using namespace acmodel;
namespace fs = std::filesystem;

namespace {
using json11::Json;

std::vector<uint8_t> fixture(float u, unsigned count, unsigned stride, unsigned length,
                             unsigned uvType, const Json& fit) {
    using O = Json::object;
    using A = Json::array;
    const float points[][5] = {{0, 0, 0, u, .5f}, {1, 0, 0, .75f, 0}, {1, 1, 1, 0, 1}};
    const float other[][2] = {{1, 1}, {0, 1}, {1, 0}};
    const uint8_t indices[] = {1, 2, 0, 0};
    const A views{
        O{{"buffer", 0}, {"byteLength", 60}, {"byteStride", 20}},
        O{{"buffer", 0}, {"byteLength", int(length)}, {"byteStride", int(stride)}},
        O{{"buffer", 0}, {"byteLength", 24}, {"byteOffset", 60}},
        O{{"buffer", 0}, {"byteLength", 3}, {"byteOffset", 84}}};
    const A attrs{
        O{{"bufferView", 0}, {"type", "VEC3"}, {"count", 3}, {"componentType", 5126}},
        O{{"bufferView", 1}, {"type", "VEC2"}, {"count", int(count)}, {"componentType", int(uvType)},
          {"byteOffset", 12}},
        O{{"bufferView", 2}, {"type", "VEC2"}, {"count", 3}, {"componentType", 5126}},
        O{{"bufferView", 3}, {"type", "SCALAR"}, {"count", 3}, {"componentType", 5121}}};
    const A draws{
        O{{"attributes", O{{"POSITION", 0}, {"TEXCOORD_0", 1}}}, {"indices", 3}},
        O{{"attributes", O{{"POSITION", 0}, {"TEXCOORD_0", 2}}}, {"indices", 3}},
        O{{"attributes", O{{"POSITION", 0}}}, {"indices", 3}}};
    Json root = O{{"asset", O{{"version", "2.0"}}}, {"nodes", A{O{{"mesh", 0}}}},
                  {"meshes", A{O{{"primitives", draws}, {"extras", O{{"ac1Fit", fit}}}}}},
                  {"buffers", A{O{{"byteLength", 88}}}}, {"bufferViews", views}, {"accessors", attrs}};
    auto json = root.dump();
    while (json.size() % 4)
        json += ' ';
    std::vector<uint8_t> data;
    const auto put = [&](const void* p, size_t n) {
        const auto* b = static_cast<const uint8_t*>(p);
        data.insert(data.end(), b, b + n);
    };
    const uint32_t start[] = {0x46546c67, 2, uint32_t(json.size() + 116), uint32_t(json.size()), 0x4e4f534a};
    const uint32_t bin[] = {88, 0x004e4942};
    put(start, sizeof(start));
    put(json.data(), json.size());
    put(bin, sizeof(bin));
    put(points, sizeof(points));
    put(other, sizeof(other));
    put(indices, sizeof(indices));
    return data;
}

void coordinates() {
    using O = Json::object;
    using A = Json::array;
    const Json fit = O{{"pivot", A{1, 1, 1}}, {"scale", A{.5, 1, .5}}, {"extend", A{0, 1, 0}}};
    const auto check = [&](bool valid, float u, unsigned count = 3, unsigned stride = 20,
                           unsigned length = 60, unsigned type = 5126) {
        const auto data = fixture(u, count, stride, length, type, fit);
        Mesh mesh;
        assert(glb::parse(data.data(), data.size(), mesh));
        assert(mesh.positions.size() == 3 && mesh.triangles.size() == 3);
        const auto& first = mesh.triangles[0];
        assert(first.mapped == valid);
        if (valid) {
            assert(first.uv[0].u == .75f && first.uv[0].v == 0 && first.uv[1].v == 1);
            assert(first.uv[2].u == u && first.uv[2].v == .5f);
        }
        assert(mesh.triangles[1].mapped && mesh.triangles[1].uv[2].u == 1);
        assert(!mesh.triangles[2].mapped);
        assert(mesh.fit.enabled);
        Point at{}, span{10, 216, 12};
        mesh.fit.apply(at, span);
        assert(span.x == 5 && span.y == 270 && span.z == 6);
        assert(at.x == 2.5f && at.y == 27 && at.z == -3);
        span.y = 4;
        mesh.fit.apply(at, span);
        assert(span.y == 6); // Absolute extension cannot bypass relative bounds.
    };
    check(true, 0);
    check(true, 1);
    check(false, -.1f);
    check(false, 1.2f);
    check(false, std::numeric_limits<float>::quiet_NaN());
    check(false, std::numeric_limits<float>::infinity());
    check(false, .3f, 2);
    check(false, .3f, 3, 5);
    check(false, .3f, 3, 20, 59);
    check(false, .3f, 3, 20, 60, 5123);
    for (const auto& bad : {O{{"scale", A{1, 0, 1}}}, O{{"pivot", A{.5, .5, .5}}},
                            O{{"scale", A{1, 1, 2}}}, O{{"extend", A{1, 1}}},
                            O{{"scale", A{1, 1, 1}}, {"pivot", A{0, 0, -1}}},
                            O{{"scale", A{1, "1", 1}}}})
        assert(!glb::rigid_fit(bad).enabled);
}
} // namespace

// A byte identifies a synthetic decoder response. The live decoder has separate
// format tests. These checks cover the restrictions on model sidecars.
bool texture_image_probe(const uint8_t* b, size_t n, size_t, TextureImageProbe& probe, std::string&) {
    assert(n == 1);
    probe = {3, 2, TextureImageFormat::Png};
    if (*b == 'J')
        probe.format = TextureImageFormat::Jpeg;
    if (*b == 'W')
        probe.width = 1025;
    if (*b == 'L')
        probe.width = probe.height = 1024;
    return *b != '?';
}
bool texture_image_decode(const uint8_t* b, size_t n, size_t budget, DecodedTextureImage& im,
                          std::string& error) {
    TextureImageProbe probe;
    assert(texture_image_probe(b, n, budget, probe, error));
    assert(probe.width <= 1024 && probe.format == TextureImageFormat::Png);
    im.width = probe.width;
    im.height = probe.height + (*b == 'X');
    im.allocate();
    std::memset(im.rgba.get(), 255, im.byte_size());
    im.rgba[0] = *b;
    if (*b == 'A')
        im.rgba[im.byte_size() - 1] = 254;
    return *b != 'D';
}

int main(int argc, char** argv) {
    if (argc != 2)
        return 2;
    coordinates();
    const fs::path dir = argv[1], mesh = dir / "head.glb", image = dir / "head.albedo.png";
    fs::create_directory(dir);
    AlbedoSet<10> set;
    assert(!set.load(0, mesh));
    fs::create_directory(image);
    assert(!set.load(0, mesh));
    fs::remove(image);
    std::ofstream(dir / "fake.png").put('P');
    std::error_code ec;
    fs::create_symlink(dir / "fake.png", image, ec);
    if (!ec) {
        assert(!set.load(0, mesh));
        fs::remove(image);
    }
    std::ofstream(image, std::ios::binary).close();
    assert(!set.load(0, mesh));
    fs::resize_file(image, 5 * 1024 * 1024 + 1);
    assert(!set.load(0, mesh));
    const auto put = [&](char b) { std::ofstream(image, std::ios::binary).put(b); };
    for (char code : std::string("?JWDXA")) {
        put(code);
        assert(!set.load(0, mesh));
    }
    put('P');
    const auto key = set.load(4, mesh);
    assert(key && !set.load(4, mesh) && !set.load(10, mesh));
    GpuHdTextureImage a{}, b{};
    assert(!set.acquire(0, &a) && !set.acquire(key, nullptr));
    assert(set.acquire(key, &a));
    assert(a.width == 3 && a.height == 2 && a.stride == 12 && a.alpha_mode == 2);
    assert(a.generation == UINT64_MAX && a.cache_key == key);
    set.clear(0, 4);
    assert(set.acquire(key, &b));
    set.release(&b);
    set.clear();
    assert(!set.acquire(key, &b) && a.rgba[0] == 'P');
    put('Q');
    const auto other = set.load(4, mesh);
    assert(other && other != key && !set.acquire(key, &b));
    assert(set.acquire(other, &b) && b.rgba[0] == 'Q' && a.rgba[0] == 'P');
    set.release(&a);
    set.release(&a);
    set.release(&b);
    set.clear();
    put('L');
    for (unsigned i = 0; i < 8; ++i)
        assert(set.load(i, mesh));
    assert(!set.load(8, mesh));
    set.clear(2, 3);
    assert(set.load(8, mesh));
    std::cout << "PASS per-primitive UVs, bounded fit, opaque sidecars, image leases and scene budget\n";
}
