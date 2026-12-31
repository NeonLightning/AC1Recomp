// Standalone. No game data, controller injection, clocks or display required.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include "../psxrecomp/runtime/src/ac_preload_signals.hpp"

static uint64_t now, loading;
static uint8_t stub;
static uint8_t* g_psx_ram=&stub;
static unsigned ac_preload_revision=10;
static bool sio1_link_active=false, netplay=false, live=false, arena=false;
static uint64_t SDL_GetTicks() { return now; }
static bool psx_netplay_active() { return netplay; }
namespace AcPreload {
    static uint64_t loadingStatus() { return loading; }
}
namespace AcHardLock {
    enum Layout { ac1_mission, pp_mission, pp_arena };
    struct Session {
        static bool overlay_valid(Layout id,uint8_t*) { return id==pp_arena ? arena : live; }
        static bool can_lock_now(Layout,uint8_t*) { return live; }
    };
}
#include "../unity/Bridge/return.inc"

int main() {
    using E=AcPreload::Event;
    auto& state=unity_menu_return;
    auto enter=[&] {state.acEvent(E::None,0x8af74,0x4c698,0);};
    auto finish=[&] {state.acResume(0x4c698);};
    auto nest=[&] {state.acEvent(E::None,0x8aa14,0x8ab58,0);};
    auto run=[&](unsigned revision) {
        ac_preload_revision=revision;
        state.reset();
        // A matched epilogue alone cannot arm anything.
        enter();
        finish();
        assert(!state.hint());
        live=true;
        state.acTick(0x795c0);
        nest();
        auto first=state.hint();
        assert((first>>16)==0x5243 && (first&0xffff));
        now+=934;
        enter();
        assert(!state.hint());
        now+=240000;
        state.acResume(0x4c690);
        assert(!state.hint());
        finish();
        auto next=state.hint();
        assert(next && next!=first);
        now+=10999;
        finish();
        assert(state.hint()==next);
        ++now;
        assert(!state.hint());
        finish();
        assert(!state.hint());
        // Control, a new load, a restore, and either multiplayer mode
        // all retire the pending cue. Do not replay it on a new screen.
        for (int i=0;i<6;i++) {
            state.reset();
            state.acEvent(E::Control,0,0,0);
            enter();
            assert(!state.hint());
            switch(i) {
                case 0: state.acEvent(E::Control,0,0,0); break;
                case 1: loading=1ull<<32; break;
                case 2: state.reset(); break;
                case 3: sio1_link_active=true; break;
                case 4: netplay=true; break;
                case 5: g_psx_ram=nullptr; break;
            }
            assert(!state.hint());
            loading=0;
            sio1_link_active=netplay=false;
            g_psx_ram=&stub;
            finish();
            assert(!state.hint());
        }
        state.reset();
        state.acEvent(E::Garage,0,0,0);
        assert(state.hint());
        state.reset();
        state.acEvent(E::Results,0x8af74,0x4c698,AcPreload::Plan::testReturn);
        assert(!state.hint());
        finish();
        assert(state.hint());
        live=false;
    };
    run(10);
    run(11);
    state.reset();
    ac_preload_revision=12;
    const uint64_t mission=(1ull<<32)|(2ull<<22);
    state.projectControl(false,mission);
    assert(!state.hint());
    state.projectControl(true,mission);
    live=true;
    assert(!state.hint());
    live=false;
    assert(state.hint());
    live=true;
    state.projectTick();
    assert(!state.hint());
    arena=true;
    live=false;
    assert(!state.hint());
    std::puts("Unity return cue timing and invalidation passed");
}
