// Run from the repository root with a scratch directory as the only argument.
#include "../launcher/mod_settings.hpp"
#include <cassert>
#include <fstream>
#include <stdexcept>

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const auto path = std::filesystem::path(argv[1]) / "test-mod-state.toml";
    if (std::filesystem::exists(path)) return 2;
    const auto catalog = "psxrecomp/runtime/features/builtin/packages";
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

    // A folder-store download can have any host-chosen name. Nested samples
    // and attempts to take a built-in ID must stay out of the local menu.
    namespace fs = std::filesystem;
    const fs::path local = path.parent_path() / "installed";
    const fs::path store = local / "Name assigned by the store";
    const fs::path builtins = path.parent_path() / "bundled";
    if (!fs::create_directory(local) || !fs::create_directory(builtins)) return 2;
    fs::create_directories(store / "examples");
    fs::create_directories(builtins / "psx.enhancement.pgxp");
    fs::create_directories(local / "Override");
    const std::string clock = R"(format_version = 5
id = "example.hud"
version = "1.0.0"
name = "HUD"
[[target]]
game_id = "SCUS-94182"
[[feature]]
id = "clock"
name = "Clock"
default_enabled = true
)";
    std::ofstream(store / "manifest.toml") << clock;
    const auto pgxp = fs::path(catalog) / "psx.enhancement.pgxp/1.0.0/manifest.toml";
    fs::copy_file(pgxp, local / "Override/manifest.toml");
    fs::copy_file(pgxp, store / "examples/manifest.toml");
    mods = ModSettings::load(local, path, "SCUS-94182");
    assert(mods.size() == 1 && get("clock").enabled);
    assert(ModSettings::load(local, path, "SLUS-00670").empty());
    const auto older = local / "example.hud/1.0.0";
    fs::create_directories(older);
    std::ofstream(older / "manifest.toml") << clock;
    auto upgraded = clock;
    upgraded.replace(upgraded.find("1.0.0"), 5, "1.10.0");
    std::ofstream(store / "manifest.toml") << upgraded;
    mods = ModSettings::load(local, path, "SCUS-94182");
    assert(mods.size() == 1 && get("clock").directory == store);
    get("clock").enabled = false;
    get("clock").dirty = true;
    assert(ModSettings::save(path, mods));
    mods = ModSettings::load(local, path, "SCUS-94182");
    assert(!get("clock").enabled);
    // An invalid store download cannot replace a working version or write
    // identifiers which would invalidate the whole profile on next launch.
    auto replace_value = [](std::string s, const char* from, const char* to) {
        const auto at = s.find(from);
        assert(at != std::string::npos);
        return s.replace(at, std::string(from).size(), to);
    };
    auto graded = replace_value(upgraded, "format_version = 5", "format_version = 13");
    graded += R"(
[[option]]
feature = "clock"
id = "level"
label = "Level"
type = "integer"
min = -5
max = 10
step = 2
default = -3
slider = true
display_divisor = 10
disabled_by = "lock"
[[option]]
feature = "clock"
id = "lock"
label = "Lock"
type = "boolean"
[[option]]
feature = "clock"
id = "ratio"
label = "Ratio"
type = "decimal"
min = 0
max = 2
default = "1.0"
[[option]]
feature = "clock"
id = "toggle"
label = "Toggle"
type = "binding"
default = "key:44"
[[resource]]
feature = "clock"
id = "art"
label = "Art"
shared_source = "user-art"
input_only = true
[[resource]]
feature = "clock"
id = "backup"
label = "Backup"
shared_source = "user-art"
input_only = true
[[resource]]
feature = "clock"
id = "folder"
label = "Export"
format = "folder"
)";
    const auto load_local = [&](const std::string& data) {
        std::ofstream(store / "manifest.toml") << data;
        mods = ModSettings::load(local, path, "SCUS-94182");
        assert(mods.size() == 1);
    };
    for (const auto& bad : {
             replace_value(graded, "name = \"HUD\"", ""),
             replace_value(graded, "id = \"clock\"", "id = \"Bad ID\""),
             replace_value(graded, "id = \"level\"", "id = \"Bad ID\""),
             replace_value(graded, "id = \"lock\"", "id = \"ratio\""),
             replace_value(graded, "id = \"art\"", "id = \"Bad ID\""),
             replace_value(graded, "id = \"backup\"", "id = \"art\""),
             replace_value(graded, "step = 2", "step = 0"),
             replace_value(graded, "default = -3", "default = -2"),
             replace_value(graded, "display_divisor = 10", "display_divisor = 25"),
             replace_value(graded, "disabled_by = \"lock\"", "disabled_by = \"ratio\""),
             replace_value(graded, "feature = \"clock\"", "feature = \"other\""),
             replace_value(graded, "shared_source = \"user-art\"", "shared_source = \"Bad ID\""),
             graded + "\n[[feature]]\nid = \"clock\"\nname = \"Duplicate\"\n"}) {
        load_local(bad);
        assert(get("clock").directory == older);
    }
#if !defined(PSX_MOD_DEVELOPER_CHANNEL) || !PSX_MOD_DEVELOPER_CHANNEL
    load_local("channel = \"developer\"\n" + graded);
    assert(get("clock").directory == older);
#endif
    std::ofstream(store / "manifest.toml") << replace_value(
        graded, "[[feature]]", "[[feature]]\nhidden = true");
    assert(ModSettings::load(local, path, "SCUS-94182").empty());
    load_local("channel = \"developer\"\n" + replace_value(
        graded, "[[feature]]", "[[feature]]\nchannel = \"stable\""));
    assert(get("clock").directory == store);
    auto* opt = get("clock").option("level");
    assert(opt && opt->accepts("-5") && opt->accepts("9") && !opt->accepts("10"));
    assert(!opt->accepts("03") && !opt->accepts("-4") && opt->display_number() == "-0.3");
    assert(get("clock").option("lock")->value == "false");
    assert(get("clock").option("ratio")->accepts("1.5"));
    assert(!get("clock").option("ratio")->accepts("default"));
    assert(!get("clock").option("ratio")->accepts("1.3bad"));
    assert(get("clock").option("toggle")->accepts("key:22,mouse:2"));
    assert(!get("clock").option("toggle")->accepts("wheel:up"));
    ModOption extreme = *opt;
    extreme.minimum = INT64_MIN;
    extreme.maximum = INT64_MAX;
    assert(extreme.accepts("-9223372036854775808") && extreme.accepts("9223372036854775806"));
    assert(!extreme.accepts("9223372036854775807") && !extreme.accepts("9223372036854775808"));
    auto snapshot = [&] {
        std::ifstream in(path);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    const auto before = snapshot();
    set("clock", "level", "2");
    assert(!ModSettings::save(path, mods) && snapshot() == before);
    set("clock", "level", "3");
    get("clock").feature_id = "Bad ID";
    assert(!ModSettings::save(path, mods) && snapshot() == before);
    mods.front().feature_id = "clock";
    const auto edit_art = [&](const std::string& file) {
        auto& f = get("clock");
        assert(f.resources.at(0).format == "file" && f.resources.at(2).format == "folder");
        ModSettings::set_resource(mods, f, f.resources.at(0), file);
        assert(f.resources.at(1).path == file);
        assert(ModSettings::save(path, mods));
        load_local(graded);
        assert(get("clock").resources.at(1).path == file && get("clock").option("level")->value == "3");
    };
    // A hidden provider can own the only legacy path.
    const auto old_path = path.parent_path() / "shared-state.toml";
    std::ofstream(old_path) << R"(format_version = 2
[[feature]]
package_id = "example.hud"
id = "clock"
enabled = true
[feature.resources]
art = "Legacy.png"
)";
    auto hidden_art = replace_value(graded, "label = \"Art\"", "label = \"Art\"\nhidden = true");
    std::ofstream(store / "manifest.toml") << hidden_art;
    auto shared = ModSettings::load(local, old_path, "SCUS-94182");
    assert(shared.size() == 1 && shared[0].resources.size() == 2);
    assert(shared[0].resources.at(0).path == "Legacy.png");
    ModSettings::set_resource(shared, shared[0], shared[0].resources.at(0), {});
    assert(ModSettings::save(old_path, shared));
    assert(ModSettings::load(local, old_path, "SCUS-94182").at(0).resources.at(0).path.empty());
    std::ofstream(store / "manifest.toml") << graded;
    edit_art("First.png");
    edit_art("");
    // Consent is required to replace a saved choice invalidated by an upgrade.
    const auto migrated = replace_value(graded, "max = 10", "max = 1");
    const auto old_settings = snapshot();
    load_local(migrated);
    assert(get("clock").needs_reset() && get("clock").option("level")->value == "-3");
    assert(snapshot() == old_settings);
    get("clock").enabled = false;
    assert(ModSettings::save(path, mods) && snapshot() == old_settings);
    get("clock").enabled = true;
    assert(ModSettings::save(path, mods));
    load_local(migrated);
    assert(!get("clock").needs_reset() && get("clock").option("level")->value == "-3");
    assert(snapshot().find("keep-me") != std::string::npos);
    fs::rename(local, path.parent_path() / "uninstalled");
    assert(ModSettings::load(local, path, "SCUS-94182").empty());
    mods = ModSettings::load(catalog, path);
    assert(get("crt-filter").enabled);
}
