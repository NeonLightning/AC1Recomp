// Regression cases for manual fast-forward release into a primed audio bridge.
// Build with a C++17 compiler. No disc, mixer, clock device or player required.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cstdint>
#include "../unity/Bridge/pp-release.inc"
#include <cstdio>
#include <cassert>
#include <cmath>
#include <array>

constexpr uint64_t now=6000000, orig=5915400;
int main() {
    // Times use performance counter ticks, the ring values use milliseconds.
    auto tick=[](AcAudioRelease&s,unsigned n,bool fast=false,bool sink=false,bool normal=true,
       double fill=183.7,int epoch=2,bool primed=true,uint64_t due=orig) {
       return s.step(n,epoch,fast,sink,normal,primed,now,due,1000000,1000./60,fill,180,280.748);
    };
    auto arm=[&](AcAudioRelease&s){
       assert(tick(s,1,true,true,false)==orig && tick(s,2,false,true,true)==orig && s.left==30u);
    };
    AcAudioRelease a{};
    assert(tick(a,1)==orig&&tick(a,2,false,true)==orig&&tick(a,3)==orig&&a.left==0);
    arm(a);
    assert(tick(a,3,false,false,true,179.999)==orig && tick(a,4,false,false,true,180,2,false)==orig);
    uint64_t r=tick(a,5);
    assert(r>=5952951 && r<=5952953);
    // An interrupted sequence, new session or invalid reading disarms recovery.
    for(int k=0;k<11;k++){
        AcAudioRelease q{};arm(q);
        switch(k) {
        case 0:tick(q,3,false,false,true,180,3);break;
        case 1:tick(q,3,false,true);break;
        case 2:tick(q,4);break;
        case 3:tick(q,3,true);break;
        case 4:tick(q,3,false,false,false);break;
        case 5:tick(q,3,false,false,true,NAN);break;
        case 6:tick(q,3,false,false,true,180,2,true,now+1);break;
        case 7:tick(q,3,false,false,true,180,2,true,0);break;
        case 8:tick(q,3,false,false,true,180,2,true,now-207000);break;
        case 9:for(int n=3;n<123;n++)assert(tick(q,n,false,false,true,50)==orig); break;
        case 10:tick(q,3,false,false,true,300);break;
        }
        assert(!q.left);
    }
    for (int k=0;k<12;++k) {
        AcAudioRelease s{}; arm(s);
        const double capacity=k==0?220.:k==1?229.99:k==2?NAN:k==3?INFINITY:280.748;
        const uint64_t t=k==4?now+500000:k==5?now-1:now;
        auto hz=k==6?2000000:k==7?0:1000000;
        const double pd=k==8?NAN:k==9?0.:1000./60.;
        const double tar=k==10?INFINITY:180.;
        const auto d=k==11?now-16000:t-(now-orig);
        assert(s.step(3,2,false,false,true,true,t,d,hz,pd,182.,tar,capacity)==d&&!s.left);
    }
    {
        AcAudioRelease s{};arm(s);
        for (int i=3;i<33;++i) assert(tick(s,i,false,false,true,50)==orig);
        assert(s.left==0&&tick(s,33)==orig);
    }
    unsigned n=0,changes=0;
    for(int armed=0;armed<2;++armed)for(int p=0;p<2;++p)for(int lag=-20;lag<=225;++lag)for(int f=0;f<291;++f) {
        AcAudioRelease s{};
        if (armed)arm(s);else {tick(s,1);tick(s,2);}
        uint64_t due=now-lag*1000;
        uint64_t out=tick(s,3,false,false,true,f,2,p,due);
        bool may=armed&&p&&lag>=34&&lag<200&&f>=180&&f<=281&&lag>280.748-f-50;
        assert(out>=due && (out==due || out<=now) && may==(out>due));
        n++;changes+=out!=due;
    }
    std::printf("checked=%u eligible=%u observed_example=%llu us\n",n,changes,
       static_cast<unsigned long long>(r-orig));

    // At three different counter frequencies, 499 ms remains inside the
    // release window. At 500 ms even the first correction must be refused.
    for (uint64_t rate : std::array<uint64_t,3>{1000000,10000000,1000000000}) {
        for (unsigned elapsed : {499u,500u}) {
            AcAudioRelease state{};
            auto frame = [&](unsigned index, uint64_t t, bool fast, bool muted) {
                const uint64_t prior = t - rate * 84 / 1000;
                return state.step(index,7,fast,muted,!fast,true,t,prior,rate,
                                  1000./60.,184.,180.,281.) - prior;
            };
            assert(!state.tracking());
            assert(frame(1,rate,true,true)==0 && state.tracking());
            assert(frame(2,rate,false,true)==0 && state.left==30);
            auto correction = frame(3,rate+rate*elapsed/1000,false,false);
            if (elapsed==500) {
                assert(correction==0 && !state.tracking());
            } else {
                const auto expected=rate * 37 / 1000;
                assert(correction>=expected && correction<=expected+1);
            }
        }
    }
    // Fast input without a discarded audio field never arms the guard.
    AcAudioRelease unsunk{};
    assert(tick(unsunk,1,true,false,false)==orig && unsunk.tracking());
    assert(tick(unsunk,2,false,false)==orig && !unsunk.tracking());
    assert(tick(unsunk,3)==orig);
    return 0;
}
