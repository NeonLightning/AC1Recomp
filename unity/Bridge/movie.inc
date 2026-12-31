// Only suspend geometry while verified 24-bit film sectors are advancing.
// This runs on the guest thread. Disc reads publish just a sector number.
// Keep the frame clock, drive, CPU, renderer, SPU and user options running.
#ifdef AC1_FMV_WINDOW
extern "C" unsigned ac_movie_cursor(unsigned*);
extern "C" int ac_opening_precision(int movie);
// A renderer may run on a separate thread. It must never read the
// guest-only precision flags or a partially reset stream directly.
static bool ac_opening_menu_idle();
static std::atomic<bool> ac_film_ready{false};
extern "C" int ac_unity_film_direct() {
    static const bool enabled=[] {
        const char *v=std::getenv("AC1_MOVIE_HANDOFF");
        return v && !std::strcmp(v,"1");
    }();
    if (!enabled || !ac_film_ready.load(std::memory_order_acquire)) return 0;
    std::lock_guard<std::mutex> lk(s_present_shot_mtx);
    return !s_present_shot_pending;
}
struct AcOpening {
    unsigned last=0, stale=0, frames=0, stream=0;
    bool blocked=false;

    void leave() {
        ac_film_ready.store(false,std::memory_order_release);
        if (frames) {
            ac_opening_precision(0);
            if (std::getenv("AC1_PRECACHE_STATS"))
                std::fprintf(stderr,"[Movie] geometry restored frames=%u active=%d\n",frames,pgxp_active());
        }
        frames=last=stale=stream=0;
        blocked=false;
    }
    void tick(bool quiet) {
        static const bool enabled=[] {
            const char* v=std::getenv("AC1_FMV_WINDOW");
            return !v || std::strcmp(v,"0");
        }();
        if (!enabled || !quiet || !ac_io ||
            !(ac_preload_revision==10 || ac_preload_revision==11 ||
              AcPreload::Combat::mapped(ac_preload_revision)) ||
            !gpu_display_is_depth24() || !mdec_recently_active(8) ||
            psx_selfcheck_input_locked() || psx_start_consumer_enabled() ||
            psx_host_ui_capture_active() || psx_host_pause_depth()) {
            if (last) leave();
            return;
        }
        unsigned track;
        const unsigned sector=ac_movie_cursor(&track);
        if (!sector || (last && (track!=stream || sector<last || sector-last>24u))) {
            leave();
            return;
        }
        if (!last) { last=sector; stream=track; return; }
        if (sector!=last) stale=0;
        else if (++stale>8u) { leave(); return; }
        if (!frames && sector==last) return;
        last=sector;
        // Projection or an unexpected GPU reset ends the optimisation in
        // the instruction that triggered it. Do not re-arm in that shot.
        if (frames && pgxp_active()) blocked=true;
        if (blocked || !ac_opening_precision(1)) {
            ac_film_ready.store(false,std::memory_order_release);
            if (frames) ac_opening_precision(0);
            frames=0;
            blocked=true;
            return;
        }
        ac_film_ready.store(!stream && ac_opening_menu_idle(),std::memory_order_release);
        if (!frames++ && std::getenv("AC1_PRECACHE_STATS"))
            std::fprintf(stderr,"[Movie] 24-bit %s revision=%u\n",stream ? "film" : "opening",ac_preload_revision);
    }
};
static AcOpening ac_opening;
static void ac_opening_reset() { ac_opening.leave(); }
#endif
