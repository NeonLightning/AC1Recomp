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
inline fs::path root(fs::path dir) {
    if (dir.filename()=="textures" && dir.parent_path().filename()=="replacement")
        return dir.parent_path().parent_path();
    if (dir.filename()=="replacements") return dir.parent_path();
    return dir;
}
// Keep external DuckStation packs compatible with their existing layout.
inline bool nested(const fs::path& dir) {
    return dir.parent_path().filename()=="mods" &&
        (dir.filename()=="armored-core-1.0" || dir.filename()=="armored-core-1.1" ||
         dir.filename()=="project-phantasma" || dir.filename()=="master-of-arena");
}
inline fs::path replacements(const fs::path& dir) {
    return dir / (nested(dir) ? "replacement/textures" : "replacements");
}
inline fs::path dumps(const fs::path& dir) {
    return dir / (nested(dir) ? "dump/textures" : "dumps");
}
}
