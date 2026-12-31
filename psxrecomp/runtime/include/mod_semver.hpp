#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <vector>
#include <string>

// The local editor must select exactly the same package version as the game.
namespace PSXRecompV4::ModVersions {

inline bool valid_id(const std::string& value) {
    if (value.empty() || value.size() > 96) return false;
    for (unsigned char c : value) {
        if (!(std::islower(c) || std::isdigit(c) || c == '.' || c == '-' || c == '_'))
            return false;
    }
    return value.front() != '.' && value.back() != '.';
}

// RecompLauncher chooses its own directory name for each installed download.
// A direct manifest owns that directory. Never look through its content for
// additional manifests. Native catalogs use <id>/<version>/manifest.toml.
inline std::vector<std::filesystem::path> manifests(const std::filesystem::path& root,
                                                   bool allow_flat, std::error_code& ec) {
    namespace fs = std::filesystem;
    std::vector<fs::path> result;
    if (!fs::exists(root, ec)) return result;
    for (const auto& package : fs::directory_iterator(root, ec)) {
        if (ec) break;
        if (package.is_symlink(ec) || !package.is_directory(ec)) continue;
        const auto direct = package.path() / "manifest.toml";
        if (allow_flat && fs::exists(direct, ec)) {
            if (fs::is_regular_file(direct, ec) && !fs::is_symlink(direct, ec))
                result.push_back(direct);
            continue;
        }
        for (const auto& version : fs::directory_iterator(package.path(), ec)) {
            if (ec) break;
            if (version.is_symlink(ec) || !version.is_directory(ec)) continue;
            const auto file = version.path() / "manifest.toml";
            if (fs::exists(file, ec) && fs::is_regular_file(file, ec) && !fs::is_symlink(file, ec))
                result.push_back(file);
        }
        if (ec) break;
    }
    // The runtime and editor should agree on the first copy of a duplicate.
    std::sort(result.begin(), result.end());
    return result;
}

inline bool matches_folder(const std::filesystem::path& root,
                           const std::filesystem::path& file,
                           const std::string& id, const std::string& version) {
    const auto dir = file.parent_path();
    return dir.parent_path() == root ||
           (dir.filename().u8string() == version && dir.parent_path().filename().u8string() == id);
}

struct SemVer {
    int64_t major = 0, minor = 0, patch = 0;
    std::string suffix;
    bool valid = false;
};

inline SemVer parse_semver(const std::string& text) {
    SemVer out;
    std::string core = text;
    const size_t dash = core.find('-');
    if (dash != std::string::npos) {
        out.suffix = core.substr(dash + 1);
        core.resize(dash);
    }
    std::array<int64_t*, 3> parts = {&out.major, &out.minor, &out.patch};
    size_t at = 0;
    for (size_t i = 0; i < parts.size(); ++i) {
        const size_t end = core.find('.', at);
        const std::string token = core.substr(at, end == std::string::npos ? end : end - at);
        if (token.empty() ||
            !std::all_of(token.begin(), token.end(), [](unsigned char c) { return std::isdigit(c); }))
            return out;
        try {
            *parts[i] = std::stoll(token);
        } catch (...) {
            return out;
        }
        if (end == std::string::npos) {
            if (i != 2) return out;
            at = core.size();
        } else {
            at = end + 1;
        }
    }
    if (at != core.size()) return out;
    out.valid = true;
    return out;
}

inline int compare_semver(const std::string& a, const std::string& b) {
    const SemVer av = parse_semver(a), bv = parse_semver(b);
    if (!av.valid || !bv.valid) return a.compare(b);
    if (av.major != bv.major) return av.major < bv.major ? -1 : 1;
    if (av.minor != bv.minor) return av.minor < bv.minor ? -1 : 1;
    if (av.patch != bv.patch) return av.patch < bv.patch ? -1 : 1;
    if (av.suffix.empty() != bv.suffix.empty()) return av.suffix.empty() ? 1 : -1;
    return av.suffix.compare(bv.suffix);
}

} // namespace PSXRecompV4::ModVersions
