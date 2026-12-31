// Exercise the production registry with an isolated fake activation context.
// The real renderer, indexer and decoder have separate acceptance tests.
#include "ac_media.h"
#include "mod_runtime.h"
#include "gpu_hd_textures.h"
#include <cassert>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {
void (*movies)(), (*textures)(), (*reset)();
PSXRecompV4::ModPackage mod;
std::vector<std::string> roots;
std::string captures;
bool dumping;
}
namespace PSXRecompV4 {
const ModPackage* mod_runtime_active_owner(std::string& feature) {
    feature = "video";
    return &mod;
}
bool mod_register_activation_plugin(const std::string& id, void (*fn)(), bool shared) {
    assert(shared);
    if (id == "ac.fmv.v1") movies = fn;
    else if (id == "ac.textures.v1") textures = fn;
    else return false;
    return true;
}
bool mod_register_session_reset_plugin(const std::string& id, void (*fn)()) {
    if (id != "ac.fmv.v1") return false;
    reset = fn;
    return true;
}
}
extern "C" int gpu_hd_textures_configure_mods(const char* const* folders, size_t count,
                                              const char* folder, int dump, char*, size_t) {
    roots.clear();
    for (size_t i = 0; i < count; ++i) roots.emplace_back(folders[i]);
    captures = folder;
    dumping = dump != 0;
    return 1;
}

extern "C" void register_test_movie(const char* root) {
    assert(movies && textures && reset);
    mod.origin = PSXRecompV4::ModPackageOrigin::Installed;
    mod.root = std::filesystem::u8path(root);
    ac_media_begin("armored-core-1.0","captures");
    movies();
    ac_media_finish();
}

#ifndef AC_MEDIA_DECODER_TEST
int main(int argc, char** argv) {
    assert(argc >= 3 && movies && textures && reset);
    ac_media_begin(argv[1], "capture-only");
    ac_media_capture(1);
    for (int i = 2; i < argc; ++i) {
        const auto arg = std::string(argv[i]);
        mod.origin = arg[0] == 'B' ? PSXRecompV4::ModPackageOrigin::Bundled
                                   : PSXRecompV4::ModPackageOrigin::Installed;
        mod.root = std::filesystem::u8path(arg.substr(1));
        if (arg[0] == 'T') textures();
        else movies();
    }
    ac_media_finish();
    assert(dumping && captures == "capture-only");
    for (const auto& root : roots) std::cout << "texture " << root << "\n";
    char path[4096];
    int sector;
    std::vector<int> visited;
    while (std::cin >> sector) {
        const int type = ac_media_movie(sector, path, sizeof(path));
        if (type) std::cout << sector << " " << type << " " << path << "\n";
        else assert(!path[0]);
        assert(!ac_media_movie(sector, path, 1) && path[0] == 0);
        visited.push_back(sector);
    }
    reset();
    for (int n : visited) assert(!ac_media_movie(n, path, sizeof(path)));
}
#endif
