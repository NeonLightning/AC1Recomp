#pragma once
// The shared bank state is the predicate. A notification may race the
// waiter, be interrupted, or arrive with no waiter at all.
#include "offscreen.h"
#if defined(__linux__) && defined(__x86_64__)
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <unistd.h>

enum : unsigned { AC_FRAME_POLL, AC_FRAME_OFFER, AC_FRAME_WAKE };

static inline void ac_offer_frame_wake(AC1Channel *io) {
    const char *title=std::getenv("AC1_TITLE");
    const char *mode=std::getenv("AC1_FRAME_WAIT");
    bool allowed=title && !std::strcmp(title,"armored-core");
#if !defined(__ANDROID__) && !defined(_WIN32)
    if (title && (!std::strcmp(title,"project-phantasma") || !std::strcmp(title,"master-of-arena"))) allowed=true;
#endif
    if (allowed && (!mode || (std::strcmp(mode,"poll") && std::strcmp(mode,"0"))))
        __atomic_store_n(&io->frame_wake,AC_FRAME_OFFER,__ATOMIC_RELEASE);
}

static inline void ac_accept_frame_wake(AC1Channel *io) {
    if (__atomic_load_n(&io->frame_wake,__ATOMIC_ACQUIRE)==AC_FRAME_OFFER &&
        syscall(SYS_futex,&io->frames.state,FUTEX_WAKE,1,nullptr,nullptr,0)>=0)
        __atomic_store_n(&io->frame_wake,AC_FRAME_WAKE,__ATOMIC_RELEASE);
}

static inline void ac_notify_frame(AC1Channel *io) {
    if (__atomic_load_n(&io->frame_wake,__ATOMIC_ACQUIRE)==AC_FRAME_WAKE &&
        syscall(SYS_futex,&io->frames.state,FUTEX_WAKE,1,nullptr,nullptr,0)<0)
        __atomic_store_n(&io->frame_wake,AC_FRAME_POLL,__ATOMIC_RELEASE);
}

static inline bool ac_frame_ready(int state) {
    return state==AC1_READY || state==AC1_REPEAT;
}

static inline void ac_wait_frame(AC1Channel *io) {
    int *word=&io->frames.state;
    int state=__atomic_load_n(word,__ATOMIC_ACQUIRE);
    if (ac_frame_ready(state)) return;
    struct timespec deadline;
    if (__atomic_load_n(&io->frame_wake,__ATOMIC_ACQUIRE)==AC_FRAME_WAKE &&
        !clock_gettime(CLOCK_MONOTONIC,&deadline)) {
        // Match the 24 x 500 us control timeout, including spurious wakes.
        deadline.tv_nsec+=12000000;
        if (deadline.tv_nsec>=1000000000) {
            ++deadline.tv_sec;
            deadline.tv_nsec-=1000000000;
        }
        while (!ac_frame_ready(state)) {
            // The game and input process have distinct mappings. Never use
            // PRIVATE here. WAIT_BITSET defaults to an absolute monotonic time.
            if (syscall(SYS_futex,word,FUTEX_WAIT_BITSET,state,&deadline,
                        nullptr,FUTEX_BITSET_MATCH_ANY)<0) {
                if (errno==ETIMEDOUT) return;
                if (errno!=EINTR && errno!=EAGAIN) {
                    __atomic_store_n(&io->frame_wake,AC_FRAME_POLL,__ATOMIC_RELEASE);
                    break;
                }
            }
            state=__atomic_load_n(word,__ATOMIC_ACQUIRE);
        }
        if (ac_frame_ready(state)) return;
    }
    // Retain compatibility with players lacking the wake protocol.
    for (int i=0;i<24;i++) {
        if (ac_frame_ready(__atomic_load_n(word,__ATOMIC_ACQUIRE))) return;
        usleep(500);
    }
}
#else
static inline void ac_accept_frame_wake(AC1Channel *) {}
static inline void ac_notify_frame(AC1Channel *) {}
#ifndef _WIN32
static inline void ac_offer_frame_wake(AC1Channel *) {}
static inline void ac_wait_frame(AC1Channel *io) {
    for (int i=0;i<24;i++) {
        int s=__atomic_load_n(&io->frames.state,__ATOMIC_ACQUIRE);
        if (s==AC1_READY || s==AC1_REPEAT) return;
        usleep(500);
    }
}
#endif
#endif
