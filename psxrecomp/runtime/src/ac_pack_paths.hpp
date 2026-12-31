#pragma once
#include <filesystem>
#include <string_view>

namespace AcPacks {
namespace fs = std::filesystem;
inline const char* name(std::string_view serial, bool rerelease=false) {
    if (serial=="SCUS-94182") return rerelease ? "armored-core-1.1" : "armored-core-1.0";
    if (serial=="SLUS-01323") return "armored-core-1.1";
    if (serial=="SLUS-00670") return "project-phantasma";
    if (serial=="SLUS-01030" || serial=="SLUS-01081") return "master-of-arena";
    return nullptr;
}
// Installed hosts sit beside runtime/. Generated games run in runtime/build-release.
// Unpackaged developer builds use their binary directory directly.
inline fs::path project(fs::path bin) {
    if (bin.filename() == "build-release") return bin.parent_path();
    std::error_code ec;
    if (fs::is_regular_file(bin / "runtime/setup-files.json", ec)) return bin / "runtime";
    return bin;
}
inline fs::path user_dir(const fs::path& project) {
    return project.filename() == "runtime" ? project.parent_path() : project;
}
inline fs::path media(const fs::path& project) {
    return user_dir(project) / "replacements";
}
// Keep external DuckStation packs compatible with their existing layout.
inline bool nested(const fs::path& dir) {
    return dir.parent_path().filename()=="replacements" &&
        (dir.filename()=="armored-core-1.0" || dir.filename()=="armored-core-1.1" ||
         dir.filename()=="project-phantasma" || dir.filename()=="master-of-arena");
}
inline fs::path root(fs::path dir) {
    if (dir.filename()=="textures" && nested(dir.parent_path())) return dir.parent_path();
    if (dir.filename()=="replacements") return dir.parent_path();
    return dir;
}
inline fs::path replacements(const fs::path& dir) {
    return dir / (nested(dir) ? "textures" : "replacements");
}
inline fs::path dumps(const fs::path& dir) {
    return dir / (nested(dir) ? "dump/textures" : "dumps");
}
}
