// Exercise the real AC1 trigger and reader using generated blank Mode 2
// sectors. No player, game, saves or media required. Build with C++17 -pthread.
#include "../psxrecomp/runtime/src/ac_preload_reader.hpp"
#include <cassert>
#include <chrono>
#include <cstring>
#include <memory>
#include <thread>
using namespace AcPreload;

namespace {
struct Source {
    bool open(const std::string& name, unsigned revision) {
        return name=="test" && (revision==10 || revision==11);
    }
    bool raw(unsigned lba,uint8_t* dst) {
        std::memset(dst,0,2352);
        dst[15]=2;
        std::memcpy(dst+24,&lba,sizeof(lba));
        return true;
    }
};
using Worker=Engine<Source>;
template<class F> void until(F ready) {
    auto end=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while (!ready()) {
        if (std::chrono::steady_clock::now()>=end) std::abort();
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
}
unsigned id(uint64_t v) { return unsigned(v>>22)&63u; }
void check(Worker& w,uint32_t kit) {
    const auto revision=w.discRevision();
    auto* entry=menuEntry(Plan::testStart);
    assert(entry && candidates.contains(entry->pc));
    Signals s;
    s.resume();
    auto observe=[&](uint32_t pc,uint32_t ra,bool live=false) {
        const auto event=s.observe(revision,pc,ra,255,255,live);
        w.dispatch(event,s.request,kit);
        return event;
    };
    assert(observe(entry->pc,entry->caller+4)==Event::None && !w.loadingStatus());
    assert(observe(entry->pc,entry->caller)==Event::Menu && s.awaitingControl());
    if (revision==11) assert(!s.allowReprintDiscovery());
    auto first=w.loadingStatus();
    assert(first>>32 && (first&2047) && id(first)==garageTestDestination);
    assert(!(first&(3ull<<30)) && !((first>>11)&2047));
    assert(observe(entry->pc,entry->caller)==Event::None);
    assert(observe(0x79610,0x795c0)==Event::None);
    assert(observe(0x79610,0x795c4,true)==Event::None);
    until([&]{return w.loadingStatus()&(1u<<28);});
    const auto* batch=w.batch();
    assert(batch && ((first>>32)==(w.loadingStatus()>>32)));
    assert(!kit || batch->equipment.count>0);
    unsigned n=0;
    Block bytes{};
    for (auto list:{batch->equipment,batch->spans})
        for (unsigned j=0;j<list.count;++j) {
            auto range=batch->range(list.start+j);
            for (unsigned k=range.length;k>0;--k) {
                const auto sector=range.start+k-1;
                assert(w.read(sector,false,bytes.data()));
                assert(!std::memcmp(&sector,bytes.data(),sizeof(sector)));
                assert(w.read(sector,true,bytes.data()));
                ++n;
                assert(((w.loadingStatus()>>11)&2047)==n);
            }
        }
    assert(n==(first&2047) && !(w.loadingStatus()&(1u<<29)));
    w.finishLoading();
    assert(!w.loadingStatus());
    assert(observe(0x79610,0x795c0,true)==Event::Control);
    assert(!s.awaitingControl() && !w.batch());
    if (revision==11) {
        assert(s.outsidePilot && !s.allowReprintDiscovery());
        // A repeated control marker and the wrong caller cannot reopen discovery.
        assert(observe(0x79610,0x795c0,true)==Event::None);
        assert(observe(0x8aa14,0x8ab5c)==Event::None);
        assert(!s.allowReprintDiscovery());
        auto restore=s, board=s;
        restore.resume();
        assert(restore.allowReprintDiscovery());
        board.observe(11,0x883e4,0x883b8,255,255,false);
        assert(board.allowReprintDiscovery());
        assert(observe(0x8aa14,0x8ab58)==Event::None);
        assert(!s.allowReprintDiscovery());
        auto after=s;
        assert(after.observe(11,0x883e4,0x883b8,255,255,false)==Event::None);
        assert(after.allowReprintDiscovery());
        Signals plain;
        plain.observe(11,0x8aa14,0x8ab58,255,255,false);
        assert(plain.allowReprintDiscovery());
    }
    assert(observe(entry->pc,entry->caller)==Event::Menu);
    assert((first>>32)!=(w.loadingStatus()>>32));
    assert(observe(Plan::exits[0].pc,Plan::exits[0].caller)==Event::Cancel);
    assert(!w.loadingStatus() && !s.awaitingControl());
    if (revision==11) assert(s.allowReprintDiscovery());
}
}
int main() {
    static_assert(garageTestDestination<64 && garageTestDestination>50);
    assert(!mission(garageTestDestination));
    auto w=std::make_unique<Worker>("test",10);
    until([&]{return w->available();});
    for (auto m:Plan::menus) if (m.id!=Plan::testStart) {
        w->dispatch(Event::Menu,m.id);
        assert(!w->loadingStatus());
    }
    w->dispatch(Event::Test,0);
    assert(w->loadingStatus() && id(w->loadingStatus())==0);
    w->dispatch(Event::Sortie,5);
    assert(w->loadingStatus() && id(w->loadingStatus())==5);
    w->dispatch(Event::Cancel,0);
    check(*w,0);
    unsigned kits=0;
    for (auto k:Plan::kits) if (k.test) {check(*w,k.crc);++kits;}
    w.reset();
    auto r=std::make_unique<Worker>("test",11);
    until([&]{return r->available();});
    for (auto m:Plan::menus) if (m.id!=Plan::testStart) {
        r->dispatch(Event::Menu,m.id);
        assert(!r->loadingStatus() && !r->batch());
    }
    r->dispatch(Event::Sortie,5);
    assert(!r->loadingStatus() && !r->batch());
    check(*r,0);
    for (auto k:Plan::kits) if (k.test) check(*r,k.crc);
    std::printf("AC1 1.0/1.1 garage and %u fitted kit(s) passed, qualifier and campaign kept separate\n",kits);
}
