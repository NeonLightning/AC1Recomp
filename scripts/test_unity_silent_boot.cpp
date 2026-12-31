// Synthetic impulse edges, silent boot and steady-state delivery only.
#define RECOMP_AUDIO_DRC_IMPL
#include "recomp_audio_drc.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include "../unity/Bridge/silent-boot.inc"
static bool full_block(AcSilentBoot &boot, const rab_bridge &queue, const short *pcm, int frames, bool active) {
    return boot.inspect(pcm,frames,active) && boot.filled(queue,frames);
}
static void clear_prefix(double rate,int step) {
    rab_config cfg{};
    rab_config_defaults(&cfg);
    cfg.source_rate=44100;
    cfg.host_rate=rate;
    rab_bridge q{};
    assert(!rab_init(&q,&cfg));
    AcSilentBoot boot{};
    short silence[2048*2]{}, out[2048*2]{};
    for (int i=0;i<100;i++) {
        if (!full_block(boot,q,silence,735,true)) rab_push(&q,silence,735);
        if (i%17==16 && q.primed) {
            rab_pull(&q,out,step);
            for (int k=0;k<step*2;++k) assert(!out[k]);
        }
    }
    assert(!q.stats.overflow_drops && !q.stats.underrun_events && boot.redundant);
    assert(q.stats.pushed_frames+boot.redundant==73500u);
    assert(rab_fill_ms(&q)>=cfg.target_ms && rab_fill_ms(&q)<cfg.target_ms+17);
    // A real pull can consume a block before the next boot push.
    rab_pull(&q,out,step);
    for (int k=0;k<step*2;++k) assert(!out[k]);
    const bool full=rab_fill_ms(&q)>=cfg.target_ms;
    assert(full_block(boot,q,silence,735,true)==full);
    if (!full) rab_push(&q,silence,735);
    assert(!full_block(boot,q,silence,735,false) && boot.finished);
    const auto before=q.stats.pushed_frames;
    // Verify every nonzero post-entry frame reaches the same ordered input
    // ring. No adjustment of DRC coefficients, gains, rates or counters.
    const uint64_t slot=q.in_count;
    for (int k=0;k<735*2;++k) silence[k]=static_cast<short>(k-701);
    assert(!full_block(boot,q,silence,735,true));
    rab_push(&q,silence,735);
    for (int k=0;k<735*2;++k)
        assert(q.ring[((slot+k/2)%q.cap)*2+k%2]==silence[k]*(1.0f/32768.0f));
    assert(q.stats.pushed_frames==before+735 && !q.stats.overflow_drops);
    rab_free(&q);
}
int main() {
    for (int hz:{44100,48000,96000}) for (int step:{64,256,512,1024}) clear_prefix(hz,step);
    for (int k:{0,1,1468,1469}) {
        rab_config cfg{};
        rab_config_defaults(&cfg);
        rab_bridge q{};
        assert(!rab_init(&q,&cfg));
        AcSilentBoot boot{};
        int16_t pcm[1470]{};
        for (int i=0;i<28;++i) if(!full_block(boot,q,pcm,735,true))rab_push(&q,pcm,735);
        pcm[k]=(k&1)?-1:1;
        assert(!full_block(boot,q,pcm,735,true) && boot.finished);
        pcm[k]=0;
        assert(!full_block(boot,q,pcm,735,true));
        AcSilentBoot later{};
        assert(!full_block(later,q,pcm,735,true) && later.finished);
        rab_free(&q);
    }
    std::puts("Silence-only prefill, stop on first nonzero and post-entry PCM order passed");
}
