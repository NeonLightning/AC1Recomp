/* Optional local video replacement for OpenGL and Vulkan 24-bit scanouts. FFmpeg only
 * supplies pictures. The PSX still drives the clock, audio and transitions. */
#pragma once
#if defined(PSX_SDL3)
typedef struct AcMovieFrame {
    uint8_t *data;
    int w, h;
    SDL_AtomicInt ready;
} AcMovieFrame;
typedef struct AcMovie {
    int active, lba, shown, fps;
    uint64_t generation, epoch, origin;
    SDL_Thread *worker;
    SDL_AtomicInt stop, ended;
    AcMovieFrame ring[3];
    char path[4096];
    const char *format;
} AcMovie;
static AcMovie ac_movie;
static uint64_t ac_video_serial = 1ull << 63;

/* Keep FFmpeg and the guest clock on the same timeline. Lower-rate sources
 * repeat frames, so changing the output cadence never changes the duration. */
extern int ac_movie_output_fps(void);

static int ac_movie_read(SDL_IOStream *io, void *dst, size_t left) {
    uint8_t *p = dst;
    unsigned idle = 0;
    while (left && !SDL_GetAtomicInt(&ac_movie.stop)) {
#ifdef _WIN32
        // A full HD frame would request several MiB from ReadFile on each
        // refill. Limit individual Windows pipe reads, not the frame size.
        const size_t request = left > 65536 ? 65536 : left;
#else
        const size_t request = left;
#endif
        size_t n = SDL_ReadIO(io, p, request);
        if (!n) {
            if (SDL_GetIOStatus(io) != SDL_IO_STATUS_NOT_READY) return 0;
            /* A single RGBA frame spans many pipe reads. Sleeping a full
             * millisecond on every refill throttles HD video. Back off
             * only if FFmpeg stays idle, e.g. during decoder startup. */
            if (idle < 16) { ++idle; SDL_DelayNS(10000); }
            else SDL_Delay(1);
            continue;
        }
        idle = 0;
        p += n; left -= n;
    }
    return left == 0;
}

/* PAM carries the exact frame size without needing a separate ffprobe.
 * Limit the queue to three frames and never block the game for a decode. */
static int SDLCALL ac_movie_worker(void *unused) {
    (void)unused;
    char filter[32];
    snprintf(filter, sizeof filter, "fps=%d", ac_movie.fps);
    const char *args[] = {"ffmpeg", "-nostdin", "-v", "error", "-threads", "3",
        "-protocol_whitelist", "file", "-f", ac_movie.format, "-i", ac_movie.path,
        "-an", "-sn", "-dn", "-vf", filter, "-pix_fmt", "rgba",
        "-c:v", "pam", "-threads", "1", "-f", "image2pipe", "pipe:1", NULL};
#ifdef _WIN32
    /* Without CREATE_NO_WINDOW, Wine opens a console for FFmpeg and moves
     * focus off the game. Keep only its video pipe connected. */
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_Process *proc = NULL;
    if (props && SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, args) &&
        SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true) &&
        SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP))
        proc = SDL_CreateProcessWithProperties(props);
    if (props) SDL_DestroyProperties(props);
#else
    SDL_Process *proc = SDL_CreateProcess(args, true);
#endif
    SDL_IOStream *io = proc ? SDL_GetProcessOutput(proc) : NULL;
    int i = 0;
    if (!io) fprintf(stderr, "AC1 movies: FFmpeg unavailable: %s\n", SDL_GetError());
    while (io && !SDL_GetAtomicInt(&ac_movie.stop)) {
        AcMovieFrame *f = &ac_movie.ring[i%3];
        if (SDL_GetAtomicInt(&f->ready)) { SDL_Delay(2); continue; }
        char header[256]; size_t n = 0;
        while (n < sizeof(header)-1) {
            if (!ac_movie_read(io,header+n,1)) goto finished;
            ++n;
            if (n>=7 && !memcmp(header+n-7,"ENDHDR\n",7)) break;
        }
        header[n]=0;
        int w,h;
        if (sscanf(header,"P7\nWIDTH %d\nHEIGHT %d",&w,&h)!=2 ||
            !strstr(header,"DEPTH 4\nMAXVAL 255\n") || w<=0 || h<=0 ||
            w>4096 || h>4096 || w*h>4096*2160) break;
        size_t bytes = (size_t)w*h*4;
        if (w!=f->w || h!=f->h) {
            free(f->data); f->data = malloc(bytes);
            if (!f->data) break;
            f->w=w; f->h=h;
        }
        if (!ac_movie_read(io,f->data,bytes)) break;
        ++i;
        SDL_SetAtomicInt(&f->ready,1);
    }
finished:
    if (!i && !SDL_GetAtomicInt(&ac_movie.stop))
        fprintf(stderr,"AC1 movies: no usable frames from %s, using original\n",ac_movie.path);
    if (proc) {
        if (!SDL_WaitProcess(proc,false,NULL)) SDL_KillProcess(proc,true);
        SDL_DestroyProcess(proc);
    }
    SDL_SetAtomicInt(&ac_movie.ended,1);
    return 0;
}
static void ac_movie_stop(void) {
    if (!ac_movie.active) return;
    SDL_SetAtomicInt(&ac_movie.stop,1);
    if (ac_movie.worker) SDL_WaitThread(ac_movie.worker,NULL);
    for (int i=0;i<3;++i) free(ac_movie.ring[i].data);
    memset(&ac_movie,0,sizeof ac_movie);
}
static void ac_movie_start(const char *dir,FmvHdTimeline t) {
    ac_movie.active=1;
    ac_movie.lba=t.stream_lba;
    ac_movie.generation=t.stream_generation;
    ac_movie.epoch=t.epoch;
    ac_movie.origin=t.cycle;
    // Latch both rates for this stream. A live display change must never
    // reinterpret already queued frames or jump the movie clock.
    ac_movie.fps=ac_movie_output_fps();
    ac_movie.shown=-1;
    const char *ext[]={"mp4","webm"};
    // AC1 Undub moves the STR directory forward by 855 sectors. Prefer
    // exact filenames, then try the corresponding unmodified disc dump.
    int fallback = -1;
    switch (t.stream_lba) {
    case 131897: case 138204: case 144810: case 151868: case 156836:
    case 158787: case 168548: case 177257: case 193475:
        fallback = t.stream_lba - 855;
        break;
    }
    for (int attempt=0;attempt<(fallback < 0 ? 2 : 4);++attempt) {
        int i=attempt%2;
        int lba=attempt<2 ? t.stream_lba : fallback;
        int len=snprintf(ac_movie.path,sizeof ac_movie.path,"%s/%d.%s",dir,lba,ext[i]);
        if (len<0 || (size_t)len>=sizeof ac_movie.path) return;
        SDL_PathInfo info;
        if (!SDL_GetPathInfo(ac_movie.path,&info) || info.type!=SDL_PATHTYPE_FILE) continue;
        ac_movie.format=i?"matroska":"mov";
        ac_movie.worker=SDL_CreateThread(ac_movie_worker,"ac-movie",NULL);
        break;
    }
    char path[4096];
    int n=snprintf(path,sizeof path,"%s/movies.log",dir);
    if (n>0 && (size_t)n<sizeof path) {
        SDL_IOStream *out=SDL_IOFromFile(path,"ab");
        if (out) {
            char line[128];
            int count=snprintf(line,sizeof line,"%d.mp4 or %d.webm  %s\n",t.stream_lba,t.stream_lba,
                               ac_movie.worker?"decoder started":"original");
            SDL_WriteIO(out,line,(size_t)count);
            SDL_CloseIO(out);
        }
    }
}
static int ac_movie_lookup(FmvHdTimeline t,FmvHdImage *out) {
    extern int ac_menu_movies_enabled(void);
    const char *dir=getenv("AC1_VIDEO_DIR");
    if (!dir || !*dir) dir=getenv("AC1_VIDEO_ROOT");
    if (!ac_menu_movies_enabled()) { ac_movie_stop(); return 0; }
    if (!dir || !*dir || t.stream_lba<0) { ac_movie_stop(); return 0; }
    if (ac_movie.active && (t.stream_lba!=ac_movie.lba || t.stream_generation!=ac_movie.generation ||
        t.epoch!=ac_movie.epoch || t.cycle<ac_movie.origin)) ac_movie_stop();
    if (!ac_movie.active) ac_movie_start(dir,t);
    if (!ac_movie.worker) return 0;
    const int wanted = (int)((t.cycle-ac_movie.origin)/(33868800/ac_movie.fps));
    for (int i=0;i<2;++i) {
        const int next=ac_movie.shown+1;
        if (next>wanted || !SDL_GetAtomicInt(&ac_movie.ring[next%3].ready)) break;
        if (ac_movie.shown>=0) SDL_SetAtomicInt(&ac_movie.ring[ac_movie.shown%3].ready,0);
        ac_movie.shown=next;
        ++ac_video_serial;
        if (!next) fprintf(stdout,"AC1 movies: playing %s\n",ac_movie.path);
    }
    if (ac_movie.shown<0) return 0;
    if (wanted>ac_movie.shown && SDL_GetAtomicInt(&ac_movie.ended) &&
        !SDL_GetAtomicInt(&ac_movie.ring[(ac_movie.shown+1)%3].ready)) return 0;
    AcMovieFrame *shown=&ac_movie.ring[ac_movie.shown%3];
    *out=(FmvHdImage){shown->data,shown->w,shown->h,ac_video_serial};
    return 1;
}
#else
#define ac_movie_stop() ((void)0)
#define ac_movie_lookup(t,out) 0
#endif
