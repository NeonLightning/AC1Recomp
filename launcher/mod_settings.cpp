#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "mod_settings.hpp"
#include "../psxrecomp/runtime/include/mod_semver.hpp"
#include "../psxrecomp/runtime/include/mod_input_binding.h"
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <map>
#include <set>
#include "../psxrecomp/runtime/include/internal_resolution.h"
#include "../psxrecomp/recompiler/lib/toml11/toml.hpp"
#include "../psxrecomp/runtime/include/atomic_file_write.h"
#include <algorithm>
#include <cstdio>


#include <fstream>
#include <sstream>
#include <limits>
#include <stdexcept>

namespace MasterRoster {
namespace fs = std::filesystem;
namespace {
struct Span { size_t first, count; };

std::string source(const fs::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    file.exceptions(std::ios::failbit | std::ios::badbit);
    const auto size = file.tellg();
    if (size <= 0) throw std::runtime_error("empty game config");
    std::string bytes(static_cast<size_t>(size), '\0');
    file.seekg(0);
    file.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return bytes;
}

Span span(const toml::value& value, const std::string& bytes) {
    const auto loc = value.location();
    size_t i = 0;
    for (size_t line = 1; line < loc.line(); ++line) {
        i = bytes.find('\n', i);
        if (i == std::string::npos) throw std::runtime_error("invalid source line");
        ++i;
    }
    if (!loc.line() || !loc.column() || loc.column() - 1 > bytes.size() - i)
        throw std::runtime_error("invalid source column");
    i += loc.column() - 1;
    if (loc.region() < 2 || loc.region() > bytes.size() - i)
        throw std::runtime_error("invalid source region");
    return {i, loc.region()};
}

struct Pair {
    std::vector<std::string> paths;
    std::vector<Span> spans;
};

bool plain_path(const std::string& value) {
    // An empty edit is valid for a currently unassigned disc.
    return value.find_first_of("\n\r\0", 0, 3) == std::string::npos;
}

Pair parse(const std::string& bytes) {
    std::istringstream input(bytes);
    const auto doc = toml::parse(input, "game.toml");
    const auto& game = doc.at("game");
    Pair result;
    size_t cursor = 0;
    auto add = [&](const toml::value& row, size_t end) {
        const auto value = toml::get<std::string>(row);
        const Span at = span(row,bytes);
        const auto raw = bytes.substr(at.first,at.count);
        if (at.first < cursor || at.first + at.count > end ||
            (raw.front() != '"' && raw.front() != '\'') || raw.front() != raw.back() ||
            raw.compare(0,3,std::string(3,raw.front())) == 0 ||
            raw.find_first_of("\n\r") != std::string::npos || !plain_path(value))
            throw std::runtime_error("unsupported disc path syntax");
        cursor = at.first + at.count;
        result.paths.push_back(value);
        result.spans.push_back(at);
    };
    // Match config_loader.cpp. An explicit array wins over the legacy scalar.
    if (!game.contains("discs")) {
        add(game.at("disc"), bytes.size());
        return result;
    }
    const auto& array = game.at("discs");
    const auto& rows = array.as_array();
    if (rows.empty() || rows.size() > 2) throw std::runtime_error("unexpected Master disc count");
    const Span list = span(array,bytes);
    const size_t end = list.first + list.count - 1;
    if (bytes[list.first] != '[' || bytes[end] != ']')
        throw std::runtime_error("array range mismatch");
    cursor = list.first + 1;
    for (const auto& row : rows) add(row,end);
    return result;
}
} // namespace

std::vector<std::string> read(const fs::path& path) {
    try { return parse(source(path)).paths; }
    catch (const std::exception&) { return {}; }
}

bool update(const fs::path& path, const std::vector<std::string>& edits) {
    try {
        if (edits.size() != 2) return false;
        const auto file = fs::canonical(path);
        const auto before = source(file);
        const auto list = parse(before);
        if (list.paths.size() != edits.size()) return false;
        std::string after = before;
        for (size_t i = edits.size(); i-- > 0;) {
            if (edits[i] == list.paths[i]) continue;
            if (!plain_path(edits[i])) return false;
            const auto at = list.spans[i];
            after.replace(at.first, at.count, toml::format(toml::value(edits[i]),
                (std::numeric_limits<size_t>::max)()));
        }
        if (after == before) return true;
        if (parse(after).paths != edits || fs::canonical(path) != file || source(file) != before)
            return false;
        return psx::atomic_write_file(file, after);
    } catch (const std::exception&) { return false; }
}
} // namespace MasterRoster

// Accept the same values as the runtime before a mod can affect shared settings.
bool ModOption::accepts(const std::string& candidate) const {
    if (type == "boolean") return candidate == "true" || candidate == "false";
    if (type == "choice")
        return std::any_of(choices.begin(), choices.end(),
            [&](const auto& c) { return c.value == candidate; });
    if (type == "binding") {
        PSXModInputBindings keys;
        if (candidate.find('\0') != std::string::npos ||
            !psx_mod_parse_input_bindings(candidate.c_str(), &keys)) return false;
        for (int i = 0; i < keys.count; ++i)
            if (!allow_wheel && keys.input[i].kind == PSX_MOD_BIND_WHEEL) return false;
        return true;
    }
    if (minimum > maximum || candidate.empty()) return false;
    if (type == "decimal") {
        if (candidate == "default") return initial == "default";
        if (candidate.size() > 32 || candidate[0] < '0' || candidate[0] > '9') return false;
        char* end = nullptr;
        const double n = std::strtod(candidate.c_str(), &end);
        return end == candidate.data() + candidate.size() && std::isfinite(n) &&
               n >= minimum && n <= maximum;
    }
    if (type != "integer" || step <= 0) return false;
    int64_t n = 0;
    const auto parsed = std::from_chars(candidate.data(), candidate.data() + candidate.size(), n);
    return parsed.ec == std::errc() && std::to_string(n) == candidate &&
           n >= minimum && n <= maximum &&
           (uint64_t(n) - uint64_t(minimum)) % uint64_t(step) == 0;
}

// Display fixed-point sliders without altering the integer stored in the mod.
std::string ModOption::display_number() const {
    if (display_divisor <= 1) return value;
    const size_t digits = std::to_string(display_divisor).size() - 1;
    const size_t sign = value.front() == '-' ? 1 : 0;
    auto text = value;
    if (text.size() <= sign + digits) text.insert(sign, sign + digits + 1 - text.size(), '0');
    text.insert(text.size() - digits, 1, '.');
    return text;
}

namespace ModSettings {
namespace Versions = PSXRecompV4::ModVersions;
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

static std::string channel(const toml::value& table, const std::string& fallback) {
    const auto value = toml::find_or<std::string>(table, "channel", fallback);
    if (value != "stable" && value != "experimental" && value != "developer")
        throw std::runtime_error("unknown release channel");
    return value;
}

static ModOption read_option(const toml::value& row, int format) {
    ModOption opt;
    opt.id = toml::find<std::string>(row, "id");
    opt.label = toml::find<std::string>(row, "label");
    opt.description = toml::find_or<std::string>(row, "description", "");
    opt.type = toml::find<std::string>(row, "type");
    opt.disabled_by = toml::find_or<std::string>(row, "disabled_by", "");
    opt.allow_wheel = toml::find_or<bool>(row, "allow_wheel", false);
    const bool slider = toml::find_or<bool>(row, "slider", false);
    if ((slider && opt.type != "integer") || (opt.allow_wheel && opt.type != "binding") ||
        ((slider || opt.type == "binding") && format < 12))
        throw std::runtime_error("invalid slider or binding");
    if (row.contains("display_divisor")) {
        int64_t divisor = opt.display_divisor = toml::find<int64_t>(row, "display_divisor");
        if (!slider || format < 13 || divisor < 1 || divisor > 1000000)
            throw std::runtime_error("invalid slider scale");
        while (divisor % 10 == 0) divisor /= 10;
        if (divisor != 1) throw std::runtime_error("slider scale must be a power of ten");
    }
    if (opt.type == "integer" || opt.type == "decimal") {
        opt.minimum = toml::find<int64_t>(row, "min");
        opt.maximum = toml::find<int64_t>(row, "max");
    }
    if (opt.type == "choice") {
        for (const auto& c : row.at("choice").as_array())
            opt.choices.push_back({toml::find<std::string>(c, "value"), toml::find<std::string>(c, "label")});
    }
    if (opt.type == "integer") {
        opt.step = toml::find_or<int64_t>(row, "step", 1);
        opt.initial = std::to_string(toml::find<int64_t>(row, "default"));
    } else if (opt.type == "boolean") {
        opt.initial = toml::find_or<std::string>(row, "default", "false");
    } else {
        opt.initial = toml::find<std::string>(row, "default");
    }
    opt.value = opt.initial;
    if (!Versions::valid_id(opt.id) || !opt.accepts(opt.initial))
        throw std::runtime_error("invalid option id or default");
    return opt;
}

// Parse a candidate as a unit. It must be safe to store in the same settings
// file used by all games before it can displace another installed version.
static std::vector<ModFeature> read_manifest(const fs::path& file, const toml::value& doc,
                                            bool installed) {
    const auto format = toml::find<int>(doc, "format_version");
    const auto package_name = toml::find<std::string>(doc, "name");
    if (package_name.empty()) throw std::runtime_error("empty package name");
    const auto channel_name = channel(doc, "stable");
    std::vector<ModFeature> result;
    std::set<std::string> ids;
    if (format < 1 || format > 13) throw std::runtime_error("unsupported format_version");
    for (const auto& entry : doc.at("feature").as_array()) {
        ModFeature f;
        f.directory = file.parent_path();
        f.package_name = package_name;
        f.package_id = toml::find<std::string>(doc, "id");
        f.feature_id = toml::find<std::string>(entry, "id");
        f.name = toml::find<std::string>(entry, "name");
        f.description = toml::find_or<std::string>(entry, "description", "");
        f.enabled = toml::find_or<bool>(entry, "default_enabled", false);
        if (f.name.empty() || !Versions::valid_id(f.feature_id) || !ids.insert(f.feature_id).second)
            throw std::runtime_error("empty name, invalid or duplicate feature id");
        if (entry.contains("channel") && format < 6)
            throw std::runtime_error("per-feature channel requires format 6");
        const auto release = channel(entry, channel_name);
        if (doc.contains("option")) {
            for (const auto& row : doc.at("option").as_array()) {
                if (toml::find<std::string>(row, "feature") != f.feature_id) continue;
                auto opt = read_option(row, format);
                if (f.option(opt.id)) throw std::runtime_error("duplicate option id");
                f.options.push_back(std::move(opt));
            }
            for (const auto& opt : f.options) {
                if (opt.disabled_by.empty()) continue;
                const auto* blocker = f.option(opt.disabled_by);
                if (!blocker || blocker == &opt || blocker->type != "boolean")
                    throw std::runtime_error("invalid option disabled_by");
            }
        }
        if (doc.contains("resource")) {
            std::set<std::string> resource_ids;
            for (const auto& row : doc.at("resource").as_array()) {
                if (toml::find<std::string>(row, "feature") != f.feature_id) continue;
                ModResource res;
                res.id = toml::find<std::string>(row, "id");
                res.label = toml::find<std::string>(row, "label");
                res.description = toml::find_or<std::string>(row, "description", "");
                res.format = toml::find_or<std::string>(row, "format", "file");
                res.patterns = toml::find_or<std::string>(row, "file_patterns", "");
                res.shared_source = toml::find_or<std::string>(row, "shared_source", "");
                if (format < 5 || res.label.empty() || !Versions::valid_id(res.id) ||
                    !resource_ids.insert(res.id).second)
                    throw std::runtime_error("invalid or duplicate resource");
                if (res.format != "file" && res.format != "folder" && res.format != "directory" &&
                    res.format != "psx-disc" && res.format != "psx-mode2" && res.format != "n64-rom")
                    throw std::runtime_error("invalid resource format");
                if (!res.shared_source.empty() && (format < 9 || !Versions::valid_id(res.shared_source) ||
                    !toml::find_or<bool>(row, "input_only", false)))
                    throw std::runtime_error("invalid shared resource");
                res.hidden = installed && toml::find_or<bool>(row, "hidden", false);
                f.resources.push_back(std::move(res));
            }
        }
        // Hidden features still participate in version selection. Only a
        // completely stripped developer release can yield to an older version.
        f.hidden = installed && toml::find_or<bool>(entry, "hidden", false);
#if !defined(PSX_MOD_DEVELOPER_CHANNEL) || !PSX_MOD_DEVELOPER_CHANNEL
        if (release == "developer") continue;
#endif
        result.push_back(std::move(f));
    }
    for (const auto* key : {"option", "resource"}) {
        if (!doc.contains(key)) continue;
        for (const auto& row : doc.at(key).as_array())
            if (!ids.count(toml::find<std::string>(row, "feature")))
                throw std::runtime_error("option or resource references unknown feature");
    }
    return result;
}

static bool matches(const toml::value& row, const ModFeature& f) {
    return scalar(row.at("package_id")) == f.package_id && scalar(row.at("id")) == f.feature_id;
}

// Match the runtime's pinned version, or select the newest release per id.
struct Manifest {
    std::string version;
    std::vector<ModFeature> features;
};
static std::map<std::string, Manifest> manifests(const fs::path& catalog, const toml::value& doc,
                                                 const fs::path& builtins, const char* game_id) {
    std::map<std::string, std::string> pins;
    if (doc.contains("package")) {
        for (const auto& pkg : doc.at("package").as_array())
            pins[scalar(pkg.at("id"))] = toml::find_or<std::string>(pkg, "version", "");
    }
    std::map<std::string, Manifest> chosen;
    std::error_code ec;
    const auto files = Versions::manifests(catalog, !builtins.empty(), ec);
    if (ec) throw fs::filesystem_error("reading catalog", catalog, ec);
    for (const auto& file : files) {
        try {
            auto data = toml::parse(file.string());
            const auto id = toml::find<std::string>(data, "id");
            const auto version = toml::find<std::string>(data, "version");
            if (!Versions::valid_id(id) || !Versions::parse_semver(version).valid ||
                !Versions::matches_folder(catalog, file, id, version))
                throw std::runtime_error("invalid package id, version or folder");
            if (!builtins.empty() && fs::exists(builtins / id)) continue;
            const auto& pin = pins[id];
            if (!pin.empty() && pin != version) continue;
            auto& best = chosen[id];
            if (!best.version.empty() && Versions::compare_semver(version, best.version) <= 0) continue;
            auto features = read_manifest(file, data, game_id != nullptr);
            if (features.empty()) continue;
            if (game_id) {
                const auto& targets = data.at("target").as_array();
                if (targets.empty()) throw std::runtime_error("missing targets");
                if (std::none_of(targets.begin(), targets.end(), [&](const auto& target) {
                        const auto id = toml::find<std::string>(target, "game_id");
                        return id == "*" || id == game_id;
                    })) features.clear();
            }
            best = {version, std::move(features)};
        } catch (const std::exception& err) {
            std::fprintf(stderr, "Cannot read package %s: %s\n", file.string().c_str(), err.what());
        }
    }
    return chosen;
}

// Match the runtime's first valid occurrence, including dormant IDs.
static std::vector<std::string> saved_order(const toml::value& doc) {
    std::vector<std::string> order;
    if (!doc.contains("mod_order") || !doc.at("mod_order").is_array()) return order;
    std::set<std::string> seen;
    for (const auto& entry : doc.at("mod_order").as_array()) {
        if (!entry.is_string()) continue;
        const auto id = toml::get<std::string>(entry);
        if (Versions::valid_id(id) && seen.insert(id).second) order.push_back(id);
    }
    return order;
}

static void number_packages(std::vector<ModFeature>& features) {
    size_t position = 0;
    for (size_t i = 0; i < features.size(); ++i) {
        if (!i || features[i].package_id != features[i - 1].package_id) ++position;
        features[i].position = position;
    }
}

std::vector<ModFeature> load(const fs::path& catalog, const fs::path& path, const char* game_id) {
    std::vector<ModFeature> features;
    toml::value doc = toml::table{};
    try {
        doc = state(path);
    } catch (const std::exception& err) {
        std::fprintf(stderr, "Cannot read feature settings: %s\n", err.what());
    }
    try {
        const auto builtins = game_id ? path.parent_path() / "bundled" : fs::path{};
        for (auto& pair : manifests(catalog, doc, builtins, game_id))
            for (auto& feature : pair.second.features) features.push_back(std::move(feature));
    } catch (const std::exception& err) {
        std::fprintf(stderr, "Cannot scan packages: %s\n", err.what());
    }
    try {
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
                            if (auto* opt = f.option(id)) {
                                const auto saved = scalar(value);
                                if (opt->accepts(saved)) opt->value = saved;
                                else if (game_id) opt->stale = true;
                            }
                    }
                }
            }
        }
    } catch (const std::exception& err) {
        std::fprintf(stderr, "Cannot load mod settings: %s\n", err.what());
    }
    // Match the runtime's shared resource binding. An explicit empty source
    // also wins over a stale per-feature selection.
    std::map<std::string, std::string> shared;
    for (const auto& f : features)
        for (const auto& res : f.resources)
            if (!res.shared_source.empty() && !res.path.empty()) shared.emplace(res.shared_source, res.path);
    if (doc.contains("sources") && doc.at("sources").is_table())
        for (const auto& [id, source] : doc.at("sources").as_table())
            if (source.is_string()) shared[id] = scalar(source);
    // Hidden input providers can own the only saved path. Filter them only
    // after resolving the shared binding, never before version selection.
    auto hidden = [](const auto& item) { return item.hidden; };
    features.erase(std::remove_if(features.begin(), features.end(), hidden), features.end());
    for (auto& f : features) {
        auto& resources = f.resources;
        resources.erase(std::remove_if(resources.begin(), resources.end(), hidden), resources.end());
        for (auto& res : resources)
            if (!res.shared_source.empty()) res.path = shared[res.shared_source];
    }

    if (game_id) {
        std::map<std::string, size_t> positions;
        const auto order = saved_order(doc);
        for (size_t i = 0; i < order.size(); ++i) positions.emplace(order[i], i);
        for (auto& f : features) {
            const auto it = positions.find(f.package_id);
            f.position = it != positions.end() ? it->second : order.size();
        }
    }
    std::sort(features.begin(), features.end(), [game_id](const ModFeature& a, const ModFeature& b) {
        if (a.position != b.position) return a.position < b.position;
        if (game_id && a.package_id != b.package_id) return a.package_id < b.package_id;
        return a.name < b.name;
    });
    if (game_id) {
        number_packages(features);
        for (auto& f : features) f.saved_position = f.position;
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
            [](const auto& choice) {
                int ir = 0;
                return !psx_ir_parse(choice.value.c_str(), &ir) || !psx_ir_is_scale(ir) ||
                       PSX_IR_SCALE_BASE - ir > PSX_IR_RENDER_LIMIT;
            }), choices.end());
        for (auto& choice : choices) {
            int ir = 0;
            psx_ir_parse(choice.value.c_str(), &ir);
            const int scale = PSX_IR_SCALE_BASE - ir;
            choice.label = scale == 1 ? "Native (240p)" :
                std::to_string(scale) + "x (" + std::to_string(240 * scale) + "p)";
        }
    }
    return features;
}

bool move_package(std::vector<ModFeature>& features, const std::string& package_id, int direction) {
    if (direction != -1 && direction != 1) return false;
    auto same = [&](const auto& f) { return f.package_id == package_id; };
    auto first = std::find_if(features.begin(), features.end(), same);
    if (first == features.end() || !first->position) return false;
    auto last = std::find_if_not(first, features.end(), same);
    if (direction < 0) {
        if (first == features.begin()) return false;
        auto before = first - 1;
        while (before != features.begin() && (before - 1)->package_id == before->package_id) --before;
        std::rotate(before, first, last);
    } else {
        if (last == features.end()) return false;
        auto after = last + 1;
        while (after != features.end() && after->package_id == last->package_id) ++after;
        std::rotate(first, last, after);
    }
    number_packages(features);
    return true;
}

// Refill only the slots visible to this title. Keep uninstalled packages and
// other titles' preferences exactly where they were in the latest state file.
static void merge_order(toml::value& doc, const std::vector<ModFeature>& features) {
    std::vector<std::string> ids;
    std::set<std::string> visible;
    for (const auto& f : features) {
        if (ids.empty() || ids.back() != f.package_id) {
            if (!Versions::valid_id(f.package_id) || !visible.insert(f.package_id).second)
                throw std::runtime_error("invalid local mod order");
            ids.push_back(f.package_id);
        }
        if (f.position != ids.size()) throw std::runtime_error("invalid local mod position");
    }
    auto order = saved_order(doc);
    auto next = ids.begin();
    for (auto& id : order)
        if (visible.count(id)) id = *next++;
    order.insert(order.end(), next, ids.end());
    doc["mod_order"] = order;
}

void set_resource(std::vector<ModFeature>& features, ModFeature& owner, ModResource& resource,
                  const std::string& path) {
    resource.path = path;
    owner.dirty = resource.dirty = true;
    if (resource.shared_source.empty()) return;
    for (auto& f : features)
        for (auto& other : f.resources)
            if (other.shared_source == resource.shared_source) other.path = path;
}

static toml::array& rows(toml::value& doc, const char* key) {
    if (!doc.contains(key)) doc[key] = toml::array{};
    return doc.at(key).as_array();
}

bool save(const fs::path& path, std::vector<ModFeature>& features) {
    const bool reordering = std::any_of(features.begin(), features.end(),
        [](const auto& f) { return f.order_changed(); });
    auto write_feature = [reordering](const ModFeature& f) {
        // Moving a package is not consent to reset unrelated obsolete options.
        return f.dirty || (!reordering && f.needs_reset());
    };
    if (!reordering && std::none_of(features.begin(), features.end(), write_feature)) return true;
    try {
        for (const auto& f : features) {
            if (!write_feature(f)) continue;
            if (!Versions::valid_id(f.package_id) || !Versions::valid_id(f.feature_id)) return false;
            for (const auto& opt : f.options)
                if ((opt.dirty || (f.enabled && opt.stale)) &&
                    (!Versions::valid_id(opt.id) || !opt.accepts(opt.value))) return false;
            for (const auto& res : f.resources)
                if (res.dirty && (!Versions::valid_id(res.id) ||
                    (!res.shared_source.empty() && !Versions::valid_id(res.shared_source)))) return false;
        }
        // Re-read on save so settings, resources and packages edited elsewhere survive.
        auto doc = state(path);
        doc["format_version"] = 2;
        if (reordering) merge_order(doc, features);
        for (const auto& f : features) {
            if (!write_feature(f)) continue;
            auto& packages = rows(doc, "package");
            if (std::none_of(packages.begin(), packages.end(), [&](const auto& row) {
                    return scalar(row.at("id")) == f.package_id;
                })) packages.emplace_back(toml::table{{"id", f.package_id}});
            auto& entries = rows(doc, "feature");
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
                if (!res.shared_source.empty()) doc["sources"][res.shared_source] = res.path;
                else if (!res.path.empty()) (*it)["resources"][res.id] = res.path;
                else if (it->contains("resources")) it->at("resources").as_table().erase(res.id);
            }
            for (const auto& opt : f.options) {
                if (opt.dirty || (f.enabled && opt.stale)) (*it)["values"][opt.id] = opt.value;
            }
        }
        fs::create_directories(path.parent_path());
        if (!psx::atomic_write_file(path, toml::format(doc, 0))) return false;
        for (auto& f : features) {
            f.saved_position = f.position;
            if (!write_feature(f)) continue;
            f.dirty = false;
            for (auto& res : f.resources) res.dirty = false;
            for (auto& opt : f.options) {
                if (f.enabled || opt.dirty) opt.stale = false;
                opt.dirty = false;
            }
        }
        return true;
    } catch (const std::exception& err) {
        std::fprintf(stderr, "Cannot save mod settings: %s\n", err.what());
        return false;
    }
}
}
