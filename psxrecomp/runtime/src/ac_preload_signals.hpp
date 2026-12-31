#pragma once
#include <cstdint>
#include "ac_preload_plan.hpp"

// Observations only. The game still owns its decisions, CD clock and state.
// These sites and the request list were measured on the US AC1 revisions.
// Only New Game and the confirmed garage test launch are shared with the rerelease.
namespace AcPreload {
enum class Event : uint8_t { None, Cancel, Register, Test, Garage, Briefing, Sortie, Control, Menu, Results };
// Display only. The six-bit destination must not alias mission 5 or
// the New Game qualifier (0). Keep in sync with AC1Loading.GarageTest.
inline constexpr unsigned garageTestDestination = 63;
inline constexpr uint32_t sites[] = {
    0xa3bf0, 0xa3ffc, 0xa411c, 0x8aa14, 0x883e4, 0x8a5b0,
    0x8a640, 0x8a698, 0x8abc4, 0x79610, 0x8af74
};
// First filter the low-bit aliases in the general input callback. Most
// pages have one exact site. Rare collisions fall through to the guarded
// PC and caller comparisons in observe().
struct SiteIndex {
    uint32_t pages[1024]{};
    constexpr void insert(uint32_t pc) {
        auto& n = pages[(pc>>2)&1023u];
        n = n && n != pc ? ~0u : pc;
    }
    constexpr SiteIndex() {
        for (auto pc : sites) insert(pc);
        for (auto& m : Plan::menus) insert(m.pc);
        for (auto& x : Plan::exits) insert(x.pc);
    }
    constexpr bool contains(uint32_t pc) const {
        auto n = pages[(pc>>2)&1023u];
        return n && (pc == n || n == ~0u);
    }
};
inline constexpr SiteIndex candidates{};
inline constexpr const Plan::Menu* menuEntry(unsigned id) {
    return id > 0 && id <= sizeof(Plan::menus)/sizeof(*Plan::menus) ?
        Plan::menus+id-1 : nullptr;
}
inline const Plan::Mission* mission(unsigned id) {
    for (const auto& m : Plan::missions) if (m.id == id) return &m;
    return nullptr;
}

// The board grows as new requests unlock. Never read through a terminator
// or beyond the number of distinct known requests, even after a state load.
// The separate acceptance latch still has to match before queueing a map.
inline unsigned boardSelection(const uint8_t* list, unsigned row) {
    if (!list || row >= sizeof(Plan::missions)/sizeof(*Plan::missions)) return 255;
    uint64_t seen = 0;
    for (unsigned i = 0; i <= row; ++i) {
        const unsigned id = list[i];
        if (id >= 64 || !mission(id) || (seen & (uint64_t(1)<<id))) return 255;
        seen |= uint64_t(1)<<id;
    }
    return list[row];
}

struct Signals {
    enum class Step : uint8_t { Idle, Name, AcceptedName, Testing, Fighting, Reading, Accepted, Launch, Menu };
    Step step = Step::Idle;
    unsigned request = 0;
    bool finishing = false;
    // Reprint compilation is scheduled only through qualification.
    // The garage has a separate, measured read job and no compiler request.
    bool outsidePilot = false;
    bool garageRoundTrip = false;

    bool garageTest() const { return step == Step::Menu && request == Plan::testStart; }
    // On 1.1 the rest of the campaign still needs live discovery. The
    // garage is a known read-only visit. Control clears its loading token
    // before play, so checking the token alone would start a background scan.
    bool allowReprintDiscovery() const {
        return outsidePilot && !garageTest() && !garageRoundTrip;
    }
    bool awaitingControl() const {
        return step == Step::Launch || step == Step::Testing || garageTest();
    }

    void clear() { *this = {}; }
    void resume() { clear(); outsidePilot = true; }
    Event cancel() { clear(); return Event::Cancel; }

    // Both compiled and interpreter paths may see the same basic block.
    // A repeated block must never submit a second copy of the same job.
    Event observe(unsigned revision, uint32_t pc, uint32_t caller,
                  unsigned selected, unsigned latched, bool controlled) {
        using S = Step;
        using E = Event;
        if (revision != 10 && revision != 11) return E::None;
        if (pc == 0xa3bf0 && caller == 0xa3be0 && step != S::Name) {
            step = S::Name;
            outsidePilot = false;
            garageRoundTrip = false;
            request = 0;
            return E::Register;
        }
        if (pc == 0xa3ffc && caller == 0x9bd30 && step == S::Name) {
            step = S::AcceptedName;
            return E::Test;
        }
        if (pc == 0xa411c && caller == 0x9bd30 && step == S::AcceptedName)
            step = S::Testing;
        if (pc == 0x79610 && caller == 0x795c0 && controlled) {
            if (step == S::Testing) {
                step = S::Fighting;
                return E::Control;
            }
            if (step == S::Launch || garageTest()) {
                if (revision == 11) {
                    const bool test = garageTest();
                    resume();
                    garageRoundTrip = test;
                } else clear();
                return E::Control;
            }
        }
        const bool nest = pc == 0x8aa14 && caller == 0x8ab58;
        if (nest && step == S::Fighting) {
            resume();
            return E::Garage;
        }
        if (revision != 10) {
            // A US 1.1 card load reaches the same confirmed launch and
            // sector list as 1.0. No other garage job is shared.
            const auto& test = Plan::menus[Plan::testStart-1];
            if (step == S::Idle && pc == test.pc && caller == test.caller) {
                outsidePilot = true;
                step = S::Menu;
                request = Plan::testStart;
                return E::Menu;
            }
            if (garageTest()) {
                for (const auto& exit : Plan::exits)
                    if (exit.pc == pc && exit.caller == caller) {
                        resume();
                        return E::Cancel;
                    }
            }
            // Nest also fires on the way back to the garage. Do not start
            // an unrelated compiler job that can outlive an immediate
            // re-entry. The campaign board restores normal discovery.
            if (step == S::Idle && (nest || (pc == 0x883e4 && caller == 0x883b8))) {
                outsidePilot = true;
                if (!nest) garageRoundTrip = false;
            }
            return E::None;
        }
        // Natural completion and failure skip the Select/Abort path.
        // The Nest transition alone is also seen on AC Test and New Game.
        // Only the results branch admits the extra 39 sectors. A state
        // restored in combat may never have seen the board or the launch.
        if (step != S::Idle) finishing = false;
        if (nest && step == S::Idle) finishing = true;
        if (pc == 0x8af74 && caller == 0x4c698 && finishing) {
            finishing = false;
            step = S::Menu;
            request = Plan::testReturn;
            return E::Results;
        }
        if (step == S::Reading || step == S::Accepted || step == S::Menu) {
            for (const auto& exit : Plan::exits)
                if (exit.pc == pc && exit.caller == caller) return cancel();
        }
        if (step == S::Idle || step == S::Menu || step == S::Name) {
            for (const auto& m : Plan::menus) {
                if (m.pc != pc || m.caller != caller) continue;
                if ((step == S::Menu && m.id == request) ||
                    (step == S::Name && m.id != 1)) return E::None;
                step = S::Menu;
                request = m.id;
                return E::Menu;
            }
        }
        if (pc == 0x883e4 && caller == 0x883b8) {
            if (latched != 255 || selected == 49 || !mission(selected)) return cancel();
            if (step == S::Reading && selected == request) return E::None;
            request = selected;
            step = S::Reading;
            return E::Briefing;
        }
        if (caller != 0x8a548 || (step != S::Reading && step != S::Accepted)) return E::None;
        if (pc == 0x8abc4) return cancel();
        if ((pc == 0x8a5b0 || pc == 0x8a640) && step == S::Reading) {
            if (selected != request || latched != request) return cancel();
            step = S::Accepted;
        }
        if (pc == 0x8a698 && step == S::Accepted) {
            // The paired finale may confirm 49 after displaying 48.
            if (selected != latched || (selected != request && !(request == 48 && selected == 49)))
                return cancel();
            request = selected;
            step = S::Launch;
            return E::Sortie;
        }
        return E::None;
    }
};
} // namespace AcPreload
