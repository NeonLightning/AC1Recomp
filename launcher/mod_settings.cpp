#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "mod_settings.hpp"
#include "../psxrecomp/runtime/include/internal_resolution.h"
#include "../psxrecomp/recompiler/lib/toml11/toml.hpp"
#include "../psxrecomp/runtime/include/atomic_file_write.h"
#include <algorithm>
#include <cstdio>

namespace ModSettings {
namespace fs = std::filesystem;

static std::string scalar(const toml::value& v) {
    if (v.is_integer()) return std::to_string(v.as_integer());
    if (v.is_boolean()) return v.as_boolean() ? "true" : "false";
    return toml::get<std::string>(v);
}

static toml::value state(const fs::path& path) {
    if (!fs::exists(path) || fs::file_size(path) == 0) return toml::table{};
    return toml::parse(path.string());
}

static void read_manifest(const fs::path& file, std::vector<ModFeature>& result) {
    const auto doc = toml::parse(file.string());
    for (const auto& entry : doc.at("feature").as_array()) {
        ModFeature f;
        f.directory = file.parent_path();
        f.package_id = scalar(doc.at("id"));
        f.feature_id = scalar(entry.at("id"));
        f.name = toml::find_or<std::string>(entry, "name", scalar(doc.at("name")));
        f.description = toml::find_or<std::string>(entry, "description", "");
        f.enabled = toml::find_or<bool>(entry, "default_enabled", false);
        if (doc.contains("option")) {
            for (const auto& row : doc.at("option").as_array()) {
                if (scalar(row.at("feature")) != f.feature_id) continue;
                ModOption opt;
                opt.id = scalar(row.at("id"));
                opt.label = scalar(row.at("label"));
                opt.description = toml::find_or<std::string>(row, "description", "");
                opt.type = scalar(row.at("type"));
                opt.disabled_by = toml::find_or<std::string>(row, "disabled_by", "");
                opt.minimum = toml::find_or<int>(row, "min", 0);
                opt.maximum = toml::find_or<int>(row, "max", 0);
                opt.initial = opt.value = scalar(row.at("default"));
                if (row.contains("choice")) {
                    for (const auto& c : row.at("choice").as_array())
                        opt.choices.push_back({scalar(c.at("value")), scalar(c.at("label"))});
                }
                f.options.push_back(std::move(opt));
            }
        }
        if (doc.contains("resource")) {
            for (const auto& row : doc.at("resource").as_array()) {
                if (scalar(row.at("feature")) != f.feature_id) continue;
                ModResource resource;
                resource.id = scalar(row.at("id"));
                resource.label = scalar(row.at("label"));
                resource.description = toml::find_or<std::string>(row, "description", "");
                resource.format = scalar(row.at("format"));
                resource.patterns = toml::find_or<std::string>(row, "file_patterns", "");
                f.resources.push_back(std::move(resource));
            }
        }
        result.push_back(std::move(f));
    }
}

static bool matches(const toml::value& row, const ModFeature& f) {
    return scalar(row.at("package_id")) == f.package_id && scalar(row.at("id")) == f.feature_id;
}

std::vector<ModFeature> load(const fs::path& catalog, const fs::path& path) {
    std::vector<ModFeature> features;
    std::error_code ec;
    for (const auto& entry : fs::recursive_directory_iterator(catalog, ec)) {
        if (entry.path().filename() != "manifest.toml" || !entry.is_regular_file(ec)) continue;
        try {
            read_manifest(entry.path(), features);
        } catch (const std::exception& err) {
            std::fprintf(stderr, "Cannot read mod manifest %s: %s\n", entry.path().string().c_str(), err.what());
        }
    }
    std::sort(features.begin(), features.end(),
              [](const ModFeature& a, const ModFeature& b) { return a.name < b.name; });
    try {
        const auto doc = state(path);
        if (doc.contains("feature")) {
            for (const auto& row : doc.at("feature").as_array()) {
                for (auto& f : features) {
                    if (!matches(row, f)) continue;
                    f.enabled = toml::find_or<bool>(row, "enabled", f.enabled);
                    if (row.contains("resources")) {
                        const auto& saved = row.at("resources");
                        for (auto& res : f.resources)
                            if (saved.contains(res.id)) res.path = scalar(saved.at(res.id));
                    }
                    if (row.contains("values")) {
                        for (const auto& [id, value] : row.at("values").as_table())
                            if (auto* opt = f.option(id)) opt->value = scalar(value);
                    }
                }
            }
        }
    } catch (const std::exception& err) {
        std::fprintf(stderr, "Cannot load mod settings: %s\n", err.what());
    }
    // Preserve old IDs in the catalog for compatibility, but never offer a
    // scale beyond the renderer limit. Do not mark older profiles dirty.
    for (auto& f : features) {
        if (f.package_id != "psx.enhancement.internal-resolution") continue;
        auto* opt = f.option("resolution");
        if (!opt) continue;
        auto exceeds_limit = [](const std::string& text) {
            int ir = 0;
            return psx_ir_parse(text.c_str(), &ir) && psx_ir_is_scale(ir) &&
                   PSX_IR_SCALE_BASE - ir > PSX_IR_RENDER_LIMIT;
        };
        if (exceeds_limit(opt->value)) opt->value = k_psx_ir_presets[PSX_IR_RENDER_LIMIT - 1].id;
        auto& choices = opt->choices;
        choices.erase(std::remove_if(choices.begin(), choices.end(),
            [&](const auto& choice) { return exceeds_limit(choice.value); }), choices.end());
    }
    return features;
}

static toml::array& rows(toml::value& doc, const char* key) {
    if (!doc.contains(key)) doc[key] = toml::array{};
    return doc.at(key).as_array();
}

bool save(const fs::path& path, std::vector<ModFeature>& features) {
    if (std::none_of(features.begin(), features.end(), [](const auto& f){ return f.dirty; }))
        return true;
    try {
        // Re-read on save so settings, resources and packages edited elsewhere survive.
        auto doc = state(path);
        doc["format_version"] = 2;
        auto& packages = rows(doc, "package");
        auto& entries = rows(doc, "feature");
        for (const auto& f : features) {
            if (!f.dirty) continue;
            if (std::none_of(packages.begin(), packages.end(), [&](const auto& row) {
                    return scalar(row.at("id")) == f.package_id;
                })) packages.emplace_back(toml::table{{"id", f.package_id}});
            auto it = std::find_if(entries.begin(), entries.end(), [&](const auto& row) {
                return matches(row, f);
            });
            if (it == entries.end()) {
                entries.emplace_back(toml::table{{"package_id", f.package_id}, {"id", f.feature_id}});
                it = entries.end() - 1;
            }
            (*it)["enabled"] = f.enabled;
            for (const auto& res : f.resources) {
                if (!res.dirty) continue;
                if (!res.path.empty()) (*it)["resources"][res.id] = res.path;
                else if (it->contains("resources")) it->at("resources").as_table().erase(res.id);
            }
            for (const auto& opt : f.options) {
                if (opt.dirty) (*it)["values"][opt.id] = opt.value;
            }
        }
        fs::create_directories(path.parent_path());
        if (!psx::atomic_write_file(path, toml::format(doc, 0))) return false;
        for (auto& f : features) {
            f.dirty = false;
            for (auto& res : f.resources) res.dirty = false;
            for (auto& opt : f.options) opt.dirty = false;
        }
        return true;
    } catch (const std::exception& err) {
        std::fprintf(stderr, "Cannot save mod settings: %s\n", err.what());
        return false;
    }
}
}
