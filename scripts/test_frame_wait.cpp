// Linux producer/transport regression. No player, controller or GPU required.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <unistd.h>
#include <sys/wait.h>
#include "../unity/Bridge/frame-wait.h"

#if defined(__linux__) && defined(__x86_64__)
static long long now_us() {
    timespec t{};
    assert(clock_gettime(CLOCK_MONOTONIC,&t)==0);
    return (long long)t.tv_sec*1000000+t.tv_nsec/1000;
}

static void wait_for_child(pid_t p) {
    int code;
    assert(waitpid(p,&code,0)==p && WIFEXITED(code) && !WEXITSTATUS(code));
}

static void check_title(const char *title) {
    alarm(8);
    const int id=shmget(IPC_PRIVATE,sizeof(AC1Channel),IPC_CREAT|0600);
    assert(id>=0);
    auto *io=static_cast<AC1Channel*>(shmat(id,nullptr,0));
    assert(io!=(void*)-1);
    assert(shmctl(id,IPC_RMID,nullptr)==0);
    unsetenv("AC1_FRAME_WAIT");
    setenv("AC1_TITLE","project-phantasma-test",1);
    ac_offer_frame_wake(io);
    ac_accept_frame_wake(io);
    assert(io->frame_wake==AC_FRAME_POLL);
    setenv("AC1_TITLE",title,1);
    setenv("AC1_FRAME_WAIT","poll",1);
    ac_offer_frame_wake(io);
    assert(io->frame_wake==AC_FRAME_POLL);
    unsetenv("AC1_FRAME_WAIT");
    ac_offer_frame_wake(io);
    assert(io->frame_wake==AC_FRAME_OFFER);
    io->frames.state=AC1_READY;
    ac_wait_frame(io); // Previous renderer, no handshake.
    assert(io->frames.state==AC1_READY);
    ac_accept_frame_wake(io);
    assert(io->frame_wake==AC_FRAME_WAKE);
    // Different virtual addresses, one shared predicate. Publish numbered
    // pixels or repeats and require exactly one consumption per request.
    io->frames.state=AC1_IDLE;
    pid_t p=fork();
    assert(p>=0);
    if (!p) {
        alarm(4);
        auto *writer=static_cast<AC1Channel*>(shmat(id,nullptr,0));
        assert(writer!=(void*)-1 && writer!=io);
        for (int n=1;n<=80;n++) {
            int bank=n&1;
            int requested=(n%3 ? AC1_WRITE0 : AC1_MESH0)+bank;
            while (__atomic_load_n(&writer->frames.state,__ATOMIC_ACQUIRE)!=requested)
                usleep(20);
            if (n%2) usleep(150);
            ac_notify_frame(writer); // spurious
            if (n%4) writer->frames.pixels[bank][0]=(unsigned char)n;
            __atomic_store_n(&writer->frames.state,n%4 ? AC1_READY : AC1_REPEAT,__ATOMIC_RELEASE);
            ac_notify_frame(writer);
        }
        _exit(0);
    }
    for (int n=1;n<=80;n++) {
        int bank=n&1;
        __atomic_store_n(&io->frames.state,(n%3 ? AC1_WRITE0 : AC1_MESH0)+bank,__ATOMIC_RELEASE);
        int reply;
        do {
            ac_wait_frame(io);
            reply=__atomic_load_n(&io->frames.state,__ATOMIC_ACQUIRE);
        } while (!ac_frame_ready(reply));
        assert(reply==(n%4 ? AC1_READY : AC1_REPEAT));
        if (n%4) assert(io->frames.pixels[bank][0]==n);
        __atomic_store_n(&io->frames.state,AC1_IDLE,__ATOMIC_RELEASE);
    }
    wait_for_child(p);
    // The transport must return to forward input even with no new picture.
    auto t=now_us();
    ac_wait_frame(io);
    auto elapsed=now_us()-t;
    assert(elapsed>=11000 && elapsed<200000);
    assert(io->frames.state==AC1_IDLE && io->frame_wake==AC_FRAME_WAKE);
    ac_request_close(io);
    assert(ac_close_pending(io));
    assert(shmdt(io)==0);
    std::printf("%s 80 requests, fallback and paused control deadline passed (%lld us)\n",title,elapsed);
}

int main() {
    check_title("armored-core");
#if !defined(__ANDROID__) && !defined(_WIN32)
    check_title("project-phantasma");
    check_title("master-of-arena");
#endif
}
#else
int main() { return 0; }
#endif
