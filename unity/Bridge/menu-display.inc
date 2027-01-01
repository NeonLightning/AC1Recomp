// Keep the latest display and mode edits in one atomic snapshot. A pending
// size edit should hide stale dimensions but preserve the live shortcut mode.
static std::atomic<uint64_t> ac_display_revisions{0};
extern "C" int ac_menu_display(int *width, int *height) {
    if (!ac_window) return -1;
    const unsigned state=__atomic_load_n(&ac_window->presentation,__ATOMIC_ACQUIRE);
    if (!(state&3)) return -1;
    const uint64_t edits=ac_display_revisions.load(std::memory_order_acquire);
    const unsigned seen=state>>2, modeEdit=unsigned(edits>>32);
    // The 29-bit sequence wraps. Only a mode edit newer than the last
    // acknowledgement should take precedence over Unity's actual mode.
    const unsigned ahead=(modeEdit-seen)&0x1fffffffu;
    if (modeEdit && ahead && ahead<0x10000000u) return -1;
    const int mode=int(state&3)-1;
    if (!mode && width && height && seen==unsigned(edits)) ac_menu_viewport(width,height);
    return mode;
}

// Only explicit edits affect the launcher settings. A shortcut or a window
// drag changes the live label, without replacing the user's saved preset.
static void unity_display_change(int setting, int v) {
    if (!ac_io) return;
    const char* token = std::getenv("AC1_RETURN_FILE");
    if (!token) return;
    static int width=-1, aspect=-1, cap=-1, mouse=-1, mode=-1;
    static unsigned revision=0, mode_revision=0;
    if (setting==PSX_MENU_SESSION_WINDOW_SCALE) width=320*v;
    else if (setting==AcMenu::Aspect) aspect=v;
    else if (setting==AcMenu::Lock30) cap=v;
    else if (setting==AcMenu::MouseAimSensitivity) mouse=v;
    else if (setting==0) mode=v;
    else return;
    if (setting==0 || setting==PSX_MENU_SESSION_WINDOW_SCALE || setting==AcMenu::Aspect) {
        revision=revision%0x1fffffffu+1;
        if (!setting) mode_revision=revision;
    }
    const std::string path=std::string(token)+".video", temp=path+".tmp";
    if (auto* f=std::fopen(temp.c_str(),"w")) {
        int written=std::fprintf(f,"width=%d\naspect=%d\ncap=%d\nmouse=%d\n"
                                  "mode=%d\nrevision=%u\nmode_revision=%u\n",
                                  width,aspect,cap,mouse,mode,revision,mode_revision);
        if (std::fclose(f)!=0 || written<=0) return;
#ifdef _WIN32
        if (!MoveFileExA(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING)) return;
#else
        if (std::rename(temp.c_str(), path.c_str())!=0) return;
#endif
        ac_display_revisions.store((uint64_t(mode_revision)<<32)|revision,std::memory_order_release);
    }
}
extern "C" void ac_menu_fullscreen(int mode) { unity_display_change(0,mode); }
