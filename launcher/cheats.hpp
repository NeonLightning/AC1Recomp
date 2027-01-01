#pragma once
#include "disc_revision.hpp"
#include "hard_lock.hpp"
#include <cstdint>
#include <cstring>
#include <cstdlib>

namespace AcCheats {
enum Flag : unsigned {
    Credits=1, Armor=2, Energy=4, Ammo=8, Parts=16, Plus=32, Time=64, Weak=128,
    Enabled=256
};
// Launcher and runtime can each bind a session. Table addresses are not game IDs.
enum class Title { AC1, Phantasma, Arena };
struct Profile {
    Title title;
    const char* serial;
    unsigned credits, inventory, energy, ammo, armor, arena, allowed;
};
constexpr unsigned common = Credits|Armor|Energy|Ammo|Parts;
inline constexpr Profile profiles[] = {
    {Title::AC1,"SCUS-94182",0x39ca4,0x31a94,0x40fbe,0x4128a,0x1a2818,0,common|Plus|Time|Weak},
    {Title::Phantasma,"SLUS-00670",0x3bcd0,0x342f0,0x42506,0x427d8,0x1e2f40,0x1d1e80,common},
    {Title::Arena,"SLUS-01030",0x3ea74,0x36fec,0x451ae,0x45480,0x1e73b0,0x1d8d70,common|Weak}
};

inline const Profile* profile_for(const char* id, const char* serial, bool network) {
    if (network || !id || !serial) return nullptr;
    for (const auto& entry : profiles) {
        if (std::strcmp(entry.serial, id)) continue;
        if (!std::strcmp(serial, id) || AcDisc::is_ac1_rerelease(id, serial) ||
            (entry.title == Title::Arena && !std::strcmp(serial, "SLUS-01081"))) return &entry;
    }
    return nullptr;
}
struct Session {
    const Profile* p = nullptr;
    unsigned flags = 0;
    void start(const char* id, const char* serial, const char* selection, bool network) {
        p = nullptr;
        flags = 0;
        const Profile* entry = profile_for(id, serial, network);
        if (!entry || !selection || std::strncmp(selection, id, 10) || selection[10] != ':') return;
        char* end = nullptr;
        const auto n = std::strtoul(selection + 11, &end, 10);
        if (*end || n >= Enabled) return;
        flags = n & entry->allowed;
        if (flags) p = entry;
    }
    void tick(uint8_t* ram) const {
        if (!p || !ram) return;
        auto read = [ram](unsigned a) -> unsigned { return ram[a] | (ram[a+1] << 8); };
        auto set = [ram](unsigned a,unsigned v) { ram[a] = uint8_t(v); ram[a+1] = uint8_t(v >> 8); };
        const bool original = p->title == Title::AC1;
        const bool arenaGame = p->title == Title::Arena;
        if (flags & Credits) {
            constexpr unsigned money = 9999999;
            set(p->credits,money);
            set(p->credits+2,money >> 16);
        }
        if (original && (flags & Plus)) {
            // The pilot has a one-byte counter. Combat checks through tier 6.
            // Never reduce a higher count or clear the flag in the next byte.
            auto& plus = ram[0x39d20];
            if (plus < 6) plus = 6;
        }
        if (flags & Parts) {
            // Only ownership bytes. Never overwrite an equipped index.
            auto give = [ram,this](unsigned first,unsigned last) {
                for (auto i=first;i<=last;i++) if (!ram[p->inventory+i]) ram[p->inventory+i]=1;
            };
            if (original) {
                // Both AC1 discs have 147 records. Skip the eight dummy
                // legs and the right-hand No Weapon entry. The next byte
                // after the 147 records is outside this game's inventory.
                give(0,35); give(37,37); give(39,40); give(42,43);
                give(45,48); give(50,52); give(55,57); give(59,126);
                give(128,146);
            } else if (arenaGame) {
                // Earlier grants exposed three placeholders. The arm and
                // FCS entries stall Sell. Repair old inventories in memory
                // only while this cheat is active, also after a state load.
                ram[p->inventory+52] = 0;
                ram[p->inventory+82] = 0;
                ram[p->inventory+123] = 0;
                give(0,14); give(18,22); give(29,37); give(41,50);
                give(53,59); give(61,67); give(69,77); give(79,81); give(83,85);
                give(93,101); give(108,118); give(124,136); give(143,150);
                give(157,181); give(185,193); give(197,204); give(209,214);
                give(218,247);
            } else {
                // The 160 selectable Project Phantasma parts include eight
                // additional items confirmed in the shop's Sell list.
                give(0,10); give(18,21); give(29,36); give(41,49);
                give(53,59); give(61,61); give(63,67);
                give(69,72); give(74,76); give(79,81); give(83,84);
                give(93,101); give(108,117); give(124,135);
                give(143,149); give(157,172); give(174,178);
                give(184,192); give(196,203); give(208,210); give(217,240);
            }
        }
        // These regions are reused by menus. Only refill a live AC, and
        // preserve weapon capacities, empty slots and disabled parts.
        const unsigned energy = read(p->energy);
        const unsigned enMax = read(p->energy + 0x246);
        const unsigned stride = original ? 60 : 62;
        bool active = enMax >= 10000 && enMax <= 65000 && energy <= enMax;
        for (unsigned slot=0;slot<3;slot++) {
            const unsigned a = p->ammo + stride*slot;
            const unsigned cap = read(a-2);
            if (cap && cap <= 2000 && read(a)<=cap) {
                active = true;
                if (flags & Ammo) set(a,cap);
            }
        }
        if (!active) return;
        if (flags & Energy) set(p->energy, enMax>=10000 && enMax<=65000 ? enMax : 28000);
        bool arena = arenaGame && read(0x7bbae)==0x1040;
        if (arenaGame && !arena && read(0x7b7ca)!=0x1040) return;
        if (!original && !arenaGame) {
            if (!(flags & Armor) || std::strcmp(p->serial,"SLUS-00670")) return;
            // The PP mission also sets the old Arena flag during combat.
            // Require one verified player actor before touching either slot.
            using AcHardLock::pp_mission;
            using AcHardLock::pp_arena;
            static_assert(pp_mission.actor_base + pp_mission.off.actor_ap == profiles[1].armor);
            static_assert(pp_arena.actor_base + pp_arena.off.actor_ap == profiles[1].arena);
            const bool mission = AcHardLock::Session::overlay_valid(pp_mission,ram);
            arena = AcHardLock::Session::overlay_valid(pp_arena,ram);
            if (mission == arena || (arena && ram[pp_arena.replay_flag])) return;
        }
        const auto ap = arena ? p->arena : p->armor;
        const auto maxAP = read(ap+2);
        if (maxAP < 4000 || maxAP > 60000 || read(ap)>maxAP) return;
        if (flags & Armor) set(ap,maxAP);
        if ((flags & Time) && read(0x19f52c)) set(0x19f52c,65535);
        if (flags & Weak) {
            auto weaken = [&](unsigned a) {
                if (read(a)>4 && read(a)<=read(a+2) && read(a+2)<=60000) set(a,4);
            };
            if (original) for (unsigned i=1;i<=6;i++) weaken(ap+368*i);
            else if (arena) weaken(0x1d8ee8);
        }
    }
};
} // namespace AcCheats
