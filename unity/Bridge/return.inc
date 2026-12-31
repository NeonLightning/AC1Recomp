// Unity only, on the emulation thread. Returning to the Nest has no
// mission serial. Send a short-lived *display hint*, never a loading
// request. Neither disk reads nor CPU/audio pacing depend on this state.
struct UnityMenuReturn {
    // The game calls Income from here, then returns to this same PC.
    // Let the player read it for as long as needed, outside the timeout.
    static constexpr uint32_t incomeDone=0x4c698;
    bool inIncome=false;
    bool acLive=false, projectLive=false, projectInterrupted=false;
    unsigned sequence=0;
    uint64_t until=0;

    void reset() {
        inIncome=false;
        acLive=projectLive=projectInterrupted=false;
        until=0;
    }
    void begin() {
        if (until || inIncome) return; // Nest and Results can identify the same exit.
        projectInterrupted=projectLive;
        acLive=projectLive=false;
        sequence=sequence%65535u+1u;
        until=SDL_GetTicks()+11000u;
    }
    void acResume(uint32_t caller) {
        if (!inIncome || caller!=incomeDone) return;
        reset();
        begin();
    }
    void acTick(uint32_t caller) {
        // Also cover a slot restored inside combat and the v1.1 campaign.
        // Use the two normal layout checks without enabling Target Assist.
        if (caller!=0x795c0 || acLive || !g_psx_ram) return;
        const auto& layout=AcHardLock::ac1_mission;
        acLive=AcHardLock::Session::overlay_valid(layout,g_psx_ram) &&
               AcHardLock::Session::can_lock_now(layout,g_psx_ram);
        if (acLive) {
            inIncome=false;
            until=0;
        }
    }
    void acEvent(AcPreload::Event event,uint32_t pc,uint32_t caller,unsigned request) {
        using E=AcPreload::Event;
        if (pc==0x8af74 && caller==incomeDone &&
            (acLive || (until && !projectInterrupted) || event==E::Results)) {
            reset();
            inIncome=true;
        } else if (event==E::Control) {
            reset();
            acLive=true;
        } else if (event==E::Garage || (event==E::Results && request==AcPreload::Plan::testReturn) ||
                   (acLive && ((pc==0x8aa14 && caller==0x8ab58) ||
                               (event==E::Menu && request==AcPreload::Plan::testReturn)))) {
            begin();
        } else if (event==E::Cancel || event==E::Register || event==E::Test ||
                   event==E::Briefing || event==E::Sortie ||
                   (event==E::Menu && request==AcPreload::Plan::testStart)) {
            reset();
        }
    }
    void projectControl(bool mission,uint64_t word) {
        reset();
        // Validated mission overlay at the first control tick. Request
        // zero is A.C. Test. Arena uses a different overlay and route.
        projectLive=mission && (word>>32) && ((word>>22)&63u)<=17u && !(word&(1ull<<30));
    }
    void projectTick() {
        // A temporary actor reset can invalidate a live mission layout.
        // A later, verified tick in that same mission re-arms the check.
        // Never infer an unobserved campaign from an arbitrary save.
        if (!projectInterrupted || !g_psx_ram ||
            !AcHardLock::Session::overlay_valid(AcHardLock::pp_mission,g_psx_ram)) return;
        reset();
        projectLive=true;
    }
    uint32_t hint() {
        if (!acLive && !projectLive && !until && !inIncome) return 0;
        if (!ac_preload_revision || !g_psx_ram || sio1_link_active || psx_netplay_active()) {
            reset();
            return 0;
        }
        // A new genuine loading visit always wins. Do not infer a PP exit
        // from low AP, an open pause menu, camera mode, or input focus.
        if (AcPreload::loadingStatus()) {
            reset();
            return 0;
        }
        if (projectLive && !AcHardLock::Session::overlay_valid(AcHardLock::pp_mission,g_psx_ram)) {
            if (AcHardLock::Session::overlay_valid(AcHardLock::pp_arena,g_psx_ram)) reset();
            else begin();
        }
        if (!until) return 0;
        if (SDL_GetTicks()>=until) { until=0; return 0; }
        // Every real module sample has a nonzero visit in the *high*
        // 32 bits. Old clients already ignore visit zero.
        return 0x52430000u|sequence;
    }
};
static UnityMenuReturn unity_menu_return;

#if defined(__linux__) && defined(PSX_COMBAT_WAIT) && defined(PSX_HAVE_VULKAN) && defined(PSX_NO_DEBUG_TOOLS)
// Vulkan asks only on the game thread, before a self-copy. Match current
// RAM as well as the verified disc. Handles restores directly into combat.
extern "C" int ac_pp_draws_combat(void) {
    if (ac_preload_revision!=AcPreload::Combat::pp || !g_psx_ram ||
        sio1_link_active || psx_netplay_active() || AcPreload::loadingStatus()) return 0;
    const auto valid=[](const AcHardLock::Layout& layout) {
        using Session=AcHardLock::Session;
        return Session::overlay_valid(layout,g_psx_ram) &&
               Session::is_p1_active(layout,g_psx_ram) &&
               Session::can_lock_now(layout,g_psx_ram);
    };
    return valid(AcHardLock::pp_mission) || valid(AcHardLock::pp_arena);
}
#endif
