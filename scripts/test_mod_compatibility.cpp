// Run by test_mod_compatibility.py against unmodified published archives.
#include "../launcher/mod_settings.hpp"
#include "mod_plugins.h"
#include "mod_runtime.h"
#include <cassert>
#include <cstring>
#include <fstream>
#include <map>

namespace {
namespace fs = std::filesystem;
void (*activate)(), (*reset)();
PSXRecompV4::ModPackage clock_mod;
std::map<std::string, std::string> values;
}
namespace PSXRecompV4 {
bool mod_register_activation_plugin(const std::string& id, void (*fn)(), bool shared) {
    assert(shared && id == "ac.hud.v1");
    activate = fn;
    return true;
}
bool mod_register_session_reset_plugin(const std::string& id, void (*fn)()) {
    assert(id == "ac.hud.v1");
    reset = fn;
    return true;
}
const ModPackage* mod_runtime_active_owner(std::string& feature) {
    feature = "clock";
    return &clock_mod;
}
}
extern "C" int psx_mod_current_option_value(const char* key, char* out, uint32_t capacity) {
    const auto& value = values.at(key);
    assert(value.size() < capacity);
    std::memcpy(out, value.c_str(), value.size() + 1);
    return 1;
}

int main(int argc, char** argv) {
    assert(argc > 2 && activate && reset);
    const auto root = fs::u8path(argv[1]);
    const auto catalog = root / "mods/installed";
    const auto state = root / "runtime/features/state.toml";
    fs::create_directories(state.parent_path());
    const std::string serial = argv[2];
    std::map<std::string, std::string> expected;
    for (int i = 3; i < argc; ++i) {
        std::string id = argv[i];
        auto separator = id.find('/');
        assert(separator != std::string::npos);
        expected.emplace(id.substr(0, separator), id.substr(separator + 1));
    }
    assert(expected.size() == 11);
    for (int pass = 0; pass < 3; ++pass) {
        auto items = ModSettings::load(catalog, state, serial.c_str());
        assert(items.size() == expected.size());
        auto todo = expected;
        for (auto& f : items) {
            assert(todo.at(f.package_id) == f.feature_id);
            todo.erase(f.package_id);
            assert(f.enabled == (pass != 1));
            if (f.package_id == "ac1.hangar-clock") {
                auto* mode = f.option("mode");
                auto* corner = f.option("corner");
                assert(mode && mode->value == (pass ? "both" : "elapsed"));
                assert(corner && corner->value == (pass ? "top-left" : "bottom-left"));
                if (!pass) {
                    mode->value = "both"; corner->value = "top-left";
                    mode->dirty = corner->dirty = true;
                } else if (pass == 2) {
                    clock_mod.id = f.package_id;
                    clock_mod.root = f.directory;
                    clock_mod.origin = PSXRecompV4::ModPackageOrigin::Installed;
                    for (const auto& option : f.options) {
                        PSXRecompV4::ModOption o;
                        o.id = option.id; o.feature_id = f.feature_id;
                        clock_mod.options.push_back(o);
                        values[o.id] = option.value;
                    }
                    activate();
                    const auto out = root / "hud-0.data";
                    std::ifstream reply(out, std::ios::binary), data(f.directory / "hud.json", std::ios::binary);
                    std::string text{std::istreambuf_iterator<char>(reply), {}};
                    const std::string json{std::istreambuf_iterator<char>(data), {}};
                    assert(!json.empty() && text.find("ac1.hangar-clock\nclock\n") == 0);
                    assert(text.find("\ncorner=top-left\n") != std::string::npos);
                    assert(text.find("\nmode=both\n") != std::string::npos);
                    assert(text.substr(text.find("\n\n") + 2) == json);
                    reply.close();
                    reset();
                    assert(!fs::exists(out));
                }
            }
            f.enabled = !f.enabled;
            f.dirty = true;
        }
        assert(todo.empty());
        if (pass != 2) assert(ModSettings::save(state, items));
    }
}
