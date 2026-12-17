#include <chrono>
#include "client.hpp"
#include "recomp/rl_retroachievements.h"
extern "C" {
#include "recomp/rl_internal.h"
rc_client_t* ac1_ra_start(rl_ach_read_fn, const char*, const char*);
}
#include "disc.hpp"
#include "psx_memory.h"

extern "C" uint8_t* g_psx_ram;
extern "C" uint8_t* memory_get_scratchpad_ptr(void);

namespace Achievements {
static rc_client_t* game = nullptr;
static bool ready = false;
static std::string hash;
static std::string pending_disc;

static uint32_t read_ram(uint32_t address, uint8_t* out, uint32_t count, void*) {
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

static void notice(const rl_ra_notice_t* n, void*) {
    std::string msg = "RetroAchievements: ";
    switch (n->kind) {
        case RL_RA_NOTICE_UNLOCK:
            msg += "Unlocked: " + std::string(n->title) + " (" + std::to_string(n->points) + " points)";
            break;
        case RL_RA_NOTICE_COMPLETED:
        case RL_RA_NOTICE_CHALLENGE_SHOW:
            msg += n->title;
            break;
        case RL_RA_NOTICE_PROGRESS:
            msg += std::string(n->title) + " " + n->text;
            break;
        case RL_RA_NOTICE_PROGRESS_HIDE:
        case RL_RA_NOTICE_CHALLENGE_HIDE:
            return;
        default: msg += n->text;
    }
    host_osd_push(msg.c_str(), n->kind == RL_RA_NOTICE_PROGRESS ? 2500 : 5000);
}

static void stop_game() {
    shutdown();
    rl_ra_shutdown();
    game = nullptr;
    ready = false;
    pending_disc.clear();
}

static void start(const std::string& original) {
    stop_game();
    const auto saved = account();
    if (saved.token.empty()) return;
    hash = disc_hash(original);
    if (hash.empty()) {
        host_osd_push("RetroAchievements: could not identify this disc", 4000);
        return;
    }
    rl_ra_on_notice(notice, nullptr);
    game = ac1_ra_start(read_ram, saved.username.c_str(), saved.token.c_str());
    if (game) rl_ra_load_game_hash(hash.c_str());
}

static void idle() {
    static auto last = std::chrono::steady_clock::now();
    if (!game) return;
    const auto now = std::chrono::steady_clock::now();
    if (now - last < std::chrono::seconds(1)) return;
    last = now;
    pump();
    rl_ra_idle();
}

static void tick() {
    if (!game) return;
    pump();
    if (!pending_disc.empty()) {
        auto next = disc_hash(pending_disc);
        pending_disc.clear();
        if (next != hash) {
            hash = next;
            rl_ra_hold(hash.empty());
            if (hash.empty()) host_osd_push("RetroAchievements paused: disc not recognized", 4000);
            else rl_ra_load_game_hash(hash.c_str());
        }
    }
    rl__ra_frame();
    ready = !hash.empty() && rl_ra_status() == RL_RA_ACTIVE;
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
    auto header = hash + "\n" + std::to_string(static_cast<long long>(stamp.time_since_epoch().count())) + "\n";
    std::string sidecar = std::string(path) + ".ra";
    if (load) {
        auto len = std::filesystem::file_size(sidecar, ec);
        if (ec || len <= header.size() || len > 16 * 1024 * 1024) return;
        std::string bytes((size_t)len, '\0');
        std::ifstream in(sidecar, std::ios::binary);
        if (in.read(bytes.data(), bytes.size()) && bytes.compare(0, header.size(), header) == 0)
            rl_ra_state_load((const uint8_t*)bytes.data() + header.size(),
                                                 bytes.size() - header.size());
    } else {
        size_t n = rl_ra_state_size();
        if (!n) return;
        std::string data = header;
        data.resize(header.size() + n);
        if (rl_ra_state_save((uint8_t*)data.data() + header.size(), n))
            psx::atomic_write_file(sidecar, data);
    }
}
}
