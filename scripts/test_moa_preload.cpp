// Synthetic mounted-view selection and route checks. No game media required.
#include "../psxrecomp/runtime/src/ac_preload_moa.hpp"
#include "../psxrecomp/runtime/src/ac_preload_pp.hpp"
#include "../psxrecomp/runtime/src/ac_preload_reader.hpp"
#include <cassert>
#include <vector>
#include <cstring>

using namespace AcPreload::Combat;
using namespace AcPreload::Combat::Master;

static void checkView(const Disc& view, unsigned backing, bool live) {
    auto accepts = [&](const Disc& candidate) {
        return candidate.sectors == view.sectors &&
               std::memcmp(view.digest, candidate.digest, 32) == 0 &&
               view.tableSector == candidate.tableSector &&
               std::memcmp(view.tableHash, candidate.tableHash, 32) == 0;
    };
    assert(identify(backing, live, accepts) == &view);
    assert(!identify(backing, live, [](const Disc&) { return false; }));
    assert(!identify(backing + 1, live, accepts));
    assert(!identify(Disc1Undub::disc.sectors, true, accepts));
    if (view.sectors == Disc1Undub::disc.sectors)
        assert(!identify(Disc1Stock::disc.sectors, false, accepts));
    else
        assert(!identify(Disc1Undub::disc.sectors, false, accepts));

    assert(view.routeCount == (view.revision == moa1 ? 33u : 13u));
    bool covered[33] = {};
    for (unsigned i = 0; i < view.routeCount; ++i) {
        const auto& route = view.routes[i];
        assert(route.request < 33 && !covered[route.request]);
        assert(view.revision == moa1 || route.request == 0 || route.request >= 21);
        covered[route.request] = true;
        Gate gate;
        uint32_t token=0;
        for (unsigned j = 0; j < route.trigger.count; ++j) {
            const auto& part = view.spans[route.trigger.start + j];
            for (unsigned k = 0; k < part.length; ++k) {
                const auto sector = part.start + k;
                const bool last = j + 1 == route.trigger.count && k + 1 == part.length;
                assert(gate.observe(view, sector) == (last ? &route : nullptr));
                const auto id=gate.arenaWarmup();
                if ((route.request>=20 || route.request==0) && !last) {
                    if (!token || (j==1 && k==0 && route.request>=21)) token=id;
                    assert((id>>16)==((route.request>=21 && j) ? 0x4d41u : 0x4d54u) && (id&65535u) && id==token);
                } else assert(!id);
                assert(!gate.observe(view, sector)); // repeated physical read
                assert(id==gate.arenaWarmup());
                if (last) assert(sector == view.spans[route.reads.start].start);
            }
        }
    }
}

static void excludeProject(const Disc& view) {
    for (unsigned i=0;i<view.routeCount;++i) {
        Gate gate;
        const auto t=view.routes[i].trigger;
        for (unsigned j=0;j<t.count;++j) {
            const auto s=view.spans[t.start+j];
            for (unsigned n=0;n<s.length;++n) {
                gate.observe(view,s.start+n);
                assert(!gate.arenaWarmup());
            }
        }
    }
}

struct Blank {
    bool open(const std::string&,unsigned rev) { return master(rev); }
    bool raw(unsigned,uint8_t* bytes) {
        std::memset(bytes,0,2352);
        bytes[15]=2;
        return true;
    }
};

static void checkWorker(const Disc& view) {
    AcPreload::DriveLayout layout{};
    layout.combat=&view;
    AcPreload::Engine<Blank> worker("fixture",view.revision,{},layout);
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while (!worker.mounting().finished.load()) {
        assert(std::chrono::steady_clock::now()<deadline);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const auto first=view.routes[view.routeCount-12];
    assert(first.request==21);
    const auto* prefix=view.spans+first.trigger.start;
    AcPreload::Block out{};
    auto read=[&](unsigned lba) { worker.read(lba,true,out.data()); };
    auto arm=[&] {
        for (unsigned k=0;k<prefix[0].length;++k) {
            read(prefix[0].start+k);
            assert((worker.arenaWarmup()>>16)==0x4d54u && !worker.loadingStatus() && !worker.batch());
        }
        read(prefix[1].start);
        assert(worker.arenaWarmup() && !worker.loadingStatus() && !worker.batch());
        return worker.arenaWarmup();
    };
    const auto id=arm();
    read(0); // unrelated seek
    assert(!worker.arenaWarmup());
    assert(arm()!=id);
    worker.dispatch(AcPreload::Event::Control,0);
    read(prefix[1].start+1);
    assert(!worker.arenaWarmup());
    arm();
    worker.dispatch(AcPreload::Event::Cancel,0);
    assert(!worker.arenaWarmup());
    const auto next=arm();
    for (unsigned j=1;j<first.trigger.count;++j) {
        for (unsigned k=(j==1);k<prefix[j].length;++k) {
            assert(worker.arenaWarmup()==next && !worker.loadingStatus() && !worker.batch());
            read(prefix[j].start+k);
        }
    }
    const auto status=worker.loadingStatus();
    assert(!worker.arenaWarmup() && (status>>32)==1u && ((status>>22)&63u)==21u);
}

static void pickerCase(const Disc& d,unsigned base,unsigned cls,unsigned first,
                       unsigned count,unsigned player,unsigned pos) {
    Gate gate;
    std::vector<uint8_t> ram(0x200000);
    constexpr unsigned roster=0x125000, names=0x125600;
    const auto row=roster+12*pos;
    const auto id=pos-(pos>=player);
    assert(player && player<=count+1 && pos<=count && pos+1!=player && id<count);
    auto write=[&](unsigned a,unsigned v) {
        for (int i=0;i<4;++i) ram[a+i]=uint8_t(v>>(8*i));
    };
    ram[base-0x78]=1;
    write(base-4,0x800bb93cu);
    write(base+4,0x80057c24u);
    write(base+68,0x80000000u+names);
    write(base+72,0x80000000u+roster);
    write(base+76,0x80000000u+roster+12*first);
    write(base+92,0x8004b67du+cls);
    ram[base+100]=first!=0;
    ram[base+101]=cls;
    ram[base+103]=count+1;
    const unsigned lineMax=(d.revision==moa2 && base==0x1b2120u) ? 4 : 5;
    ram[base+112]=pos-first>lineMax ? lineMax : pos-first;
    ram[base+113]=pos-first-ram[base+112];
    ram[0x4b67d+cls]=(cls==5 || cls==6) ? 0 : player;
    for (unsigned i=0;i<=count;++i) {
        const unsigned r=roster+12*i;
        if (i+1==player) { ram[r+8]=count+1; continue; }
        const unsigned n=i-(i>=player);
        write(r,0x80000000u+names+48*n);
        write(r+4,0x80000000u+names+48*n+24);
        ram[r+8]=n;
    }
    ram[0x3eb0e]=ram[names+48*id]='A';
    ram[0x3eb0e + 2]='Q'; // old suffix after a shorter pilot name
    auto poll=[&](unsigned callback,uint64_t now) {
        write(base,callback);
        gate.samplePicker(d.revision,ram.data(),now);
        return gate.arenaWarmup();
    };
    const auto venue=ArenaPicker::venue, launch=ArenaPicker::launch;
    assert(!poll(launch,0)); // restored in combat or stale callback
    assert(!poll(venue,1) && !poll(0x800bfde8,2) && !poll(launch,3)); // back
    assert(!poll(venue,4) && !poll(launch,1205));
    for (unsigned at:{base-0x78,base-0x77,base-4,base+4,base+68,base+72,
                      base+76,base+92,base+101,base+103,
                      base+112,row,row+4,row+8,names+48*id,0x3eb0eu,0x3ea7cu}) {
        ram[at]^=1;
        assert(!poll(venue,1500) && !poll(launch,1550));
        ram[at]^=1;
    }
    // Invalid index and a valid player row are both ineligible.
    auto reject=[&]() { assert(!poll(venue,1551) && !poll(launch,1552)); };
    ram[names+48*id+1]='B'; reject(); ram[names+48*id+1]=0; // unequal length
    ram[0x3eb0e + 1]='B'; reject(); ram[0x3eb0e + 1]=0;
    assert(!poll(venue,1551));
    ram[0x3eb0e + 2]='R';
    assert(poll(launch,1552));
    gate.clear();
    const auto line=ram[base+112],scroll=ram[base+113];
    ram[base+113]=255; reject();
    if (player-1>=first && (cls || first || player<=15)) {
        ram[base+112]=0;
        ram[base+113]=player-1-first;
        reject();
    }
    ram[base+112]=line; ram[base+113]=scroll;
    // Bad logical ID, missing sentinel, duplicate row, stale tracked rank.
    ram[row+8]=255; reject(); ram[row+8]=id;
    const auto mark=roster+12*(player-1)+8;
    ram[mark]=id; reject(); ram[mark]=count+1;
    const auto spare=roster+12*(pos==0 ? 1 : 0)+8;
    const auto saved=ram[spare];
    ram[spare]=id; reject(); ram[spare]=saved;
    if (cls!=5 && cls!=6) {
        ram[0x4b67d+cls]^=1; reject(); ram[0x4b67d+cls]^=1;
    }
    // A stale matching callback without an owner cannot be followed.
    assert(!poll(venue,1553));
    ram[base-0x78]=0;
    assert(!poll(launch,1554));
    ram[base-0x78]=1;
    assert(!poll(launch,1555));
    for (unsigned other : {0x1b1f40u,0x1b2120u,0x1b2210u}) {
        if (d.revision!=moa2 || other==base) continue;
        // Neither duplicate active candidates nor a switch of owners may
        // claim the launch. A retired object alone must not obstruct it.
        assert(!poll(venue,1556));
        std::memcpy(ram.data()+other-0x78,ram.data()+base-0x78,0xf0);
        reject();
        ram[other-0x78]=0;
        assert(!poll(venue,1557));
        ram[other-0x78]=1; ram[base-0x78]=0;
        write(other,launch);
        assert(!poll(launch,1558));
        ram[base-0x78]=1; ram[other-0x78]=0;
        write(other,venue);
        assert(!poll(venue,1559) && poll(launch,1560));
        gate.clear();
    }
    assert(!poll(venue,1561) && poll(0x800c00b4,1562));
    assert(!poll(0x800bfde8,1563) && !poll(launch,1564)); // canceled
    assert(!poll(venue,1565));
    ram[0x3eb0e]='B';
    assert(!poll(launch,1566)); // pilot changed between venue and confirm
    ram[0x3eb0e]='A';
    assert(!poll(venue,1600));
    gate.clear(); // restore, tray change or cancel
    assert(!poll(launch,1650));
    assert(!poll(venue,1700));
    const auto early=poll(0x800c0ad8,1701);
    assert(early && poll(launch,1720)==early && !poll(launch,7702));
    assert(!poll(venue,7800));
    assert(poll(launch,7801));
    ram[0x3ea7c]=1;
    ram[0x3ead4]=cls;
    ram[0x3ead5]=id^1u; // ID zero is a valid opponent
    assert(!poll(launch,7802)); // mismatched commit
    ram[0x3ea7c]=0;
    assert(!poll(venue,7900));
    const auto hint=poll(0x800c00b4,7910);
    assert(hint && hint!=early);
    for (unsigned cb:{0x800c0120u,0x800c028cu,0x800c030cu,launch})
        assert(poll(cb,7990)==hint);
    ram[0x3ea7c]=1;
    ram[0x3ead4]=cls;
    ram[0x3ead5]=id;
    ram[base-0x78]=0; // the menu retires after the handoff
    assert(poll(0,8100)==hint);
    const auto& route=d.routes[d.routeCount-12];
    const auto* prefix=d.spans+route.trigger.start;
    for (unsigned i=0;i<route.trigger.count;++i) {
        for (unsigned j=0;j<prefix[i].length;++j) {
            const bool last=i+1==route.trigger.count && j+1==prefix[i].length;
            assert(gate.observe(d,prefix[i].start+j)==(last ? &route : nullptr));
            assert(poll(0,8200+i)==(last ? 0u : hint));
        }
    }
    for (unsigned j=0;j<prefix[0].length;++j) gate.observe(d,prefix[0].start+j);
    gate.observe(d,prefix[1].start);
    assert(poll(0,8300) && !poll(0,14300));
    assert(!gate.observe(d,prefix[1].start+1) && !gate.arenaWarmup());
}


static void picker(const Disc& d) {
    if (d.revision==moa1) {
        // Disc 1 Arena and Sub-Arena. Includes first, last and shifted rows.
        pickerCase(d,0x1b2120,0,0,49,50,0);
        pickerCase(d,0x1b2120,0,0,49,15,13);
        pickerCase(d,0x1b2120,0,15,49,50,15);
        pickerCase(d,0x1b2120,0,15,49,50,48);
        pickerCase(d,0x1b2120,0,15,49,15,49);
    } else {
        // Disc 2 at first entry, then after ranked wins and roster relocation.
        pickerCase(d,0x1b1f40,1,0,9,10,8);
        // Assembly to EX Arena, selected row 4 plus scroll 4.
        for (unsigned cls : {2u,3u,4u})
            pickerCase(d,0x1b2120,cls,0,9,10,8);
        pickerCase(d,0x1b2210,1,0,9,9,7);
        pickerCase(d,0x1b2210,1,0,9,8,6);
        pickerCase(d,0x1b2210,1,0,9,7,5);
        pickerCase(d,0x1b2210,1,0,9,7,9);
        // Other built-in classes, including both unranked lists.
        constexpr unsigned counts[]={49,9,9,9,9,15,30,9,19};
        for (unsigned cls=2;cls<=8;++cls)
            pickerCase(d,0x1b1f40,cls,0,counts[cls],counts[cls]+1,counts[cls]-1);
    }
}

static void fieldTimeout(const Disc& d) {
    for(unsigned i=0;i<d.routeCount;i++) {
        const auto& r=d.routes[i];
        if (r.request!=0 && r.request!=20) continue;
        Gate gate;
        const auto* p=d.spans+r.trigger.start;
        assert(!gate.observe(d,p[0].start+1) && !gate.arenaWarmup());
        assert(!gate.observe(d,p[0].start) && gate.arenaWarmup());
        assert(!gate.observe(d,0) && !gate.arenaWarmup());
        assert(!gate.observe(d,p[0].start+2) && !gate.arenaWarmup());
        gate.clear();
        for(unsigned j=0;j<p[0].length;++j) {
            assert(!gate.observe(d,p[0].start+j));
            assert((gate.arenaWarmup()>>16)==0x4d54u);
        }
        assert(!gate.observe(d,p[1].start));
        assert((gate.arenaWarmup()>>16)==0x4d54u);
        gate.samplePicker(d.revision,nullptr,100);
        gate.samplePicker(d.revision,nullptr,6100);
        assert(!gate.arenaWarmup());
        assert(!gate.observe(d,p[1].start+1) && !gate.arenaWarmup());
    }
}

static void wrap() {
    const auto& d=Disc2Stock::disc;
    Gate gate;
    const auto* p=d.spans+d.routes[1].trigger.start;
    uint32_t last=0;
    for (unsigned i=0;i<=65536;++i) {
        gate.clear();
        for (unsigned n=0;n<p[0].length;++n) gate.observe(d,p[0].start+n);
        gate.observe(d,p[1].start);
        const auto id=gate.arenaWarmup();
        assert((id>>16)==0x4d41u && (id&65535u) && id!=last);
        last=id;
    }
}

static void afterBattle(const Disc& d) {
    std::vector<uint8_t> a(0x200000);
    auto put=[&](unsigned i,unsigned v) { for(unsigned n=0;n<4;n++)a[i+n]=uint8_t(v>>(8*n)); };
    const unsigned group=d.revision==moa1 ? 0 : 1;
    a[0x3ea7c]=a[0x3ea92]=a[0x3eab0]=1;
    a[0x3ead4]=group; a[0x3ead5]=8;
    a[0x4ac50]=255; a[0x3eb0e]='A';
    put(0x3eaa0,0x80045538u); put(0x7bbae,0x1040);
    Gate v;
    auto hint=[&](unsigned rev,uint64_t ms) { return v.resultHint(rev,a.data(),ms); };
    assert(!v.resultHint(d.revision,nullptr,1));
    assert(!hint(pp,2) && !hint(group ? moa1:moa2,3));
    for (auto i:{0x3ea7c,0x3ea92,0x3eab0,0x3ead4,0x4ac50,0x3eaa0,0x1d8d70,0x1d8ee8}) {
        a[i]^=1;
        assert(!hint(d.revision,10));
        a[i]^=1;
    }
    a[0x3ead5]=group ? 9 : 49;
    assert(!hint(d.revision,12));
    a[0x3ead5]=8;
    const auto first=hint(d.revision,13);
    assert((first>>16)==0x4d52u && (first&65535u));
    assert(!v.arenaWarmup() && hint(d.revision,14)==first);
    put(0x1d8ee8,0x400021u);
    assert(hint(d.revision,1220)==first);
    put(0x3eaa0,0x80045198u); put(0x1d8d70,0x400012u);
    assert(hint(d.revision,1401)==first && hint(d.revision,11012)==first);
    assert(!hint(d.revision,11013) && !hint(d.revision,11014) && !hint(d.revision,11015));
    Gate stray;
    assert(!stray.resultHint(d.revision,a.data(),1450));
    a[0x3ead5]=7;
    assert(!stray.resultHint(d.revision,a.data(),1460));
    a[0x3ead5]=8;
    put(0x7bbae,0x1462);
    assert((stray.resultHint(d.revision,a.data(),1461))==0);
    put(0x7bbae,0x1040);
    put(0x3eaa0,0x80045198u); put(0x1d8d70,0x400012u); put(0x1d8ee8,0x400021u);
    assert(!hint(d.revision,11016));
    put(0x3eaa0,0x80045538u); put(0x1d8d70,0u); put(0x1d8ee8,0u);
    const auto back=hint(d.revision,11017);
    assert((back>>16)==0x4d4eu && (back&65535u) && back!=first);
    put(0x7bbae,0);
    assert(hint(d.revision,11018)==back);
    v.clear();
    assert((hint(d.revision,11020)>>16)==0x4d58u);
    put(0x7bbae,0x1462u);
    assert((hint(d.revision,11021)>>16)==0x4d4eu);
    put(0x1b1f3c,0x800552c0u); put(0x1b202c,0x80068a58u);
    a[0x1b1ec8]=a[0x1b1fb8]=1;
    assert(!hint(d.revision,11022));
}


int main() {
    wrap();
    for (auto* p : {&Project::Stock::disc,&Project::Undub::disc}) excludeProject(*p);
    for (auto* d : {&Disc1Stock::disc,&Disc2Stock::disc,&Disc1Undub::disc,&Disc2Undub::disc})
        { checkWorker(*d); picker(*d); fieldTimeout(*d); afterBattle(*d); }
    for (auto* base : {&Disc1Stock::disc, &Disc2Stock::disc})
        checkView(*base, base->sectors, false);
    for (auto* patch : {&Disc1Undub::disc, &Disc2Undub::disc}) {
        checkView(*patch, Disc1Stock::disc.sectors, true);
        checkView(*patch, patch->sectors, false);
    }
}
