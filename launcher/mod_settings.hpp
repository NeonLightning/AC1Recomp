#pragma once
#include <climits>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

struct ModChoice {
    std::string value, label;
};
struct ModOption {
    std::string id, label, description, type, disabled_by;
    std::string value, initial;
    int64_t minimum = 0, maximum = 0, step = 1, display_divisor = 1;
    bool allow_wheel = false;
    bool accepts(const std::string& candidate) const;
    std::string display_number() const;
    std::vector<ModChoice> choices;
    bool stale = false;
    bool dirty = false;
};
struct ModResource {
    std::string id, label, description, format, patterns, path, shared_source;
    bool hidden = false;
    bool dirty = false;
};
struct ModFeature {
    std::filesystem::path directory;
    std::string package_id, feature_id, name, description;
    bool enabled = false;
    bool hidden = false;
    bool dirty = false;
    std::vector<ModOption> options;
    std::vector<ModResource> resources;
    std::string package_name;
    // One-based, top-first positions for installed packages. Built-ins stay at zero.
    std::size_t position = 0, saved_position = 0;
    bool order_changed() const { return position != saved_position; }
    bool needs_reset() const {
        if (enabled) for (const auto& opt : options) if (opt.stale) return true;
        return false;
    }
    ModOption* option(const std::string& id) {
        for (auto& opt : options) if (opt.id == id) return &opt;
        return nullptr;
    }
};

namespace ModSettings {
// Move all the package's visible features together, without changing enablement.
bool move_package(std::vector<ModFeature>& features, const std::string& package_id, int direction);
// A title ID selects installed packages for the RecompLauncher editor.
// The default loads the built-in feature catalog for the standalone UI.
std::vector<ModFeature> load(const std::filesystem::path& catalog, const std::filesystem::path& path,
                             const char* game_id = nullptr);
void set_resource(std::vector<ModFeature>& features, ModFeature& owner, ModResource& resource,
                  const std::string& path);
bool save(const std::filesystem::path& path, std::vector<ModFeature>& features);
}

namespace MasterRoster {
std::vector<std::string> read(const std::filesystem::path& path);
bool update(const std::filesystem::path& path, const std::vector<std::string>& edits);
}
