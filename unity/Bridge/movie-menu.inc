// Called exclusively on the guest thread. A registered provider can stay
// installed throughout the session. Only the known closed menu is idle.
// Runtime messages, pending snapshots and live pause/capture are also
// checked at the point of publication on the renderer.
static bool ac_opening_menu_idle() {
    if (sio1_link_active || psx_netplay_active() || psx_runtime_menu_is_open() ||
        psx_rewind_is_open()) return false;
    if (!psx_host_overlay_has_draw()) return true;
#if defined(PSX_MENU_HAS_DEFAULT_PROVIDER) && defined(RECOMP_LAUNCHER)
    return g_ovl_on && g_ovl && g_ovl==recomp_ui_psx_menu_provider() &&
           g_ovl->is_open && !ovl_open();
#else
    return false;
#endif
}
