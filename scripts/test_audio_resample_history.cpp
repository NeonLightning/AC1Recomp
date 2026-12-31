// Standalone synthetic host test. No game or external audio.
#ifdef NDEBUG
#undef NDEBUG
#endif
#define RECOMP_AUDIO_DRC_IMPL
#include "recomp_audio_drc.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <vector>

static bool one_transition;
struct Results {
    int total=0, full=0, dropped=0, mismatch=0, cleanMismatch=0, fullMismatch=0;
    int maxError=0, maxHealthy=0, at44100=0, atExact=0;
};

static void push_pair(rab_bridge& r, rab_bridge& linear, int count, int& input, int64_t limit) {
    assert(count>0 && count<65536);
    const int ch=r.cfg.channels;
    std::vector<int16_t> pcm(count*ch);
    // Bounded steps placed across the ring boundary reveal stale filter taps.
    for (int i=0;i<count;++i) {
        int pos=(input++)%83;
        int16_t sample=pos<19?-14703:pos<66?9500:0;
        if(one_transition) sample=(input<limit/2 ? -9300 : 9300);
        pcm[i*ch]=sample;
        if(ch==2) pcm[i*ch+1]=static_cast<int16_t>(-sample);
    }
    int expected=0;
    double filled=double(linear.in_count)-linear.out_pos;
    for(int j=0;j<count;++j) {
        if(filled>=limit) { ++expected; filled-=1.; }
        filled+=1.;
    }
    auto before=r.stats.overflow_drops;
    rab_push(&r,pcm.data(),count);
    rab_push(&linear,pcm.data(),count);
    assert(!linear.stats.overflow_drops && linear.in_count<static_cast<uint64_t>(linear.cap));
    linear.out_pos+=expected;
    assert(r.stats.overflow_drops-before==static_cast<uint64_t>(expected));
    assert(linear.in_count==r.in_count && linear.out_pos==r.out_pos);
    assert(rab_fill_ms(&linear)==rab_fill_ms(&r));
}

static int pull_pair(rab_bridge& r, rab_bridge& linear,int count) {
    std::vector<int16_t> a(count*r.cfg.channels),b(a.size());
    rab_pull(&r,a.data(),count);
    rab_pull(&linear,b.data(),count);
    assert(r.primed==linear.primed && r.out_pos==linear.out_pos);
    assert(r.gain==linear.gain && r.cur_step==linear.cur_step);
    assert(r.stats.last_fill_ms==linear.stats.last_fill_ms);
    assert(r.stats.last_correction==linear.stats.last_correction);
    assert(r.stats.underrun_events==linear.stats.underrun_events);
    assert(r.stats.pulled_frames==linear.stats.pulled_frames);
    int peak=0;
    for(size_t k=0;k<a.size();++k) peak=std::max(peak,std::abs(int(a[k])-b[k]));
    return peak;
}

static void check(Results& m,int rate,int host,int ch,int taps,int warm,int gap,bool resume) {
    rab_config c;rab_config_defaults(&c);
    c.source_rate=rate;c.host_rate=host;c.taps=taps;c.channels=ch;
    if (taps!=32) c.phases=64;
    rab_bridge r{},linear{};
    const int64_t cap=static_cast<int64_t>(c.source_rate*c.ring_ms/1000.)+c.taps+2;
    assert(!rab_init(&r,&c));
#if defined(MEASURE_OLD)
    assert(r.cap==cap);
#else
    assert(r.cap==cap+r.half-1);
    assert(rab_push_limit_frames(&r)==cap-1);
#endif
    c.ring_ms=1800.;
    assert(!rab_init(&linear,&c));
    int pos=0;
    push_pair(r,linear,int(.21*rate),pos,cap-1);
    assert(pull_pair(r,linear,warm)==0 && r.primed && r.gain==1.0);
    if(resume) { rab_resume_after_sink(&r);rab_resume_after_sink(&linear); }
    auto n=int(cap+int64_t(std::floor(r.out_pos))-int64_t(r.in_count)-gap);
    push_pair(r,linear,n,pos,cap-1);
    const auto dropped=r.stats.overflow_drops;
    if(gap>=r.half) assert(!dropped);
    if(gap<0) assert(dropped);
    if(resume) {
        rab_resume_after_sink(&r);
        rab_resume_after_sink(&linear);
        for(int k=0;k<ch;++k) assert(r.resume_from[k]==linear.resume_from[k]);
    }
    const int peak=pull_pair(r,linear,128);
    assert(!r.stats.underrun_events);
    m.total++;
    m.dropped+=dropped!=0;
    m.full+=gap==0;
    m.maxError=std::max(m.maxError,peak);
    if (!dropped) m.maxHealthy=std::max(m.maxHealthy,peak);
    if(peak) {
        ++m.mismatch;
        m.fullMismatch+=gap==0;
        m.cleanMismatch+=dropped==0;
        m.at44100+=rate==44100 && ch==2 && host==48000 && taps==32;
        m.atExact+=rate==44100 && ch==2 && host==48000 && taps==32 && !dropped;
        assert(gap<r.half);
    }
    // Continue well past the saturated edge, wrap, and cross the sink fade.
    for(int i=0;i<3;++i) {
        int take=int(.03*host);
        assert(pull_pair(r,linear,take)==0);
        push_pair(r,linear,rate/40,pos,cap-1);
    }
    rab_free(&r);rab_free(&linear);
}

int main() {
    Results m;
    for(int wave=0;wave!=2;++wave) {
    one_transition = wave!=0;
    for(int rate:{44100,48000}) for(int host:{32000,44100,48000,96000})
    for(int channels:{1,2}) for(int taps:{4,16,32,48})
    for(int first:{385,1027}) for(int gap:{-735,-1,0,1,5,32,257})
    for(bool join:{false,true}) check(m,rate,host,channels,taps,first,gap,join);
    }
    std::printf("FIR cases %d saturated %d overflow %d mismatches %d noDrops %d full %d maxError %d noDropPeak %d PPformat %d PPnoDrop %d\n",
        m.total,m.full,m.dropped,m.mismatch,m.cleanMismatch,m.fullMismatch,
        m.maxError,m.maxHealthy,m.at44100,m.atExact);
    assert(m.total==3584 && m.dropped>0);
#ifdef MEASURE_OLD
    assert(m.mismatch && m.cleanMismatch && m.fullMismatch && m.atExact);
#else
    assert(!m.mismatch);
#endif
}
