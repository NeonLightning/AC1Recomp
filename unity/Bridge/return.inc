// Unity only. Nest returns and US 1.1 campaign launches have no reader
// serial. Send a display hint on the idle module channel. Neither disk
// reads nor CPU/audio pacing depend on this state.
struct UnityMenuReturn {
    // The game calls Income from here, then returns to this same PC.
    // Let the player read it for as long as needed, outside the timeout.
    static constexpr uint32_t incomeDone=0x4c698;
    bool inIncome=false;
    bool acLive=false, projectLive=false, projectInterrupted=false;
    unsigned sequence=0;
    unsigned deployment=0;
    bool accepted=false;
    uint64_t until=0;

    void reset() {
        inIncome=false;
        deployment=0;
        accepted=false;
        acLive=projectLive=projectInterrupted=false;
        until=0;
    }
    void begin() {
        if (until || inIncome) return; // Nest and Results can identify the same exit.
        deployment=0;
        accepted=false;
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
        // Use the HUD's combat gate for both controller families.
        // A live AC Test restored from disk has no preceding Control event.
        if (caller!=0x795c0 || acLive || !g_psx_ram) return;
        const auto& layout=AcHardLock::ac1_mission;
        if (AcPresentation::combat_scene(layout,g_psx_ram) &&
            AcHardLock::Session::can_lock_now(layout,g_psx_ram)) {
            reset();
            acLive=true;
        }
    }
    // Mirror only the board guards in Signals::observe. No synthetic
    // Sortie, drive dispatch, build or fast-load request on the reprint.
    void observeDeployment(uint32_t pc,uint32_t caller,unsigned selected,unsigned latched) {
        if (pc==0x883e4 && caller==0x883b8) {
            reset();
            if (latched==255 && selected!=49 && AcPreload::mission(selected))
                deployment=selected;
            return;
        }
        if (!deployment) return;
        if ((pc==0x8abc4 && caller==0x8a548) || (pc==0x8aa14 && caller==0x8ab58)) {
            reset();
            return;
        }
        if (until) return; // Repeated launch callbacks belong to one visit.
        for (const auto& exit:AcPreload::Plan::exits) {
            if (pc==exit.pc && caller==exit.caller) { reset(); return; }
        }
        if (caller!=0x8a548) return;
        if (!accepted && (pc==0x8a5b0 || pc==0x8a640)) {
            if (selected!=deployment || latched!=deployment) { reset(); return; }
            accepted=true;
        }
        if (pc!=0x8a698) return;
        if (!accepted || latched!=selected ||
            (selected!=deployment && !(deployment==48 && selected==49))) {
            reset();
            return;
        }
        deployment=selected;
        sequence=sequence%1023u+1u;
        // The caption itself controls visibility. Allow a slow first load,
        // with a safety timeout if neither control nor a menu ever returns.
        until=SDL_GetTicks()+60000u;
    }
    void acEvent(AcPreload::Event event,uint32_t pc,uint32_t caller,unsigned request,
                 unsigned selected=255,unsigned latched=255) {
        using E=AcPreload::Event;
        if (ac_preload_revision==11 && event==E::None)
            observeDeployment(pc,caller,selected,latched);
        if (pc==0x8af74 && caller==incomeDone &&
            (acLive || (until && !deployment && !projectInterrupted) || event==E::Results)) {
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
        if (!acLive && !projectLive && !until && !inIncome && !deployment) return 0;
        if (!ac_preload_revision || (deployment && ac_preload_revision!=11) ||
            !g_psx_ram || sio1_link_active || psx_netplay_active()) {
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
        if (SDL_GetTicks()>=until) {
            if (deployment) reset();
            else until=0;
            return 0;
        }
        // Real module samples have a nonzero visit in the high 32 bits.
        // MS uses ten sequence bits and a six-bit request. Older clients
        // only recognize RC (the original return hint).
        if (deployment) return 0x4d530000u|(sequence<<6)|deployment;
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
