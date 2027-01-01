// Run from the repository root with a scratch directory as the only argument.
#include "../launcher/mod_settings.hpp"
#include "../psxrecomp/recompiler/lib/toml11/toml.hpp"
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
    // Installed packages share one position across all their switches.
    const auto order = path.parent_path() / "order.toml";
    assert(!fs::exists(order));
    const auto sibling = graded + R"(
[[feature]]
id = "timer"
name = "Timer"
)";
    std::ofstream(store / "manifest.toml") << sibling;
    auto install = [&](const char* id, const char* label, const char* feature, const char* name) {
        const auto folder = local / label;
        fs::create_directory(folder);
        auto text = replace_value(clock, "example.hud", id);
        text = replace_value(text, "HUD", label);
        text = replace_value(text, "clock", feature);
        std::ofstream(folder / "manifest.toml") << replace_value(text, "Clock", name);
    };
    install("example.z", "Another", "extra", "Extra");
    install("example.alpha", "Utility", "sample", "Zulu");
    auto reopen = [&] { mods = ModSettings::load(local, order, "SCUS-94182"); };
    auto move = [&](const char* feature, int direction) {
        return ModSettings::move_package(mods, get(feature).package_id, direction);
    };
    auto document = [&] { return toml::parse(order.string()); };
    using Order = std::vector<std::string>;
    auto stored = [&] { return toml::find<Order>(document(), "mod_order"); };
    reopen();
    // Alphabetical IDs, not display names. Disabled features retain their place.
    assert(mods.size() == 4 && mods[0].package_id == "example.alpha");
    assert(mods[1].feature_id == "clock" && mods[2].feature_id == "timer" && mods[3].package_id == "example.z");
    assert(get("clock").package_name == "HUD" && get("extra").package_name == "Another");
    assert(get("timer").position == 2 && !get("timer").enabled && get("extra").position == 3);
    assert(!move("extra", 1) && !move("sample", -1) && !move("clock", 0));
    assert(!ModSettings::move_package(mods, "missing", -1));
    assert(move("timer", -1) && get("clock").position == 1 && get("timer").position == 1);
    assert(!get("timer").dirty && get("timer").order_changed() && !get("extra").order_changed());
    reopen(); // Cancel / Escape discard the editor's draft.
    assert(get("timer").position == 2 && !fs::exists(order));
    assert(move("timer", 1) && move("clock", -1));
    assert(ModSettings::save(order, mods) && !fs::exists(order));
    assert(move("clock", 1) && ModSettings::save(order, mods));
    assert((stored() == Order{"example.alpha", "example.z", "example.hud"}));
    assert(!document().contains("feature") && !document().contains("package"));
    assert(!get("clock").order_changed() && !get("timer").order_changed());
    reopen();
    assert(get("timer").position == 3 && get("clock").position == 3);

    // Preserve dormant slots, pins, legacy settings and concurrent edits.
    const std::string legacy = R"(format_version = 1
mod_order = ["example.hud", "removed.mod", "another.game", "example.alpha"]
[quick_mods]
show = true
[[package]]
id = "example.hud"
version = "1.0.0"
enabled = true
[package.values]
number = 7
[[package]]
id = "removed.mod"
version = "5.3.2"
custom = ["keep", "this"]
)";
    std::ofstream(order) << legacy;
    reopen();
    assert(mods.size() == 3 && get("clock").directory == older);
    assert(get("clock").position == 1 && get("extra").position == 3);
    assert(move("clock", 1));
    std::ofstream(order) << replace_value(legacy, "mod_order = [", "mod_order = [\"external.mod\", ")
                         << "[sources]\nart = 'kept.png'\n";
    auto expected = document();
    expected["format_version"] = 2;
    expected["mod_order"] = Order{"external.mod", "example.alpha", "removed.mod", "another.game",
                                  "example.hud", "example.z"};
    assert(ModSettings::save(order, mods) && document() == expected);
    reopen();
    assert(get("clock").position == 2 && get("clock").directory == older);

    // A quick checkbox from an earlier snapshot is a feature-only save.
    auto quick = std::vector<ModFeature>{get("clock")};
    assert(move("clock", 1) && ModSettings::save(order, mods));
    const auto moved = stored();
    quick[0].enabled = false;
    quick[0].dirty = true;
    assert(ModSettings::save(order, quick) && stored() == moved);
    reopen();
    assert(!get("clock").enabled && get("clock").position == 3);
    assert(document().at("package").at(1) == expected.at("package").at(1));

    // Ignore bad IDs and repeats. Do not rewrite the list on a feature edit.
    std::ofstream(order) << R"(format_version = 2
mod_order = ["example.z", "Bad ID", "example.z", "absent.id"]
)";
    reopen();
    assert(get("extra").position == 1 && get("sample").position == 2 && get("timer").position == 3);
    const auto raw_order = stored();
    get("extra").enabled = false;
    get("extra").dirty = true;
    assert(ModSettings::save(order, mods) && stored() == raw_order);

    // Atomic option + order save. Movement alone cannot reset a stale choice.
    const auto untouched = document();
    assert(move("timer", -1));
    set("clock", "level", "2");
    assert(!ModSettings::save(order, mods) && document() == untouched);
    assert(get("timer").order_changed());
    set("clock", "level", "3");
    assert(ModSettings::save(order, mods));
    assert((stored() == Order{"example.z", "absent.id", "example.hud", "example.alpha"}));
    std::ofstream(store / "manifest.toml") << replace_value(sibling, "max = 10", "max = 1");
    reopen();
    const auto frozen = document().at("feature");
    assert(get("clock").needs_reset() && !get("extra").enabled);
    assert(move("extra", 1) && ModSettings::save(order, mods));
    assert(get("clock").needs_reset() && document().at("feature") == frozen);
    reopen();
    get("clock").dirty = true;
    assert(move("timer", 1) && ModSettings::save(order, mods));
    reopen();
    assert(!get("clock").needs_reset() && get("clock").option("level")->value == "-3");

    fs::rename(local, path.parent_path() / "uninstalled");
    assert(ModSettings::load(local, path, "SCUS-94182").empty());
    mods = ModSettings::load(catalog, path);
    assert(get("crt-filter").enabled);
}
