#pragma once
#include <string.h>
#define AC1_WIDTH 960
#define AC1_HEIGHT 540
#define AC1_BYTES (AC1_WIDTH * AC1_HEIGHT * 4)
// One request at a time. The producer never touches the reader's bank.
enum { AC1_DISPLAY, AC1_IDLE, AC1_WRITE0, AC1_WRITE1, AC1_READY, AC1_MESH0, AC1_MESH1, AC1_REPEAT };
#define AC1_MAX_VERTS 49152
#define AC1_VRAM_BYTES (1024*512*2)
typedef struct {
    int count,x,y,w,h,serial;
    unsigned char vram[AC1_VRAM_BYTES];
    float vertex[AC1_MAX_VERTS][24];
} AC1Scene;
typedef struct {
    unsigned char pixels[2][AC1_BYTES];
    int state;
    AC1Scene scene[2];
} AC1Frames;
// A negative scene count identifies a packed BGRA movie in the pixel bank.
// The same bank handoff protects its dimensions and filter from frame skew.
#define AC1_MOVIE_FRAME (-1)
typedef struct {
    const void *pixels;
    int width, height, filter;
} AC1Movie;

static inline int ac_movie_valid(const AC1Movie *movie) {
    return movie->pixels && movie->width > 0 && movie->width <= AC1_WIDTH &&
           movie->height > 0 && movie->height <= AC1_HEIGHT;
}

static inline void ac_copy_movie(AC1Frames *frames, int bank, const AC1Movie *movie) {
    AC1Scene *header = &frames->scene[bank];
    header->count = AC1_MOVIE_FRAME;
    header->w = movie->width;
    header->h = movie->height;
    header->x = movie->filter;
    memcpy(frames->pixels[bank], movie->pixels, movie->width * movie->height * 4);
}
#define AC1_QUEUE_SIZE 128
static inline int ac_relative_pointer(const unsigned char *packet) {
    return (packet[9] & 0x80) != 0;
}
static inline int ac_relative_motion(const unsigned char *packet) {
    return ac_relative_pointer(packet) &&
           (packet[8] || (packet[9] & 0x7f) || packet[10] || packet[11]);
}
typedef struct {
    AC1Frames frames;
    unsigned int head,tail;
    unsigned char input[AC1_QUEUE_SIZE][14];
    int combat; // Native player is accepting combat pad input.
    unsigned long long loading; // One atomic visit and its progress.
    unsigned int showing, presented; // Unity owns these acknowledgements.
    unsigned long long modules; // Native visit, completed pairs, requested pairs.
#ifndef _WIN32
    // The transport owns this last word. Keep all Unity frame offsets stable.
    unsigned int closing;
#if defined(__linux__) && defined(__x86_64__)
    // Tail padding in older Linux x86-64 players. Both peers opt in.
    unsigned int frame_wake;
#endif
#endif
} AC1Channel;
#ifndef _WIN32
static inline void ac_request_close(AC1Channel *io) {
    __atomic_store_n(&io->closing,1u,__ATOMIC_RELEASE);
}
static inline int ac_close_pending(const AC1Channel *io) {
    return io && __atomic_load_n(&io->closing,__ATOMIC_ACQUIRE);
}
#else
static inline int ac_close_pending(const AC1Channel *io) { (void)io; return 0; }
#endif
#ifdef __cplusplus
#include <stddef.h>
#if defined(__linux__) && defined(__x86_64__)
static_assert(offsetof(AC1Channel,frame_wake)==offsetof(AC1Channel,closing)+4 &&
              sizeof(AC1Channel)==offsetof(AC1Channel,modules)+16,
              "Linux frame wake must fit the old channel padding");
#endif
static_assert(offsetof(AC1Channel,loading)==offsetof(AC1Channel,combat)+4 &&
    offsetof(AC1Channel,loading)%8==0 &&
    offsetof(AC1Channel,showing)==offsetof(AC1Channel,loading)+8 &&
    offsetof(AC1Channel,presented)==offsetof(AC1Channel,loading)+12 &&
    offsetof(AC1Channel,modules)==offsetof(AC1Channel,loading)+16,
    "Unity loading state offsets must match AC1Session.cs");
static_assert(offsetof(AC1Channel,combat)==2*AC1_BYTES+4+
    2*(24+AC1_VRAM_BYTES+AC1_MAX_VERTS*24*4)+8+AC1_QUEUE_SIZE*14,
    "Unity combat state offset must match AC1Session.cs");
#endif

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdlib.h>
static inline void *ac_map_channel(const char *id) {
    return MapViewOfFile((HANDLE)(uintptr_t)strtoull(id,NULL,10),FILE_MAP_ALL_ACCESS,
                         0,0,sizeof(AC1Channel));
}
#else
#include <sys/shm.h>
static inline void *ac_map_channel(const char *id) {
    struct shmid_ds info;
    if (shmctl(atoi(id),IPC_STAT,&info) || info.shm_segsz!=sizeof(AC1Channel)) return NULL;
    void *ptr=shmat(atoi(id),NULL,0);
    return ptr==(void*)-1 ? NULL : ptr;
}
#endif
