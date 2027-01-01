"""Exercise the staged Unity GL capture with synthetic pixels and no GL context."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "unity"))
from prepare import patch


FIXTURE = r"""
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "offscreen.h"

#define PT_MAX_SLOTS 2
#define PT_SYNC_GPU_COMMANDS_COMPLETE 0x9117
#define APIENTRY
typedef unsigned GLenum, GLuint, GLbitfield;
typedef int GLint;
enum { GL_NO_ERROR, GL_BGRA, GL_UNSIGNED_BYTE, GL_PACK_ROW_LENGTH,
       GL_PACK_SKIP_ROWS, GL_PACK_SKIP_PIXELS, GL_PACK_ALIGNMENT };
#define PSXGL_READ_FRAMEBUFFER 0x8CA8
enum { GOOD, ZERO, BIND, ALLOC, READ, FENCE, WAIT, TIMEOUT, MAP, UNMAP, CORRUPT };
static AC1Movie ac_gl_movie;
static int s_win, s_pt_on, current=1;
static int busy, width=960, height=540, fault, pending, bound, row, rows, cols, mapped;
static int alignment=4, read_fbo, denied, requests, fail_read, during_resize;
static int growths, fail_alloc, extended;
static size_t capacity;
#define TEST_BYTES (1920*1080*4)
static size_t bytes(void) { return (size_t)width*height*4; }
static int ends, notes, movies, reads, direct, allocated, fences, freed;
static unsigned char raw[TEST_BYTES], outbuf[AC1_BYTES+16], packed[TEST_BYTES], windowbuf[TEST_BYTES+16];
static unsigned char *target(void) {
    return !extended && width==AC1_WIDTH && height==AC1_HEIGHT ? outbuf : windowbuf;
}
static unsigned char *ac_window_frame(unsigned char *out, int w, int h) {
    assert(out==outbuf && w==width && h==height && ac_window_valid(w,h));
    requests++;
    return denied ? NULL : target();
}
static unsigned char *ac_begin_frame(void) { return busy ? NULL : outbuf; }
static void ac_end_frame(void) { assert(!mapped && notes+movies==++ends); }
static void ac_note_picture(void) { notes++; }
static void ac_gl_movie_frame(unsigned char *out, const AC1Movie *m) {
    assert(out==outbuf && m->width==2 && m->height==1);
    memcpy(out,m->pixels,8);
    movies++;
}
static void SDL_GetWindowSizeInPixels(int win, int *w, int *h) {
    assert(win==s_win);
    *w=width; *h=height;
}
static void *grow(void *p, size_t n) {
    assert(n==bytes());
    if (fail_alloc) return NULL;
    growths++;
    return realloc(p,n);
}
static GLenum glGetError(void) { int e=pending; pending=0; return e; }
static void glGetIntegerv(GLenum key, GLint *out) {
    switch (key) {
        case 0x88ED: *out=bound; break;
        case 0x8CAA: *out=read_fbo; break;
        case GL_PACK_ALIGNMENT: *out=alignment; break;
        case GL_PACK_ROW_LENGTH: *out=row; break;
        case GL_PACK_SKIP_ROWS: *out=rows; break;
        case GL_PACK_SKIP_PIXELS: *out=cols; break;
        default: assert(0);
    }
}
static void glPixelStorei(GLenum key, int value) {
    if (key==GL_PACK_ALIGNMENT) alignment=value;
    else if (key==GL_PACK_ROW_LENGTH) row=value;
    else if (key==GL_PACK_SKIP_ROWS) rows=value;
    else { assert(key==GL_PACK_SKIP_PIXELS); cols=value; }
}
static void bind(GLenum key, GLuint name) {
    assert(!mapped && key==0x88EB);
    if (name==17 && fault==BIND) pending=1;
    else bound=name;
}
static void framebuffer(GLenum key, GLuint name) {
    assert(key==PSXGL_READ_FRAMEBUFFER);
    read_fbo=(int)name;
}
#define PROC(name, impl) static __typeof__(&impl) p_gl##name=impl
PROC(BindBuffer,bind);
PROC(BindFramebuffer_raw,framebuffer);
#ifndef TEST_DIRECT_ONLY
static int s_ctx=1, missing_wait, sleeps, deleted, buffers;
static int SDL_GL_GetCurrentContext(void) { return current; }
static void gen(int n, GLuint *name) {
    assert(n==1 && allocated==deleted);
    if (fault!=ZERO) { *name=17; allocated++; }
}
static void release(int n, const GLuint *name) {
    assert(!mapped && n==1 && *name==17 && allocated==deleted+1);
    if (bound==17) bound=0;
    capacity=0;
    deleted++;
}
static void allocate(GLenum key, ptrdiff_t size, const void *p, GLenum usage) {
    assert(key==0x88EB && bound==17 && (size_t)size==bytes() && !p && usage==0x88E1);
    assert((size_t)size>capacity);
    if (fault==ALLOC) pending=1;
    else { capacity=(size_t)size; buffers++; }
}
#endif
static void glReadPixels(int x,int y,int w,int h,GLenum format,GLenum type,void *dst) {
    assert(!x && !y && w==width && h==height && format==GL_BGRA && type==GL_UNSIGNED_BYTE);
    assert(!mapped && !read_fbo && !row && !rows && !cols && !(w*4%alignment));
    assert(bytes()<=sizeof raw);
    if (dst) {
        assert(!bound);
        direct++;
        if (fail_read) pending=1;
        else memcpy(dst,raw,bytes());
    } else {
        assert(bound==17 && bytes()<=capacity);
        reads++;
        if (fault==READ) pending=1;
        else if (fault==CORRUPT) memset(packed,0,bytes());
        else memcpy(packed,raw,bytes());
    }
    if (during_resize) width++;
}
#ifndef TEST_DIRECT_ONLY
static void *fence(GLenum key, GLbitfield flags) {
    assert(key==0x9117 && !flags && fences==freed);
    if (fault==FENCE) return NULL;
    fences++;
    return packed;
}
static void glFlush(void) { assert(fences==freed+1); }
static void delete_sync(void *obj) { assert(obj==packed); freed++; }
static uint64_t psx_host_mono_ms(void) { return sleeps; }
static void psx_host_sleep_micros(unsigned us) { assert(us==80 && sleeps<25); sleeps++; }
static GLenum wait_sync(void *obj, GLbitfield flags, uint64_t ns) {
    assert(obj==packed && !flags && !ns);
    if (fault==WAIT) return 0x911D;
    if (fault==TIMEOUT || !sleeps) return 0x911B;
    return reads%2 ? 0x911A : 0x911C;
}
static void (*SDL_GL_GetProcAddress(const char *name))(void) {
    assert(!strcmp(name,"glClientWaitSync"));
    return missing_wait ? NULL : (void (*)(void))wait_sync;
}
static void *map(GLenum key, GLenum access) {
    assert(!mapped && key==0x88EB && access==0x88B8 && bound==17 && fences==freed);
    if (fault==MAP) { pending=1; return NULL; }
    mapped=1;
    return packed;
}
static int unmap(GLenum key) {
    assert(mapped && key==0x88EB);
    mapped=0;
    if (fault==UNMAP) pending=1;
    return fault!=CORRUPT;
}
PROC(GenBuffers,gen);
PROC(DeleteBuffers,release);
PROC(BufferData,allocate);
PROC(FenceSync,fence);
PROC(DeleteSync,delete_sync);
PROC(MapBuffer,map);
PROC(UnmapBuffer,unmap);
#else
#undef __linux__
#endif
#define realloc grow
#include "gl-direct.inc"
#undef realloc

static void check(int slot, int expect_buffer) {
    int done=ends, prior=direct, old=bound, r=row, y=rows, x=cols, align=alignment;
    const int fb=read_fbo=slot>=0 ? 91 : 0;
    unsigned char *out=target();
    const size_t stride=(size_t)width*4, n=bytes();
    assert(n<=sizeof raw);
    for (size_t i=0; i<n; i++) raw[i]=(unsigned char)(i*31+i/3840+ends);
    memset(out+n,0xa5,16);
    if (out!=outbuf) outbuf[0]=17;
    ac_gl_capture(slot);
    assert(ends==done+1 && direct==prior+!expect_buffer && fences==freed && !mapped);
    assert(bound==old && row==r && rows==y && cols==x && alignment==align && read_fbo==fb);
    for (int i=0; i<height; i++) assert(!memcmp(out+i*stride,raw+(height-i-1)*stride,stride));
    for (int i=0;i<16;i++) assert(out[n+i]==0xa5);
    if (out!=outbuf) assert(outbuf[0]==17);
}

static void direct_sizes(void) {
    width=959; height=539;
    bound=23; row=2048; rows=9; cols=7; alignment=8;
    s_pt_on=1;
    check(0,0);
    width=1280; height=720; check(1,0);
    int grows=growths, done=ends, count=direct;
    width=1920; height=1080;
    fail_alloc=1; ac_gl_capture(0); fail_alloc=0;
    assert(ends==done && count==direct && growths==grows);
    assert(bound==23 && read_fbo==91 && row==2048 && rows==9 && cols==7 && alignment==8);
    width=959; height=539; check(0,0);
    assert(growths==grows);
    width=1920; height=1080; check(1,0);
    width=959; height=540; check(0,0);
    assert(growths==grows+1);
    done=ends;
    fail_read=1; ac_gl_capture(0); fail_read=0;
    during_resize=1; ac_gl_capture(0); during_resize=0;
    assert(width==960 && ends==done && !pending);
    assert(bound==23 && read_fbo==91 && row==2048 && rows==9 && cols==7 && alignment==8);
    check(1,0);
    // Even a legacy-sized drawable can use the extended transport.
    extended=1; check(0,0); extended=0;
    // If a foreign binding cannot be removed, never issue a client read.
    done=ends; count=direct;
    p_glBindFramebuffer_raw=NULL; ac_gl_capture(0); p_glBindFramebuffer_raw=framebuffer;
    p_glBindBuffer=NULL; ac_gl_capture(0); p_glBindBuffer=bind;
    assert(ends==done && direct==count && bound==23 && read_fbo==91);
    s_pt_on=0;
    read_fbo=0;
    bound=row=rows=cols=0;
    alignment=4;
}
int main(int argc, char **argv) {
    assert(argc==2);
    const char *title=argv[1];
    setenv("AC1_TITLE",title,1);
    setenv("AC1_FRAME_ID","1",1);
    unsetenv("AC1_MESH");
    unsetenv("AC1_GL_READBACK");
    busy=1; ac_gl_capture(-1); busy=0;
    width=0; ac_gl_capture(-1);
    width=8193; ac_gl_capture(-1);
    width=8192; height=4320; ac_gl_capture(-1);
    width=960; height=63; ac_gl_capture(-1);
    assert(!requests && !ends && !reads && !direct);
    width=1280; height=720;
    denied=1; ac_gl_capture(-1); denied=0;
    assert(requests==1 && !ends && !reads && !direct);
    ac_gl_movie=(AC1Movie){raw,2,1,0};
    raw[0]=42; ac_queue_movie(0); raw[0]=43;
    ac_gl_capture(-1); assert(outbuf[0]==43);
    ac_gl_capture(0); assert(outbuf[0]==42);
    ac_gl_movie.pixels=NULL;
    ac_queue_movie(0);
    assert(movies==2 && ends==2 && !notes && !allocated && requests==1);
    direct_sizes();
    check(1,0);
    s_pt_on=1; check(-1,0); s_pt_on=0;
    current=2; check(-1,0); current=1;
    assert(!allocated);
#ifdef TEST_DIRECT_ONLY
    check(-1,0);
    assert(!s_pt_on && current==1 && !pending && !reads);
    ac_gl_readback_close();
#else
    s_ctx=0; check(-1,0); s_ctx=1;
    unsetenv("AC1_TITLE"); check(-1,0); ac_gl_readback_close();
    setenv("AC1_TITLE","project-phantasma-test",1); check(-1,0); ac_gl_readback_close();
    setenv("AC1_TITLE","master-of-arena-test",1); check(-1,0); ac_gl_readback_close();
    setenv("AC1_TITLE",title,1);
    unsetenv("AC1_FRAME_ID"); check(-1,0); ac_gl_readback_close();
    setenv("AC1_FRAME_ID","1",1);
    setenv("AC1_MESH","1",1); check(-1,0); ac_gl_readback_close();
    unsetenv("AC1_MESH");
    setenv("AC1_GL_READBACK","direct",1); check(-1,0); ac_gl_readback_close();
    setenv("AC1_GL_READBACK","0",1); check(-1,0); ac_gl_readback_close();
    unsetenv("AC1_GL_READBACK");
    missing_wait=1; check(-1,0); ac_gl_readback_close(); missing_wait=0;
#define MISSING(name) do { \
    __typeof__(p_gl##name) saved=p_gl##name; p_gl##name=NULL; \
    check(-1,0); ac_gl_readback_close(); p_gl##name=saved; \
} while(0)
    MISSING(GenBuffers); MISSING(DeleteBuffers); MISSING(BindBuffer); MISSING(BufferData);
    MISSING(FenceSync); MISSING(DeleteSync); MISSING(MapBuffer); MISSING(UnmapBuffer);
    pending=1; check(-1,0); ac_gl_readback_close();
    assert(!allocated && !reads);
    for (int fail=ZERO; fail<=CORRUPT; ++fail) {
        fault=fail; sleeps=0;
        bound=23; row=1080; rows=9; cols=7;
        check(-1,0);
        if (fail==TIMEOUT) assert(sleeps==25);
        assert(allocated==deleted);
        // A failed attempt disables retries only until context teardown.
        fault=GOOD;
        check(-1,0);
        assert(allocated==deleted);
        ac_gl_readback_close();
    }
    fault=GOOD;
    alignment=8;
    int baseline=buffers;
    check(-1,1); check(-1,1);
    width=959; check(-1,1);
    int done=ends;
    during_resize=1; ac_gl_capture(-1); during_resize=0;
    assert(width==960 && ends==done && bound==23 && alignment==8 && !mapped);
    width=1280; height=720; check(-1,1);
    width=959; height=539; check(-1,1);
    width=1280; height=720; check(-1,1);
    assert(allocated==deleted+1 && buffers==baseline+2);
    // A resize that fails to grow the PBO must never read into the old store.
    int count=reads;
    fault=ALLOC; width=1920; height=1080; check(-1,0);
    assert(reads==count && allocated==deleted);
    fault=GOOD; check(-1,0);
    ac_gl_readback_close();
    assert(allocated==deleted);
    // Re-open on a clean context without any previous binding to restore.
    bound=row=rows=cols=0;
    width=959; height=540; check(-1,1);
    width=1920; height=1080; check(-1,1);
    width=960; height=540; check(-1,1);
    assert(buffers==baseline+4);
    ac_gl_readback_close();
    assert(allocated==deleted);
#endif
    for (int i=0;i<2;i++) assert(!ac_gl_scratch[i].pixels && !ac_gl_scratch[i].capacity);
    return 0;
}
"""


def main():
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        renderer = work / "gpu_gl_renderer.c"
        for windows in (False, True):
            shutil.copyfile(ROOT / "psxrecomp/runtime/src" / renderer.name, renderer)
            patch(work, renderer, windows)
            code = renderer.read_text()
            assert code.count("static void ac_gl_readback_close(void);") == 1
            assert code.count("ac_gl_readback_close();\n        if (s_raw_pbo)") == 1
            assert code.count('#include "gl-direct.inc"') == 1
            assert code.count("    ac_gl_capture(slot);") == 1
        exe = work / "capture"
        # Compile serially. The second build omits optional PBO transfers.
        for flags in ([], ["-DTEST_DIRECT_ONLY"]):
            subprocess.run([os.environ.get("CC", "cc"), "-std=gnu11", "-O1", "-Wall",
                            "-Wextra", "-Werror", *flags, "-I", str(ROOT / "unity/Bridge"),
                            "-x", "c", "-", "-o", str(exe)], input=FIXTURE, text=True, check=True)
            for title in ("armored-core", "project-phantasma", "master-of-arena"):
                log = subprocess.run([exe, title], check=True, stdout=subprocess.PIPE, text=True).stdout
                if flags:
                    assert not log
                else:
                    # Eight unavailable extension cases, ten failures, one failed resize.
                    # A retry after each failure must not log the fallback again.
                    assert log.count("PBO unavailable") == 19
                    assert log.count("PBO enabled") == 2
    print("Staged Unity GL capture passed")


if __name__ == "__main__":
    main()
