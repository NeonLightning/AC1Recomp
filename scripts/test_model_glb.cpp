#include "../launcher/model_glb.hpp"
#include "../launcher/model_parts.hpp"
#include <iostream>
#include <set>
using namespace acmodel;

int main(int argc, char** argv) {
    Mesh mesh;
    if (argc >= 2 && std::string(argv[1]) == "--examples") {
        std::set<std::string> missing(filenames.begin(), filenames.end());
        size_t triangles = 0;
        for (int i = 2; i < argc; ++i) {
            std::filesystem::path path(argv[i]);
            if (!missing.erase(path.filename().string()) || !glb::load(path, mesh)) {
                std::cerr << "Unexpected or malformed sample " << path << '\n';
                return 10;
            }
            triangles += mesh.triangles.size();
        }
        if (!missing.empty())
            return 11;
        std::cout << "Loaded " << pieces << " meshes (" << triangles << " triangles)\n";
        return 0;
    }
    if (argc != 2 || !glb::load(argv[1], mesh))
        return 1;
    std::set<uint32_t> tones;
    std::set<std::array<float, 3>> points;
    for (auto p : mesh.positions)
        points.insert({p.x, p.y, p.z});
    for (const auto& t : mesh.triangles) {
        if (std::max({t.a, t.b, t.c}) >= mesh.positions.size())
            return 2;
        tones.insert(t.rgb);
    }
    if (tones.size() != 5 || points.size() != 102 || mesh.triangles.size() != 200)
        return 3;
    std::cout << "PASS Solstice 102 unique points, 200 triangles, 5 solid colors\n";
    std::ifstream file(argv[1], std::ios::binary);
    const std::string good((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    auto rejected = [&](const std::string& bytes) {
        return !glb::parse((const uint8_t*)bytes.data(), bytes.size(), mesh) && mesh.positions.empty() &&
               mesh.triangles.empty();
    };
    for (size_t i = 0; i < good.size(); ++i)
        if (!rejected(good.substr(0, i)))
            return 4;
    auto bad = good;
    for (int pos : {0, 4, 8, 12, 16, 20}) {
        bad = good;
        bad[pos] = '\0';
        if (!rejected(bad))
            return 5;
    }
    const uint32_t base = glb::u32((const uint8_t*)good.data() + 12) + 28;
    bad = good;
    for (unsigned i = 0; i < 4; ++i)
        bad[base + i] = char(0xff);
    if (!rejected(bad))
        return 6;
    bad = good;
    bad[base + 102 * 12] = bad[base + 102 * 12 + 1] = char(255);
    if (!rejected(bad))
        return 7;
    for (const auto& [before, after] :
         std::vector<std::pair<std::string, std::string>>{{"POSITION", "NORMAL  "},
                                                          {"5126", "5125"},
                                                          {"SCALAR", "VEC4  "},
                                                          {"\"count\":102", "\"count\":999"},
                                                          {"\"mode\":4", "\"mode\":1"},
                                                          {"\"mesh\":0", "\"mesh\":1"},
                                                          {"\"version\":\"2.0\"", "\"version\":\"1.0\""}}) {
        bad = good;
        auto at = bad.find(before);
        if (at == std::string::npos || before.size() != after.size()) {
            std::cerr << "bad test " << before << '\n';
            return 8;
        }
        bad.replace(at, before.size(), after);
        if (!rejected(bad)) {
            std::cerr << "accepted " << after << '\n';
            return 9;
        }
    }
    std::cout << "PASS malformed GLB header, truncation, type, count, scene, mode, bounds, NaN, indices\n";
    return 0;
}
