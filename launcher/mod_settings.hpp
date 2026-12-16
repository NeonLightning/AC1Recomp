#pragma once
#include <filesystem>
#include <string>
#include <vector>

struct ModChoice {
    std::string value, label;
};
struct ModOption {
    std::string id, label, description, type, disabled_by;
    std::string value, initial;
    int minimum = 0, maximum = 0;
    std::vector<ModChoice> choices;
    bool dirty = false;
};
struct ModResource {
    std::string id, label, description, format, patterns, path;
    bool dirty = false;
};
struct ModFeature {
    std::filesystem::path directory;
    std::string package_id, feature_id, name, description;
    bool enabled = false;
    bool dirty = false;
    std::vector<ModOption> options;
    std::vector<ModResource> resources;
    ModOption* option(const std::string& id) {
        for (auto& opt : options) if (opt.id == id) return &opt;
        return nullptr;
    }
};

namespace ModSettings {
std::vector<ModFeature> load(const std::filesystem::path& catalog, const std::filesystem::path& path);
bool save(const std::filesystem::path& path, std::vector<ModFeature>& features);
}
