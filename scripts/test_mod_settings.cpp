// Run from the repository root with a scratch directory as the only argument.
#include "../launcher/mod_settings.hpp"
#include <cassert>
#include <fstream>
#include <stdexcept>

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const auto path = std::filesystem::path(argv[1]) / "test-mod-state.toml";
    if (std::filesystem::exists(path)) return 2;
    const auto catalog = "psxrecomp/mods/builtin/packages";
    auto mods = ModSettings::load(catalog, path);
    auto get = [&](const std::string& name) -> ModFeature& {
        for (auto& f : mods) if (f.feature_id == name) return f;
        throw std::runtime_error(name);
    };
    auto set = [&](const char* name, const char* key, const char* value) {
        auto& f = get(name);
        auto* opt = f.option(key);
        assert(opt);
        opt->value = value;
        f.enabled = f.dirty = opt->dirty = true;
    };
    assert(get("internal-resolution").option("resolution")->value == "4x");
    int fixed = 0;
    for (const auto& c : get("internal-resolution").option("resolution")->choices) {
        if (!c.value.empty() && c.value.back() == 'x') {
            ++fixed;
            assert(c.value == std::to_string(fixed) + "x");
        }
    }
    assert(fixed == 12);
    set("internal-resolution", "resolution", "12x");
    set("crt-filter", "screen_model", "trinitron");
    set("crt-filter", "scanlines", "on");
    set("crt-filter", "scanline_strength", "65");
    set("post-processing", "shader", "on");
    auto& resource = get("post-processing").resources.at(0);
    resource.path = "Custom shaders/test.slangp";
    resource.dirty = true;
    // Simulate another writer adding unrelated data while the launcher is open.
    std::ofstream(path) << "format_version = 2\n[quick_mods]\nother = \"keep-me\"\n";
    assert(ModSettings::save(path, mods));
    mods = ModSettings::load(catalog, path);
    assert(get("internal-resolution").option("resolution")->value == "12x");
    assert(get("crt-filter").enabled);
    assert(get("crt-filter").option("screen_model")->value == "trinitron");
    assert(get("crt-filter").option("scanline_strength")->value == "65");
    assert(get("post-processing").resources.at(0).path == "Custom shaders/test.slangp");
    auto& shader = get("post-processing").resources.at(0);
    shader.path.clear();
    shader.dirty = get("post-processing").dirty = true;
    assert(ModSettings::save(path, mods));
    mods = ModSettings::load(catalog, path);
    assert(get("post-processing").resources.at(0).path.empty());
    assert(get("post-processing").option("shader")->value == "on");
    assert(get("crt-filter").option("scanlines")->value == "on");
    std::ifstream file(path);
    std::string contents((std::istreambuf_iterator<char>(file)), {});
    assert(contents.find("keep-me") != std::string::npos);
    // A legacy profile should display 12x without overwriting the saved choice.
    file.close();
    contents.replace(contents.find("12x"), 3, "32x");
    std::ofstream(path) << contents;
    mods = ModSettings::load(catalog, path);
    assert(get("internal-resolution").option("resolution")->value == "12x");
    assert(!get("internal-resolution").dirty);
}
