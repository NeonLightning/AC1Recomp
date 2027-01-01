#include "offscreen.h"
#include "frame-wait.h"
#include "frame-skip.h"
#define AC1_UNITY_FRAME_SKIP 1

// The emulation thread grants permission for one scheduled presentation.
// OpenGL carries that decision in the queued command. Its rendering thread
// never reads the game state or the live menu directly.
static thread_local AcSkipTiming ac_timing{};
static std::atomic<uint64_t> ac_completed_at{0};
static std::atomic<bool> ac_watch_completion{false};
extern "C" AcSkipTiming ac_skip_timing(void) { return ac_timing; }
extern "C" void ac_note_picture(void) {
    if (ac_watch_completion.load(std::memory_order_relaxed))
        ac_completed_at.store(SDL_GetPerformanceCounter(),std::memory_order_release);
}
extern "C" uint64_t ac_last_picture(void) {
    return ac_completed_at.load(std::memory_order_acquire);
}
// Aggregate counters are enough to confirm the switch actually fired.
// No trace files, per-frame logging or extra framebuffer comparisons.
static std::atomic<unsigned> ac_skip_counts[2][4]{};
extern "C" void ac_skip_event(AcSkipEvent event, int turbo) {
    ac_skip_counts[!!turbo][event].fetch_add(1,std::memory_order_relaxed);
}
static void ac_skip_summary() {
    for (int i=0;i<2;++i) {
        auto& row=ac_skip_counts[i];
        unsigned total=row[AC_SKIP_SCHEDULED].exchange(0);
        if (total)
            std::fprintf(stdout,"AC1 dynamic frames: mode=%s scheduled=%u unread=%u reused=%u late=%u\n",
                         i?"turbo":"normal",total,row[AC_SKIP_UNREAD].exchange(0),
                         row[AC_SKIP_VULKAN].exchange(0),row[AC_SKIP_GL].exchange(0));
    }
}
struct AcTimingScope {
    ~AcTimingScope() { ac_timing = {}; }
};
static AC1Channel *ac_io;
static AC1WindowChannel *ac_window;
static bool ac_active=true;
static bool ac_relative_aim=false;
static bool ac_combat_active=false;
static int ac_aim_buttons=0;
static Uint64 ac_aim_click_until[3]={};
static int ac_aim_x=0, ac_aim_y=0;
static Uint64 ac_aim_time=0;

// These SDL driver hooks belong to the statically linked SDL3 pinned in
// deps.manifest. Feed its own state cache as well as its event queue.
extern "C" {
bool SDL_SetKeyboardFocus(SDL_Window*);
bool SDL_SendKeyboardKey(Uint64,SDL_KeyboardID,int,SDL_Scancode,bool);
void SDL_SendMouseMotion(Uint64,SDL_Window*,SDL_MouseID,bool,float,float);
void SDL_SendMouseButton(Uint64,SDL_Window*,SDL_MouseID,Uint8,bool);
void SDL_SendMouseWheel(Uint64,SDL_Window*,SDL_MouseID,float,float,SDL_MouseWheelDirection);
}

static void ac_clear_aim_buttons() {
    ac_aim_buttons=0;
    for (auto& until:ac_aim_click_until) until=0;
}
static void ac_set_combat(bool active) {
    if (!ac_io) return;
    if (active!=ac_combat_active) {
        ac_combat_active=active;
        __atomic_store_n(&ac_io->combat,active?1:0,__ATOMIC_RELEASE);
    }
    if (!active) {
        ac_clear_aim_buttons();
        ac_aim_x=ac_aim_y=0;
    }
}
static void ac_attach() {
    const char *id=getenv("AC1_FRAME_ID");
    if (!id || !getenv("AC1_UNITY_RENDER_CHILD")) return;
    void *address=ac_map_channel(id);
    if (!address) return;
    ac_io=static_cast<AC1Channel*>(address);
    ac_window=ac_window_enabled() ? static_cast<AC1WindowChannel*>(address) : nullptr;
    ac_accept_frame_wake(ac_io);
#if defined(__linux__) && defined(__x86_64__)
    if (__atomic_load_n(&ac_io->frame_wake,__ATOMIC_ACQUIRE)==AC_FRAME_WAKE)
        std::fprintf(stdout,"AC1Unity: frame wake enabled\n");
#endif
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
    __atomic_store_n(&ac_io->frames.state,AC1_IDLE,__ATOMIC_RELEASE);
}
// The streamed pause menu and its normalized pointer span Unity's visible
// window. Its dimensions change independently of the hidden game drawable.
extern "C" void ac_menu_viewport(int *w,int *h) {
    if (!ac_window) return;
    const unsigned size=__atomic_load_n(&ac_window->viewport,__ATOMIC_ACQUIRE);
    const int width=size>>16,height=size&65535;
    if (!ac_window_valid(width,height)) return;
    *w=width;
    *h=height;
}
// Only the main SDL thread resizes the hidden drawable. Unity is the
// authority for its actual pixel size. Never resize the user's window here.
static void ac_update_drawable() {
    static unsigned applied=0;
    static Uint64 retryAt=0;
    unsigned packed=ac_window_request(ac_window);
    if (!packed || (packed==applied && (!retryAt || SDL_GetTicks()<retryAt))) return;
    int w=packed>>16,h=packed&65535;
    if (!ac_window_valid(w,h)) return;
    applied=packed;
    retryAt=0;
    if (SDL_GetWindowFlags(sdl_window)&SDL_WINDOW_VULKAN) return;
    int x=0,y=0;
    SDL_GetWindowSizeInPixels(sdl_window,&x,&y);
    if (x==w && y==h) return;
    // A failed Windows commit must leave the old drawable usable.
    if (!ac_window_commit(ac_window,w,h)) {
        std::fprintf(stderr,"AC1Unity: insufficient output memory for %dx%d\n",w,h);
        retryAt=SDL_GetTicks()+2000;
        return;
    }
    const bool held=rt_held()!=0;
    rt_acquire("window_size");
    if (!SDL_SetWindowSize(sdl_window,w,h)) {
        std::fprintf(stderr,"AC1Unity: cannot resize hidden window to %dx%d: %s\n",w,h,SDL_GetError());
        retryAt=SDL_GetTicks()+2000;
    }
    if (!held) rt_release();
}
static void ac_input() {
    if (!ac_io || !sdl_window) return;
    ac_update_drawable();
    static const SDL_Scancode keys[]={
#define AC_KEY(k) SDL_SCANCODE_##k
        AC_KEY(UP),AC_KEY(DOWN),AC_KEY(LEFT),AC_KEY(RIGHT),
        AC_KEY(A),AC_KEY(S),AC_KEY(X),AC_KEY(Z),AC_KEY(Q),AC_KEY(E),AC_KEY(W),AC_KEY(R),
        AC_KEY(T),AC_KEY(Y),AC_KEY(RETURN),AC_KEY(RSHIFT),AC_KEY(F10),AC_KEY(BACKSPACE),
        AC_KEY(SPACE),AC_KEY(TAB),AC_KEY(LSHIFT),AC_KEY(LCTRL),AC_KEY(LALT),AC_KEY(RCTRL),
        AC_KEY(F1),AC_KEY(F2),AC_KEY(F3),AC_KEY(F4),AC_KEY(F5),AC_KEY(F6),
        AC_KEY(F7),AC_KEY(F8),AC_KEY(F9),AC_KEY(PERIOD),AC_KEY(F11),AC_KEY(F12),
        AC_KEY(B),AC_KEY(C),AC_KEY(D),AC_KEY(F),AC_KEY(G),AC_KEY(H),AC_KEY(I),AC_KEY(J),
        AC_KEY(K),AC_KEY(L),AC_KEY(M),AC_KEY(N),AC_KEY(O),AC_KEY(P),AC_KEY(U),AC_KEY(V),
        AC_KEY(0),AC_KEY(1),AC_KEY(2),AC_KEY(3),AC_KEY(4),AC_KEY(5),AC_KEY(6),AC_KEY(7),
        AC_KEY(8),AC_KEY(9),AC_KEY(MINUS),AC_KEY(EQUALS)
#undef AC_KEY
    };
    static_assert(sizeof(keys)/sizeof(keys[0])==64);
    static Uint64 old=0;
    static int buttons=0;
    static int pointer_x=-1,pointer_y=-1;
    int motion_x=0, motion_y=0;
    bool moved=false;
    unsigned tail=__atomic_load_n(&ac_io->tail,__ATOMIC_RELAXED);
    const unsigned end=__atomic_load_n(&ac_io->head,__ATOMIC_ACQUIRE);
    while (tail!=end) {
        const auto *p=ac_io->input[tail%AC1_QUEUE_SIZE];
        Uint64 mask;
        memcpy(&mask,p,8);
        ac_active=!(p[12]&64);
        if (!ac_active) mask=0;
        if (ac_active && SDL_GetKeyboardFocus()!=sdl_window) SDL_SetKeyboardFocus(sdl_window);
        for (int i=0;i<64;i++) if ((old^mask)&(1ULL<<i))
            SDL_SendKeyboardKey(0,0,0,keys[i],!!(mask&(1ULL<<i)));
        old=mask;
        const int next=ac_active ? p[12]&35 : 0;
        ac_relative_aim=ac_active && ac_relative_pointer(p);
        if (ac_relative_aim) {
            pointer_x=pointer_y=-1;
            if (ac_combat_active) {
                ac_aim_buttons=next;
                const int rising=next & ~buttons;
                const int bits[]={1,2,32};
                // SIO may sample after several host input polls. Hold a short
                // click across those polls so a fast press cannot vanish.
                for (int i=0;i<3;++i)
                    if (rising&bits[i]) ac_aim_click_until[i]=SDL_GetTicks()+100;
            } else ac_clear_aim_buttons();
            int x=p[8]+256*(p[9]&0x7f), y=p[10]+256*p[11];
            if (x&0x4000) x-=0x8000;
            if (y&0x8000) y-=0x10000;
            if (x || y) {
                motion_x=std::clamp(motion_x+x,-127,127);
                motion_y=std::clamp(motion_y+y,-127,127);
                moved=true;
                SDL_SendMouseMotion(0,sdl_window,0,true,x,y);
            }
        } else {
            ac_clear_aim_buttons();
            ac_aim_x=ac_aim_y=motion_x=motion_y=0;
            moved=false;
            if (!ac_active) pointer_x=pointer_y=-1;
            const int px=p[8]+256*p[9], py=p[10]+256*p[11];
            // Resizing GL changes SDL's pixel coordinates for a stationary
            // pointer. Do not let that synthetic hover steal key/pad focus.
            if (ac_active && (px!=pointer_x || py!=pointer_y || next!=buttons || p[13])) {
                // The wire position is normalized to 960x540. SDL checks
                // absolute events against logical window bounds (not pixels).
                int w=0,h=0;
                if (SDL_GetWindowSize(sdl_window,&w,&h) && w>0 && h>0) {
                    pointer_x=px;
                    pointer_y=py;
                    const float x=px*w/960.f;
                    const float y=py*h/540.f;
                    SDL_SendMouseMotion(0,sdl_window,0,false,x,y);
                }
            }
        }
        for(int b=1;b<=3;b++) {
            int bit=b==1?1:b==2?32:2;
            if ((next^buttons)&bit) SDL_SendMouseButton(0,sdl_window,0,b,!!(next&bit));
        }
        buttons=next;
        if (ac_active && p[13]) SDL_SendMouseWheel(0,sdl_window,0,0,p[13]==1?1:-1,SDL_MOUSEWHEEL_NORMAL);
        if (!ac_active && SDL_GetKeyboardFocus()==sdl_window) SDL_SetKeyboardFocus(nullptr);
        __atomic_store_n(&ac_io->tail,++tail,__ATOMIC_RELEASE);
    }
    if (moved && ac_relative_aim) {
        ac_aim_x=motion_x;
        ac_aim_y=motion_y;
        ac_aim_time=SDL_GetTicks();
    }
}
static bool ac_poll(SDL_Event *ev) {
    // The render host may already be gone and the input queue full. Give
    // its close request to the same game-thread code that flushes saves.
    static bool sent_close=false;
    if (!sent_close && ac_close_pending(ac_io)) {
        sent_close=true;
        *ev={};
        ev->type=SDL_EVENT_QUIT;
        return true;
    }
    ac_input();
    return SDL_PollEvent(ev);
}
extern "C" unsigned char *ac_begin_frame() {
    if (!ac_io) return nullptr;
    auto &f=ac_io->frames;
    int s=__atomic_load_n(&f.state,__ATOMIC_ACQUIRE);
    if (s!=AC1_WRITE0 && s!=AC1_WRITE1 && s!=AC1_MESH0 && s!=AC1_MESH1) return nullptr;
    int bank = s==AC1_WRITE1 || s==AC1_MESH1;
    f.scene[bank].count=0;
    return f.pixels[bank];
}
// A small software or GL drawable can differ from the requested window
// during a transition. Publish only a complete frame at the observed size.
extern "C" unsigned char *ac_window_frame(unsigned char *out,int w,int h) {
    if (!out || !ac_window_valid(w,h)) return nullptr;
    if (!ac_window || !ac_window_request(ac_window))
        return w==AC1_WIDTH && h==AC1_HEIGHT ? out : nullptr;
    const int bank=out==ac_io->frames.pixels[1];
    if (out!=ac_io->frames.pixels[bank]) return nullptr;
    static thread_local unsigned previous=0;
    const unsigned packed=(unsigned)w<<16 | (unsigned)h;
    if (previous!=packed) {
        if (!ac_window_commit(ac_window,w,h)) return nullptr;
        previous=packed;
        std::fprintf(stdout,"AC1Unity: window frame %dx%d\n",w,h);
    }
    ac_window_format(&ac_io->frames.scene[bank],w,h);
    return ac_window->pixels[bank];
}
extern "C" void ac_gl_movie_frame(unsigned char *out, const AC1Movie *movie) {
    auto &frames=ac_io->frames;
    ac_copy_movie(&frames, out==frames.pixels[1], movie);
}
#if defined(__linux__) && defined(__x86_64__)
extern "C" void ac_wake_channel(AC1Frames *frames) {
    // Both Vulkan and the input path map a complete AC1Channel.
    ac_notify_frame(reinterpret_cast<AC1Channel*>(frames));
}
#endif
extern "C" void ac_end_frame() {
    __atomic_store_n(&ac_io->frames.state,AC1_READY,__ATOMIC_RELEASE);
    ac_notify_frame(ac_io);
}
static void ac_software(SDL_Renderer *renderer) {
    unsigned char *out=ac_begin_frame();
    if (!out) return;
    SDL_Surface *s=SDL_RenderReadPixels(renderer,nullptr);
    if (!s) return;
    int w=AC1_WIDTH,h=AC1_HEIGHT;
    if (ac_window_request(ac_window)) SDL_GetWindowSizeInPixels(sdl_window,&w,&h);
    out=ac_window_frame(out,w,h);
    SDL_Surface *target=out ? SDL_CreateSurfaceFrom(w,h,SDL_PIXELFORMAT_BGRA32,out,w*4) : nullptr;
    if (target && SDL_BlitSurfaceScaled(s,nullptr,target,nullptr,SDL_SCALEMODE_LINEAR)) ac_end_frame();
    SDL_DestroySurface(target);
    SDL_DestroySurface(s);
}
