// Disc-relative read schedules for verified combat loads. These describe
// observed sector consumption. They never supply bytes to the emulated drive.
#pragma once
#include "ac_preload_plan.hpp"
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <iterator>

namespace AcPreload::Combat {
constexpr unsigned pp=12, moa1=13, moa2=14;
constexpr bool master(unsigned rev) { return rev==moa1 || rev==moa2; }
constexpr bool mapped(unsigned rev) { return rev==pp || master(rev); }
constexpr unsigned maxRequest=50; // 51 is the compiler's idle sentinel.
struct Route {
    uint8_t request;
    Plan::List trigger, reads;
};
struct Disc {
    unsigned revision, sectors;
    const uint32_t* directories;
    unsigned directoryCount;
    const uint8_t* digest;
    unsigned tableSector;
    const uint8_t* tableHash;
    const Plan::Extent* spans;
    unsigned spanCount;
    const Route* routes;
    unsigned routeCount;
    Plan::List mount, streams;
    Plan::Movie opening;
};
constexpr bool valid(const Disc& d, unsigned maxSectors) {
    auto inside=[&](Plan::List s) {
        return s.count && unsigned(s.start)+s.count<=d.spanCount;
    };
    auto size=[&](Plan::List s) {
        unsigned n=0;
        for (unsigned i=0;i<s.count;++i) n+=d.spans[s.start+i].length;
        return n;
    };
    if (!d.sectors || d.tableSector>=d.sectors || !d.directoryCount || !d.routeCount || d.routeCount>maxRequest+1 ||
        !inside(d.mount) || !inside(d.streams) || size(d.mount)>maxSectors) return false;
    for (unsigned i=0;i<d.directoryCount;++i)
        if (d.directories[i]>=d.sectors ||
            (i && d.directories[i]<=d.directories[i-1])) return false;
    for (unsigned i=0;i<d.spanCount;++i) {
        const auto& s=d.spans[i];
        if (!s.length || s.start>=d.sectors || s.length>d.sectors-s.start) return false;
    }
    uint64_t mask=0;
    for (unsigned i=0;i<d.routeCount;++i) {
        const auto& r=d.routes[i];
        if (r.request>maxRequest || ((mask>>r.request)&1u) ||
            !inside(r.trigger) || size(r.trigger)<2 || !inside(r.reads) ||
            size(r.reads)>maxSectors) return false;
        mask|=uint64_t(1)<<r.request;
        const auto& last=d.spans[r.trigger.start+r.trigger.count-1];
        if (last.start+last.length-1!=d.spans[r.reads.start].start) return false;
    }
    unsigned end=0;
    for (unsigned i=0;i<d.streams.count;++i) {
        const auto& s=d.spans[d.streams.start+i];
        if (s.start<end) return false;
        end=s.start+s.length;
    }
    const auto& f=d.opening;
    return !f.first || (f.previous<d.sectors && f.cue<d.sectors &&
        f.first<=f.second && f.second<f.end && f.end<=d.sectors &&
        f.capacity==Plan::film.capacity);
}

// The Arena picker can move after replay. A profile or
// a row highlight alone cannot start a hint. Observe the actual picker,
// then its launch callback or the matching commit if a poll skipped it.
// All data belongs to the current owner. Nothing is written into RAM.
struct ArenaPicker {
    static constexpr uint32_t venue=0x800bf85cu, launch=0x800c0878u;
    static constexpr unsigned ramLimit=0x200000;
    unsigned revision=0, group=0, opponent=0, owner=0;
    std::array<uint8_t,18> pilot{};
    uint64_t seen=0;
    bool confirmed=false;

    bool sample(unsigned rev,const uint8_t* ram,uint64_t now) {
        if (!ram || !master(rev)) { *this={}; return false; }
        auto word=[&](unsigned at) {
            return uint32_t(ram[at]) | uint32_t(ram[at+1])<<8 |
                   uint32_t(ram[at+2])<<16 | uint32_t(ram[at+3])<<24;
        };
        // The object used on Disc 1 can also host the Disc 2 picker
        // after Assembly. Disc 2 can move it again after a replay.
        // Reject multiple live owners even if their selections agree.
        auto live=[&](unsigned at) {
            return ram[at-0x78]==1 && !ram[at-0x77] &&
                   word(at-4)==0x800bb93cu && word(at+4)==0x80057c24u;
        };
        unsigned slot=live(0x1b2120u) ? 0x1b2120u : 0u;
        if (rev==moa2) {
            for (unsigned other : {0x1b1f40u,0x1b2210u}) {
                if (!live(other)) continue;
                if (slot) { *this={}; return false; }
                slot=other;
            }
        }
        const auto callback=slot ? word(slot) : 0u;
        const auto* current=ram+0x3eb0e;
        // Shorter pilots leave bytes of the preceding name after the NUL.
        auto samePilot=[&](const uint8_t* expected) {
            for (unsigned i=0;i<pilot.size();++i) {
                if (current[i]!=expected[i]) return false;
                if (!current[i]) break;
            }
            return true;
        };
        if (callback==venue) {
            *this={};
            const unsigned cls=ram[slot+101];
            constexpr unsigned counts[]={49,9,9,9,9,15,30,9,19};
            if (ram[0x3ea7c] || !*current || cls>=std::size(counts) ||
                ((rev==moa1)!=(cls==0)) || word(slot+92)!=0x8004b67du+cls ||
                ram[slot+103]!=counts[cls]+1 || ram[slot+112]>5) return false;
            const unsigned count=counts[cls];
            const unsigned start=cls || !ram[slot+100] ? 0 : 15;
            const unsigned pos=start+ram[slot+112]+ram[slot+113];
            if (pos>count || (!cls && (ram[slot+100]>1 || (!start && pos>=15)))) return false;
            const uint32_t names=word(slot+68), table=word(slot+72);
            if (table<0x80100000u || table>=0x801b0000u || (table&3u) ||
                names<table+12*(count+1) || names>=0x801b0000u ||
                word(slot+76)!=table+12*start) return false;
            // The player's row moves up on victory. The other records retain
            // their logical IDs. Champion and Guest have no tracked ladder.
            const unsigned rows=table-0x80000000u;
            const bool ranked=cls!=5 && cls!=6;
            unsigned next=0, player=0;
            for (unsigned i=0;i<=count;++i) {
                const unsigned item=ram[rows+12*i+8];
                if (item==count+1) {
                    if (player) return false;
                    player=i+1;
                } else if (item>=count || item!=next++) return false;
            }
            if (!player || (ranked && player!=ram[0x4b67d+cls])) return false;
            const unsigned row=rows+12*pos;
            const unsigned id=ram[row+8];
            if (id>=count) return false;
            const unsigned name=names-0x80000000u+48*id;
            if (name+48>ramLimit || word(row)!=names+48*id ||
                word(row+4)!=names+48*id+24 ||
                !samePilot(ram+name)) return false;
            owner=slot;
            revision=rev;
            group=cls;
            opponent=id;
            std::memcpy(pilot.data(),current,pilot.size());
            seen=now;
            return false;
        }
        if (!revision) return false;
        const bool committed=ram[0x3ea7c]==1 && ram[0x3ead4]==group && ram[0x3ead5]==opponent;
        // The picker's confirm branch installs one of two callbacks. Both
        // paths converge on launch. The back button restores the profile
        // through a different branch. Allow skipped intermediate polls.
        const bool accepted=callback==0x800c00b4u || callback==0x800c0120u ||
                            callback==0x800c028cu || callback==0x800c030cu ||
                            callback==0x800c0a68u || callback==0x800c0ad8u || callback==launch;
        // Only the observed owner can confirm. Once committed the
        // menu object may retire before the drive starts reading the map.
        if (revision!=rev || (slot && slot!=owner) ||
            now-seen>(confirmed ? 6000u : 1200u) ||
            !samePilot(pilot.data()) || (ram[0x3ea7c] && !committed) ||
            (!accepted && !(confirmed && committed && !callback))) {
            *this={};
            return false;
        }
        if (!confirmed) {
            confirmed=true;
            seen=now;
        }
        return confirmed;
    }
};

// An individual read is ambiguous. Keep each matching prefix until its
// own confirmation, a seek, a cancellation or a different disc. Re-reading
// the same physical sector is allowed and cannot issue a second visit.
class Gate {
    struct Cursor { unsigned span=0, used=0; };
    std::array<Cursor,maxRequest+1> cursors{};
    uint32_t last=~0u;
    uint32_t warmup=0;
    ArenaPicker picker{};
    bool sectorHint=false;
    uint64_t expires=0;
    static uint32_t nextWarmup(bool field=false) {
        // Keep IDs distinct across gate resets and replacement drive owners.
        static std::atomic<uint16_t> serial{0};
        uint16_t n;
        do { n=uint16_t(serial.fetch_add(1,std::memory_order_relaxed)+1u); } while (!n);
        return (field ? 0x4d540000u : 0x4d410000u)|n;
    }
    // After a win the same Arena can be played back, then dismissed to
    // the Nest. Neither load is a new combat visit. The flags outlive the
    // transition, so always require the hidden actors and a matched caption.
    uint32_t outcome=0;
    uint64_t deadline=0;
    bool played=false;
    unsigned opponent=~0u;
    uint32_t replayHint(unsigned rev,const uint8_t* ram,uint64_t now) {
        constexpr unsigned sizes[]={49,9,9,9,9,15,30,9,19};
        const unsigned cls=ram ? ram[0x3ead4] : 255;
        if (!master(rev) || cls>=std::size(sizes) || (rev==moa1)!=(cls==0) ||
            ram[0x3ead5]>=sizes[cls] || ram[0x3ea7c]!=1 || ram[0x3ea92]!=1 ||
            ram[0x3eab0]!=1 || ram[0x4ac50]!=255 || !ram[0x3eb0e]) {
            played=false;
            return outcome=0;
        }
        const unsigned ticket=(cls<<8)|ram[0x3ead5];
        if (opponent!=ticket) {
            played=false;
            outcome=0;
            opponent=ticket;
        }
        auto word=[&](unsigned i) {
            return uint32_t(ram[i]) | uint32_t(ram[i+1])<<8 |
                   uint32_t(ram[i+2])<<16 | uint32_t(ram[i+3])<<24;
        };
        const auto scene=word(0x7bbae)&65535u;
        const auto actor=word(0x3eaa0);
        const auto a=word(0x1d8d70),b=word(0x1d8ee8);
        if (word(0x1b1f3c)==0x800552c0u && word(0x1b202c)==0x80068a58u &&
            ram[0x1b1ec8]==1 && !ram[0x1b1ec9] && ram[0x1b1fb8]==1 && !ram[0x1b1fb9]) {
            played=false;
            return outcome=0;
        }
        // The AP pairs refill while the last amber replay caption is
        // still being rendered. Keep its ID until the original deadline.
        // A live pair cannot start it. Unity closes that ID on the first
        // actual picture. Only a subsequent return can have a new ID.
        if (actor==0x80045198u && a && b && scene==0x1040) played=true;
        const bool returning=played && (sectorHint || scene==0x1462);
        if (!returning && (actor!=0x80045538u || a || b)) {
            if ((outcome>>16)==0x4d52u && scene==0x1040 &&
                (actor==0x80045538u || actor==0x80045198u))
                return now<deadline ? outcome : 0;
            return outcome=0;
        }
        // A subsequent slot restore may land after the previous scene
        // was already torn down. Never publish a guessed sector total.
        const unsigned code=played || scene==0x1462 ? 0x4d4eu :
                            scene==0x1040 ? 0x4d52u : 0x4d58u;
        if ((outcome>>16)!=code) {
            outcome=(code<<16)|(nextWarmup()&65535u);
            deadline=now+11000;
        }
        return now<deadline ? outcome : 0;
    }

public:
    uint32_t arenaWarmup() const { return warmup; }
    uint32_t resultHint(unsigned rev,const uint8_t* ram,uint64_t now) {
        return replayHint(rev,ram,now);
    }
    void samplePicker(unsigned rev,const uint8_t* ram,uint64_t now) {
        if (sectorHint) {
            // No more reads at all is also a lost transition. Expiring
            // presentation never advances or clears the route cursors.
            if (!expires) expires=now+6000;
            else if (now>=expires) endWarmup();
            return;
        }
        if (!picker.sample(rev,ram,now)) warmup=0;
        else if (!warmup) warmup=nextWarmup();
    }
    void endWarmup() { warmup=0; sectorHint=false; expires=0; picker={}; }
    void clear() { *this={}; }
    const Route* observe(const Disc& d,uint32_t lba) {
        if (lba==last) return nullptr;
        last=lba;
        bool arena=false, field=false, other=false, entering=false, common=false, first=false;
        for (unsigned i=0;i<d.routeCount;++i) {
            const auto& r=d.routes[i];
            auto& c=cursors[i];
            const auto* start=d.spans+r.trigger.start;
            if (lba!=start[c.span].start+c.used) {
                c={};
                if (lba!=start->start) continue;
            }
            if (++c.used==start[c.span].length) {
                c.used=0;
                if (++c.span==r.trigger.count) {
                    cursors={};
                    endWarmup();
                    return &r;
                }
            }
            // Both Master discs share the first span with A.C. Test. Only
            // the next span distinguishes Arena. Keep matching the entire
            // trigger before allowing any route, visit or speculative work.
            // A.C. Test and request 20 pulse before the first span ends.
            // Arm only the display classifier at its verified start. Neither
            // a seek nor a lone sector is allowed to open a visit.
            if (master(d.revision) && r.trigger.count==4 &&
                (r.request==0 || (r.request>=20 && r.request<=32)) &&
                start->length==4 && (!c.span || (c.span==1 && !c.used))) {
                common=true;
                first|=!c.span && c.used==1;
            } else if (master(d.revision) && (c.span>1 || (c.span==1 && c.used))) {
                const bool matchArena=r.request>=21 && r.request<=32;
                const bool matchField=r.request==0 || r.request==20;
                if (r.trigger.count==4 && (matchArena || matchField)) {
                    arena|=matchArena;
                    field|=matchField;
                    entering|=c.span==1 && c.used==1;
                } else other=true;
            }
        }
        if (other || (arena && field) || (common && (arena || field)) ||
            (!common && !arena && !field && sectorHint)) endWarmup();
        else if (common && first) {
            if (!warmup || sectorHint) warmup=nextWarmup(true);
            sectorHint=true;
            expires=0;
            picker={};
        } else if ((arena || field) && entering) {
            // Field denotes A.C. Test or the final sortie. Leave their
            // shared label neutral until the room itself disambiguates it.
            // A previous Arena picker can never name this transition.
            if (!warmup || field!=((warmup>>16)==0x4d54u)) warmup=nextWarmup(field);
            expires=0;
            sectorHint=true;
            picker={};
        }
        return nullptr;
    }
};
} // namespace AcPreload::Combat
