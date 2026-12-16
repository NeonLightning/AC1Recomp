#pragma once
#include "rcheevos/include/rc_hash.h"
#include "iso_reader.h"
#include <algorithm>
#include <cstring>

namespace Achievements {
// Read track 1 through the same sector decoder used to mount the player's disc.
inline std::string disc_hash(const std::string& path) {
    PS1::ISOReader iso;
    if (path.empty() || !iso.Open(path)) return {};
    rc_hash_iterator_t it{};
    rc_hash_initialize_iterator(&it, path.c_str(), nullptr, 0);
    it.userdata = &iso;
    auto& cd = it.callbacks.cdreader;
    cd.open_track_iterator = [](const char*, uint32_t track, const rc_hash_iterator_t* src) -> void* {
        return track == 1 ? src->userdata : nullptr;
    };
    cd.first_track_sector = [](void*) -> uint32_t { return 0; };
    cd.close_track = [](void*) {};
    cd.read_sector = [](void* handle, uint32_t sector, void* data, size_t count) {
        uint8_t bytes[2048];
        size_t done = 0;
        while (done < count && static_cast<PS1::ISOReader*>(handle)->ReadSector(sector++, bytes)) {
            const size_t n = std::min(count - done, sizeof(bytes));
            memcpy(static_cast<uint8_t*>(data) + done, bytes, n);
            done += n;
        }
        return done;
    };
    char hash[33]{};
    bool ok = rc_hash_generate(hash, RC_CONSOLE_PLAYSTATION, &it) != 0;
    rc_hash_destroy_iterator(&it);
    return ok ? hash : "";
}
}
