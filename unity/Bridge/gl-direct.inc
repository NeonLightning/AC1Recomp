#include "frame-skip.h"
extern unsigned char *ac_begin_frame(void);
extern void ac_end_frame(void);
extern void ac_gl_movie_frame(unsigned char *out, const AC1Movie *movie);

// The optional present thread owns each submitted slot until the swap ends.
// Copy the scanout before the emulator reuses its decode buffer.
static AC1Movie ac_queued_movies[PT_MAX_SLOTS];
static unsigned char ac_movie_pixels[PT_MAX_SLOTS][AC1_BYTES];
static void ac_queue_movie(int slot) {
    if (slot < 0) return;
    AC1Movie *queued = &ac_queued_movies[slot];
    *queued = ac_gl_movie;
    if (ac_movie_valid(queued)) {
        memcpy(ac_movie_pixels[slot], queued->pixels, queued->width * queued->height * 4);
        queued->pixels = ac_movie_pixels[slot];
    }
}

// Keep the same row order and the same Unity write bank for both paths.
static void ac_gl_copy_rows(unsigned char *out, const unsigned char (*pixels)[AC1_WIDTH*4], int w, int h) {
    for (int i=0;i<h;i++) memcpy(out+i*w*4,pixels[h-i-1],w*4);
}
static void ac_gl_direct_read(unsigned char *out, int w, int h) {
    static unsigned char pixels[AC1_HEIGHT][AC1_WIDTH*4];
    glReadPixels(0,0,w,h,GL_BGRA,GL_UNSIGNED_BYTE,pixels);
    ac_gl_copy_rows(out,pixels,w,h);
}

#if defined(__linux__) && !defined(__ANDROID__) && !defined(_WIN32)
// The renderer loads the buffer entry points, including in quiet builds.
// Its debug image ring owns different buffers and may lag by a frame.
enum {
    AC_GL_PACK=0x88EB, AC_GL_PACK_BINDING=0x88ED, AC_GL_STREAM_READ=0x88E1,
    AC_GL_READ_ONLY=0x88B8, AC_GL_SIGNALED=0x911A, AC_GL_TIMEOUT=0x911B,
    AC_GL_SATISFIED=0x911C
};
typedef GLenum (APIENTRY *AcGlClientWait)(void *, GLbitfield, uint64_t);
static AcGlClientWait ac_gl_wait;
static GLuint ac_gl_pack;
static int ac_gl_pack_mode, ac_gl_pack_reported;

static void ac_gl_readback_close(void) {
    if (ac_gl_pack && p_glDeleteBuffers && s_ctx && SDL_GL_GetCurrentContext()==s_ctx)
        p_glDeleteBuffers(1,&ac_gl_pack);
    ac_gl_pack=0;
    ac_gl_wait=NULL;
    ac_gl_pack_mode=ac_gl_pack_reported=0;
}
static int ac_gl_pack_requested(void) {
    if (ac_gl_pack_mode) return ac_gl_pack_mode>0;
    const char *title=getenv("AC1_TITLE"), *mesh=getenv("AC1_MESH");
    const char *mode=getenv("AC1_GL_READBACK");
    ac_gl_pack_mode=-1;
    if (!title || (strcmp(title,"armored-core") && strcmp(title,"project-phantasma") &&
                   strcmp(title,"master-of-arena")) ||
        !getenv("AC1_FRAME_ID") ||
        (mesh && !strcmp(mesh,"1")) || (mode && (!strcmp(mode,"direct") || !strcmp(mode,"0"))))
        return 0;
    if (p_glGenBuffers && p_glDeleteBuffers && p_glBufferData && p_glMapBuffer &&
        p_glUnmapBuffer && p_glFenceSync && p_glDeleteSync)
        ac_gl_wait=(AcGlClientWait)SDL_GL_GetProcAddress("glClientWaitSync");
    ac_gl_pack_mode=1;
    return 1;
}

// One outstanding transfer, always consumed before this swap. Give up the
// CPU between nonblocking fence checks instead of spinning inside the driver.
static int ac_gl_pack_read(unsigned char *out, int w, int h) {
    if (!ac_gl_pack) {
        p_glGenBuffers(1,&ac_gl_pack);
        if (glGetError()!=GL_NO_ERROR || !ac_gl_pack) return 0;
        p_glBindBuffer(AC_GL_PACK,ac_gl_pack);
        if (glGetError()!=GL_NO_ERROR) return 0;
        p_glBufferData(AC_GL_PACK,AC1_BYTES,NULL,AC_GL_STREAM_READ);
    } else p_glBindBuffer(AC_GL_PACK,ac_gl_pack);
    if (glGetError()!=GL_NO_ERROR) return 0;
    glReadPixels(0,0,w,h,GL_BGRA,GL_UNSIGNED_BYTE,NULL);
    if (glGetError()!=GL_NO_ERROR) return 0;
    void *fence=p_glFenceSync(PT_SYNC_GPU_COMMANDS_COMPLETE,0);
    if (!fence) return 0;
    glFlush();
    uint64_t start=psx_host_mono_ms();
    GLenum status;
    for (unsigned poll=0;;poll++) {
        status=ac_gl_wait(fence,0,0);
        if (status!=AC_GL_TIMEOUT || poll>=313 || psx_host_mono_ms()-start>=25) break;
        psx_host_sleep_micros(80);
    }
    p_glDeleteSync(fence);
    if (glGetError()!=GL_NO_ERROR || (status!=AC_GL_SIGNALED && status!=AC_GL_SATISFIED))
        return 0;
    const unsigned char (*pixels)[AC1_WIDTH*4]=
        (const unsigned char (*)[AC1_WIDTH*4])p_glMapBuffer(AC_GL_PACK,AC_GL_READ_ONLY);
    if (!pixels) return 0;
    ac_gl_copy_rows(out,pixels,w,h);
    int valid=p_glUnmapBuffer(AC_GL_PACK);
    return glGetError()==GL_NO_ERROR && valid;
}

static void ac_gl_readback(unsigned char *out, int w, int h, int slot) {
    if (slot>=0 || s_pt_on || !s_ctx || SDL_GL_GetCurrentContext()!=s_ctx ||
        !p_glBindBuffer || !ac_gl_pack_requested()) {
        ac_gl_direct_read(out,w,h);
        return;
    }
    // Both destinations are tightly packed. The 3840-byte row fits every
    // GL pack alignment. Preserve external pixel-store state and bindings.
    GLint previous=0, row=0, rows=0, cols=0;
    glGetIntegerv(AC_GL_PACK_BINDING,&previous);
    glGetIntegerv(GL_PACK_ROW_LENGTH,&row);
    glGetIntegerv(GL_PACK_SKIP_ROWS,&rows);
    glGetIntegerv(GL_PACK_SKIP_PIXELS,&cols);
    if (row) glPixelStorei(GL_PACK_ROW_LENGTH,0);
    if (rows) glPixelStorei(GL_PACK_SKIP_ROWS,0);
    if (cols) glPixelStorei(GL_PACK_SKIP_PIXELS,0);
    int ready=0;
    if (ac_gl_wait && glGetError()==GL_NO_ERROR) {
        ready=ac_gl_pack_read(out,w,h);
        if (!ready) {
            // Retire a failed buffer for this context. Even an unmap error
            // replaces every byte with a fresh direct read before publication.
            ac_gl_readback_close();
            ac_gl_pack_mode=1;
        }
    }
    if (ready && !ac_gl_pack_reported) {
        fprintf(stdout,"AC1Unity: OpenGL same-frame PBO enabled\n");
        ac_gl_pack_reported=1;
    }
    if (!ready) {
        if (!ac_gl_wait && ac_gl_pack_reported!=-1) {
            fprintf(stdout,"AC1Unity: OpenGL same-frame PBO unavailable, using direct readback\n");
            ac_gl_pack_reported=-1;
        }
        p_glBindBuffer(AC_GL_PACK,0);
        ac_gl_direct_read(out,w,h);
    }
    p_glBindBuffer(AC_GL_PACK,(GLuint)previous);
    if (row) glPixelStorei(GL_PACK_ROW_LENGTH,row);
    if (rows) glPixelStorei(GL_PACK_SKIP_ROWS,rows);
    if (cols) glPixelStorei(GL_PACK_SKIP_PIXELS,cols);
}
#else
static void ac_gl_readback_close(void) {}
static void ac_gl_readback(unsigned char *out, int w, int h, int slot) {
    (void)slot;
    ac_gl_direct_read(out,w,h);
}
#endif

static void ac_gl_capture(int slot) {
    unsigned char *out=ac_begin_frame();
    if (!out) return;
    const AC1Movie *movie = slot < 0 ? &ac_gl_movie : &ac_queued_movies[slot];
    if (ac_movie_valid(movie)) {
        ac_gl_movie_frame(out, movie);
        ac_end_frame();
        return;
    }
    int w=0,h=0;
    SDL_GetWindowSizeInPixels(s_win,&w,&h);
    if (w!=960 || h!=540) return;
    ac_gl_readback(out,w,h,slot);
    ac_note_picture();
    ac_end_frame();
}
