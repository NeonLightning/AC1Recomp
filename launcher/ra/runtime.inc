#include "client.hpp"
#include "disc.hpp"
#include "psx_memory.h"

extern "C" uint8_t* g_psx_ram;
extern "C" uint8_t* memory_get_scratchpad_ptr(void);

namespace Achievements {
static rc_client_t* game = nullptr;
static bool ready = false;
static std::string hash;
static std::string pending_disc;

static uint32_t read_ram(uint32_t address, uint8_t* out, uint32_t count, rc_client_t*) {
    // The achievement set uses retail PS1 offsets even with the 8 MiB mod.
    constexpr uint32_t size = PSX_MAIN_RAM_RETAIL_BYTES;
    // RA maps scratchpad immediately after retail RAM, not into expanded RAM.
    if (address >= size) {
        const uint32_t offset = address - size;
        if (offset >= 1024 || count > 1024 - offset) return 0;
        memcpy(out, memory_get_scratchpad_ptr() + offset, count);
    } else {
        if (!g_psx_ram || count > size - address) return 0;
        memcpy(out, g_psx_ram + address, count);
    }
    return count;
}

static void event(const rc_client_event_t* ev, rc_client_t*) {
    switch (ev->type) {
        case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED:
            host_osd_push((std::string("Unlocked: ") + ev->achievement->title).c_str(), 5500);
            break;
        case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_SHOW:
            host_osd_push((std::string(ev->achievement->title) + " " +
                           ev->achievement->measured_progress).c_str(), 2500);
            break;
        case RC_CLIENT_EVENT_GAME_COMPLETED: host_osd_push("All achievements unlocked!", 5000); break;
        case RC_CLIENT_EVENT_SERVER_ERROR: host_osd_push("RetroAchievements server error", 3500); break;
        case RC_CLIENT_EVENT_DISCONNECTED: host_osd_push("Achievement upload pending", 3500); break;
        case RC_CLIENT_EVENT_RECONNECTED: host_osd_push("Achievements synced", 3000); break;
    }
}

static void loaded(int result, const char*, rc_client_t* c, void*) {
    if (result != RC_OK || !rc_client_get_game_info(c)) {
        ready = false;
        host_osd_push("RetroAchievements: could not load this disc's set", 5000);
        return;
    }
    ready = true;
    rc_client_user_game_summary_t progress{};
    rc_client_get_user_game_summary(c, &progress);
    char msg[160];
    snprintf(msg, sizeof(msg), "RetroAchievements: %u/%u unlocked (Casual)",
             progress.num_unlocked_achievements, progress.num_promoted_achievements);
    host_osd_push(msg, 4500);
}

static void authenticated(int result, const char*, rc_client_t* c, void*) {
    if (result != RC_OK) {
        host_osd_push("RetroAchievements offline. Check sign-in in the main launcher.", 5000);
        return;
    }
    rc_client_begin_load_game(c, hash.c_str(), loaded, nullptr);
}

static void start(const std::string& original) {
    shutdown();
    ready = false;
    game = nullptr;
    pending_disc.clear();
    const auto saved = account();
    if (saved.token.empty()) return;
    hash = disc_hash(original);
    if (hash.empty()) {
        host_osd_push("RetroAchievements: could not identify disc", 4000);
        return;
    }
    game = create(read_ram);
    if (!game) return;
    rc_client_set_event_handler(game, event);
    rc_client_begin_login_with_token(game, saved.username.c_str(), saved.token.c_str(), authenticated, nullptr);
}

static void tick() {
    if (!game) return;
    pump();
    if (!ready) rc_client_idle(game);
    if (!ready) return;
    if (!pending_disc.empty()) {
        ready = false;
        hash = disc_hash(pending_disc);
        pending_disc.clear();
        if (hash.empty()) host_osd_push("Achievements paused: disc not recognized", 4000);
        else rc_client_begin_change_media(game, hash.c_str(), loaded, nullptr);
        return;
    }
    rc_client_do_frame(game);
}

// Bind the optional sidecar to the slot's write time. An old or missing
// sidecar leaves progress reset without changing the game's save format.
static void slot_progress(bool load, int slot) {
    if (!ready) return;
    char path[4096];
    if (!savestate_slot_path(slot, path, sizeof(path))) return;
    std::error_code ec;
    auto stamp = std::filesystem::last_write_time(path, ec);
    if (ec) return;
    auto header = hash + "\n" + std::to_string(stamp.time_since_epoch().count()) + "\n";
    std::string sidecar = std::string(path) + ".ra";
    if (load) {
        auto len = std::filesystem::file_size(sidecar, ec);
        if (ec || len <= header.size() || len > 16 * 1024 * 1024) return;
        std::string bytes((size_t)len, '\0');
        std::ifstream in(sidecar, std::ios::binary);
        if (in.read(bytes.data(), bytes.size()) && bytes.compare(0, header.size(), header) == 0)
            rc_client_deserialize_progress_sized(game, (const uint8_t*)bytes.data() + header.size(),
                                                 bytes.size() - header.size());
    } else {
        size_t n = rc_client_progress_size(game);
        if (!n) return;
        std::string data = header;
        data.resize(header.size() + n);
        if (rc_client_serialize_progress_sized(game, (uint8_t*)data.data() + header.size(), n) == RC_OK)
            psx::atomic_write_file(sidecar, data);
    }
}
}
