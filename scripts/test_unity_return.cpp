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
static bool tracked=false;
namespace AcHardLock {
    enum Layout { ac1_mission, pp_mission, pp_arena };
    struct Session {
        static bool overlay_valid(Layout id,uint8_t*) { return id==pp_arena ? arena : live && !(tracked && id==ac1_mission); }
        static bool can_lock_now(Layout,uint8_t*) { return live; }
    };
}
namespace AcPresentation {
    static bool combat_scene(AcHardLock::Layout id,uint8_t* ram) {
        return (tracked && id == AcHardLock::ac1_mission) || AcHardLock::Session::overlay_valid(id,ram);
    }
}
#include "../unity/Bridge/return.inc"

static void checkDeployments() {
    using E=AcPreload::Event;
    auto& view=unity_menu_return;
    AcPreload::Signals signals;
    ac_preload_revision=11;
    auto hit=[&](unsigned pc,unsigned caller,unsigned selected=255,unsigned latched=255) {
        const auto e=signals.observe(ac_preload_revision,pc,caller,selected,latched,false);
        if (ac_preload_revision==11) assert(e==E::None); // The reader stays idle.
        view.acEvent(e,pc,caller,signals.request,selected,latched);
    };
    auto brief=[&](unsigned id) {hit(0x883e4,0x883b8,id);};
    auto accept=[&](unsigned id) {hit(0x8a5b0,0x8a548,id,id);};
    auto launch=[&](unsigned id) {hit(0x8a698,0x8a548,id,id);};
    unsigned count=0,previous=0;
    for (const auto& m:AcPreload::Plan::missions) {
        const unsigned id=m.id,shown=id==49 ? 48 : id;
        brief(shown);
        assert(signals.allowReprintDiscovery() && !view.hint());
        if (count%2==0 || id==49) accept(shown);
        hit(0x8a640,0x8a548,id,id); // The paired final request may now be 49.
        assert(!view.hint());
        launch(id);
        const auto hint=view.hint();
        assert((hint>>16)==0x4d53 && (hint&0xffc0u) && (hint&63)==id && hint!=previous);
        previous=hint;
        launch(id);
        now+=12500;
        assert(view.hint()==hint && !signals.awaitingControl() && !loading);
        live=true;
        view.acTick(0x795c0);
        assert(!view.hint());
        live=false;
        ++count;
    }
    assert(count==47);
    view.reset();
    // A display request needs the row, independent latch and launch site.
    brief(49); accept(49); launch(49); assert(!view.hint());
    brief(16); accept(16); launch(16); assert(!view.hint());
    hit(0x883e4,0x883b8,30,30); accept(30); launch(30); assert(!view.hint());
    brief(30); launch(30); assert(!view.hint());
    brief(30); accept(32); launch(30); assert(!view.hint());
    brief(30); accept(30); hit(0x8a698,0x8a548,30,31); assert(!view.hint());
    brief(30); accept(30); launch(49); assert(!view.hint());
    brief(30); accept(30); hit(0x8a698,0x12345,30,30); assert(!view.hint());
    hit(0x8abc4,0x8a548); launch(30); assert(!view.hint());
    for (const auto& exit:AcPreload::Plan::exits) {
        brief(30); accept(30); hit(exit.pc,exit.caller); launch(30);
        assert(!view.hint());
    }
    for (unsigned i=0;i<10;++i) {
        brief(30); accept(30); launch(30);
        assert(view.hint() && view.hint()!=previous);
        previous=view.hint();
        switch (i) {
            case 0: hit(0x8abc4,0x8a548); break;
            case 1: brief(32); break;
            case 2: view.reset(); break;
            case 3: loading=1ull<<32; break;
            case 4: netplay=true; break;
            case 5: sio1_link_active=true; break;
            case 6: ac_preload_revision=10; break;
            case 7: g_psx_ram=nullptr; break;
            case 8: now+=60000; break;
            case 9: hit(0x8aa14,0x8ab58); break;
        }
        assert(!view.hint());
        ac_preload_revision=11;
        loading=0;
        netplay=sio1_link_active=false;
        g_psx_ram=&stub;
        assert(!view.hint());
    }
    ac_preload_revision=10;
    brief(30); accept(30); launch(30); assert(!view.hint());
    view.reset();
}

int main() {
    using E=AcPreload::Event;
    auto& state=unity_menu_return;
    auto enter=[&] {state.acEvent(E::None,0x8af74,0x4c698,0);};
    auto finish=[&] {state.acResume(0x4c698);};
    auto nest=[&] {state.acEvent(E::None,0x8aa14,0x8ab58,0);};
    auto run=[&](unsigned revision) {
        ac_preload_revision=revision;
        state.reset();
        // Restore a tank or quad directly into AC Test. No prior loader
        // visit or target-assist controller match is available.
        tracked=true;
        live=false;
        state.acTick(0x795c0);
        nest();
        assert(!state.hint());
        live=true;
        assert(!AcHardLock::Session::overlay_valid(AcHardLock::ac1_mission,g_psx_ram));
        state.acTick(0x795c4);
        nest();
        assert(!state.hint());
        state.acTick(0x795c0);
        nest();
        assert((state.hint()>>16)==0x5243);
        state.reset();
        tracked=live=false;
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
    checkDeployments();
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
