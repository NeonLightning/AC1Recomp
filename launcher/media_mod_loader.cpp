// Data-only presentation hooks. Assets stay in the selected installed package.
// The disc, not the package ID or its folder name, selects the active variant.
#include "ac_media.h"
#include "gpu_hd_textures.h"
#include "mod_plugins.h"
#include "mod_runtime.h"
#include "psx_path_utf8.h"
#include "../psxrecomp/runtime/third_party/json11/json11.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace {
namespace fs = std::filesystem;
struct Movie { std::string path; int format; int priority; };
struct TextureRoot { std::string path; int priority; };
using Movies = std::map<int, Movie>;
struct Plan {
    std::string disc, capture;
    bool dump = false;
    Movies movies;
    std::vector<TextureRoot> textures;
};
Plan pending;
Movies playing;
std::mutex movie_lock;

void reset() {
    pending = {};
    std::lock_guard<std::mutex> lock(movie_lock);
    playing.clear();
}
bool disabled(const char* variable) {
    const char* value = std::getenv(variable);
    return value && !std::strcmp(value, "off");
}
const PSXRecompV4::ModPackage* owner() {
    if (pending.disc.empty()) return nullptr;
    std::string feature;
    const auto* mod = PSXRecompV4::mod_runtime_active_owner(feature);
    return mod && mod->origin == PSXRecompV4::ModPackageOrigin::Installed ? mod : nullptr;
}
bool directory(const fs::path& path) {
    std::error_code ec;
    return fs::is_directory(fs::symlink_status(path, ec)) && !ec;
}
bool regular(const fs::path& path) {
    std::error_code ec;
    return fs::is_regular_file(fs::symlink_status(path, ec)) && !ec;
}
int sector(const std::string& key) {
    if (key.empty() || key.size() > 6 || (key.size() > 1 && key[0] == '0')) return -1;
    int value = 0;
    for (char c : key) {
        if (c < '0' || c > '9') return -1;
        value = 10 * value + c - '0';
    }
    return value;
}

bool read_movies(const fs::path& root, int priority) {
    const auto index = root / "fmv.json";
    const auto dir = root / "fmv";
    if (!regular(index) || !directory(dir)) return false;
    std::error_code ec;
    const auto length = fs::file_size(index, ec);
    if (ec || !length || length > 65536) return false;
    std::string text(static_cast<size_t>(length), '\0'), error;
    std::ifstream file(index, std::ios::binary);
    if (!file.read(text.data(), static_cast<std::streamsize>(length)) ||
        file.peek() != std::char_traits<char>::eof() || text.find('\0') != std::string::npos)
        return false;
    const auto doc = json11::Json::parse(text, error);
    if (!error.empty() || doc["format"].number_value() != 1 || !doc["movies"].is_object())
        return false;
    const auto& tables = doc["movies"].object_items();
    const auto table = tables.find(pending.disc);
    if (table == tables.end()) return true; // e.g. a revision-specific add-on
    const auto& slots = table->second.object_items();
    if (slots.empty() || slots.size() > 256) return false;
    Movies selected;
    for (const auto& slot : slots) {
        const int lba = sector(slot.first);
        const auto& name = slot.second.string_value();
        const size_t dot = name.find('.');
        if (lba < 0 || dot == std::string::npos || sector(name.substr(0, dot)) < 0) return false;
        const auto ext = name.substr(dot);
        if (ext != ".mp4" && ext != ".webm") return false;
        const auto path = dir / name;
        if (!regular(path)) return false;
        selected.emplace(lba, Movie{psx_path::utf8(path), ext == ".mp4" ? 1 : 2, priority});
    }
    for (const auto& item : selected) {
        auto added = pending.movies.insert(item);
        if (added.second) continue;
        auto& current = added.first->second;
        if (priority > current.priority) current = item.second;
        else if (priority == current.priority) {
            // Unique package ranks. Repeated claims inside one package
            // remain invalid even when it outranks a different supplier.
            current = {"", 0, priority};
            std::fprintf(stderr, "AC1 movies: duplicate sector %d in one package, using original\n", item.first);
        }
    }
    return true;
}
void movies() {
    const auto* mod = owner();
    if (!mod || disabled("AC1_RL_MOVIES")) return;
    if (!read_movies(mod->root, PSXRecompV4::mod_runtime_active_priority()))
        std::fprintf(stderr, "AC1 movies: invalid fmv.json or missing video in %s\n", mod->id.c_str());
}
void textures() {
    const auto* mod = owner();
    if (!mod || disabled("AC1_RL_TEXTURES")) return;
    const auto base = mod->root / "textures";
    const auto folder = base / pending.disc;
    if (!directory(base) || !directory(folder)) return;
    // Limit by user order even if dependency activation arrived earlier.
    auto& roots = pending.textures;
    const int rank = PSXRecompV4::mod_runtime_active_priority();
    const auto at = std::upper_bound(roots.begin(), roots.end(), rank,
        [](int a, const TextureRoot& b) { return a > b.priority; });
    roots.insert(at, TextureRoot{psx_path::utf8(folder), rank});
    if (roots.size() > 64) {
        std::fprintf(stderr, "AC1 textures: limit is 64, skipping %s\n", roots.back().path.c_str());
        roots.pop_back();
    }
}
} // namespace

extern "C" void ac_media_begin(const char* disc, const char* captures) {
    reset();
    if (disc && captures) { pending.disc = disc; pending.capture = captures; }
}
extern "C" void ac_media_capture(int enabled) { pending.dump = enabled != 0; }

extern "C" void ac_media_finish() {
    if (pending.disc.empty()) return;
    {
        std::lock_guard<std::mutex> lock(movie_lock);
        playing.swap(pending.movies);
    }
    if (!pending.textures.empty() || pending.dump) {
        std::vector<const char*> paths;
        std::vector<int> ranks;
        for (const auto& root : pending.textures) {
            paths.push_back(root.path.c_str());
            ranks.push_back(root.priority);
        }
        char error[512]{};
        if (!gpu_hd_textures_configure_ranked_mods(paths.data(), ranks.data(), paths.size(),
                pending.capture.c_str(), pending.dump, error, sizeof(error)))
            std::fprintf(stderr, "AC1 textures: %s. Using original artwork.\n", error);
    }
    pending = {};
}

extern "C" int ac_media_movie(int lba, char* path, size_t capacity) {
    if (!path || !capacity) return 0;
    *path = 0;
    std::lock_guard<std::mutex> lock(movie_lock);
    auto it = playing.find(lba);
    if (it == playing.end()) {
        // AC1 Undub shifts these streams by 855 sectors. Exact mod entries win.
        switch (lba) {
        case 131897: case 138204: case 144810: case 151868: case 156836:
        case 158787: case 168548: case 177257: case 193475:
            it = playing.find(lba - 855);
            break;
        }
    }
    if (it == playing.end() || !it->second.format || it->second.path.size() >= capacity) return 0;
    std::memcpy(path, it->second.path.c_str(), it->second.path.size() + 1);
    return it->second.format;
}

PSX_MOD_CONSTRUCTOR(register_media_mods) {
    using namespace PSXRecompV4;
    mod_register_session_reset_plugin("ac.fmv.v1", reset);
    mod_register_activation_plugin("ac.fmv.v1", movies, true);
    mod_register_activation_plugin("ac.textures.v1", textures, true);
}
