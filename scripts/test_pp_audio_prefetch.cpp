// Test Project Phantasma's two speculative XA prefixes with generated data.
// Build with a C++17 compiler, -pthread and -O2. No game, BIOS or disc required.
#include "../psxrecomp/runtime/src/ac_preload_reader.hpp"
#include "../psxrecomp/runtime/src/ac_preload_pp.hpp"
#include <cassert>
#include <iostream>
#include <vector>
#include <stdexcept>

using namespace AcPreload;

namespace {
template<class F> void until(F ready, int line=__builtin_LINE()) {
    auto end=std::chrono::steady_clock::now()+std::chrono::seconds(4);
    while (!ready()) {
        if (std::chrono::steady_clock::now()>=end) {
            std::cerr<<"Reader timeout on line "<<line<<"\n";
            std::abort();
        }
        std::this_thread::sleep_for(std::chrono::microseconds(80));
    }
}

struct Synthetic {
    static inline std::atomic<unsigned> voiceReads{0}, musicReads{0}, blocked{0};
    static inline std::atomic<bool> pause{false};
    static inline unsigned bad=0, voice=0, stop=0;
    static void reset(unsigned start, unsigned stall=0, unsigned fail=0) {
        voiceReads=musicReads=blocked=0;
        voice=start;
        stop=stall;
        bad=fail;
        pause=stall!=0;
    }
    bool open(const std::string& name, unsigned rev) {
        return name=="fixture" && rev==Combat::pp;
    }
    static void pattern(unsigned sector, uint8_t* bytes) {
        std::memset(bytes,0xaa,2352);
        bytes[15]=2;
        std::memcpy(bytes+24,&sector,sizeof(sector));
        bytes[2351]=uint8_t(sector);
    }
    bool raw(unsigned sector, uint8_t* bytes) {
        if (sector==stop) {
            blocked.store(sector);
            until([]{return !pause.load();});
        }
        if (sector==bad) return false;
        pattern(sector,bytes);
        if (sector>=voice && sector<voice+audioLead) ++voiceReads;
        if (sector>=128 && sector<128+audioLead) ++musicReads;
        return true;
    }
};
using Worker=Engine<Synthetic>;

void route(Worker& w,const Combat::Disc& d,unsigned id) {
    const auto* r=std::find_if(d.routes,d.routes+d.routeCount,
                              [=](const Combat::Route& a){return a.request==id;});
    assert(r!=d.routes+d.routeCount);
    Block b;
    for (unsigned i=0;i<r->trigger.count;++i) {
        const auto s=d.spans[r->trigger.start+i];
        for (unsigned n=0;n<s.length;++n) w.read(s.start+n,true,b.data());
    }
    until([&]{return ((w.loadingStatus()>>22)&63u)==id &&
                     (w.loadingStatus()&(1u<<28))!=0;});
}
void expect(Worker& w, unsigned sector) {
    Block got{}, want{};
    Synthetic::pattern(sector,want.data());
    assert(w.read(sector,true,got.data()));
    assert(got==want);
}
void warm(Worker& w) {
    until([&]{return w.available() && w.mounting().finished.load();});
}
void invalid(const Combat::Disc& d) {
    DriveLayout layout;
    auto corrupt=d;
    layout.combat=&corrupt;
    auto reject=[&](int line=__builtin_LINE()) {
        layout.setProjectAudio();
        if (layout.projectAudio) {
            std::cerr<<"Unexpected prefix admission on line "<<line<<"\n";
            std::abort();
        }
        corrupt=d;
    };
    corrupt.revision=10; reject();
    corrupt.spans=nullptr; reject();
    corrupt.streams.count--; reject();
    corrupt.spanCount--; reject();
    corrupt.tableSector--; reject();
    corrupt.opening.first++; reject();
    corrupt.sectors=corrupt.tableSector-2; reject();
    std::vector<Plan::Extent> spans(d.spans,d.spans+d.spanCount);
    const unsigned begin=corrupt.streams.start;
    corrupt.spans=spans.data();
    spans[begin+10].start++; reject();
    spans[begin+10]=d.spans[begin+10];
    corrupt.spans=spans.data();
    spans[begin+11].length=audioLead-1; reject();
    corrupt.spans=spans.data();
    spans[begin+11]=d.spans[begin+11]; spans[begin+2].start++; reject();
}

void check(const Combat::Disc& d) {
    invalid(d);
    DriveLayout layout;
    layout.combat=&d;
    layout.setProjectAudio();
    assert(layout.projectAudio && audioLead==8);
    const unsigned voice=layout.audio[10].start;
    const unsigned music=layout.audio[0].start;
    assert(music==128);
    Synthetic::reset(voice,voice);
    {
        Worker w("fixture",Combat::pp,{},layout);
        warm(w);
        route(w,d,1);
        assert(!Synthetic::voiceReads && !Synthetic::musicReads);
        route(w,d,2);
        until([]{return Synthetic::blocked.load()!=0;});
        const auto finished=w.loadingStatus();
        assert(finished&(1u<<28));
        assert(Synthetic::voiceReads==0 && Synthetic::musicReads==0);
        Synthetic::pause=false;
        until([]{return Synthetic::musicReads==audioLead;});
        assert(Synthetic::voiceReads==audioLead && w.loadingStatus()==finished);
        // Wait for a new route to prove the prior worker publication completed.
        route(w,d,3);
        w.dispatch(Event::Control,0);
        assert(!w.loadingStatus());
        Block unused;
        assert(!w.read(voice,false,unused.data()));
        for (unsigned i=0;i<audioLead;++i) expect(w,voice+i);
        for (unsigned i=0;i<audioLead;++i) expect(w,music+i);
        assert(Synthetic::voiceReads==audioLead && Synthetic::musicReads==audioLead);
    }
    Synthetic::reset(voice,voice+3);
    {
        Worker w("fixture",Combat::pp,{},layout);
        warm(w); route(w,d,2);
        until([]{return Synthetic::blocked.load()!=0;});
        // A newer request must cancel the partial prefix.
        w.dispatch(Event::Cancel,0);
        Synthetic::pause=false;
        route(w,d,4);
        assert(Synthetic::voiceReads==4 && !Synthetic::musicReads);
        Block b;
        assert(!w.read(voice,true,b.data()));
    }
    Synthetic::reset(voice,0,voice+5);
    {
        Worker w("fixture",Combat::pp,{},layout);
        warm(w); route(w,d,2);
        until([]{return Synthetic::musicReads==audioLead;});
        route(w,d,3);
        assert(Synthetic::voiceReads==5);
        Block b;
        assert(!w.read(voice,true,b.data()));
        expect(w,music);
    }
    Synthetic::reset(voice);
    {
        auto disabled=layout;
        disabled.projectAudio=false;
        Worker w("fixture",Combat::pp,{},disabled);
        warm(w); route(w,d,2); route(w,d,3);
        assert(!Synthetic::voiceReads && !Synthetic::musicReads);
    }
    std::cout<<"PP audio prefetch checks passed at voice sector "<<voice<<"\n";
}
}
int main() {
    check(Combat::Project::Stock::disc);
    check(Combat::Project::Undub::disc);
}
