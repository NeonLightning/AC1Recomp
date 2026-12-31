// Disc-relative read schedules for verified combat loads. These describe
// observed sector consumption. They never supply bytes to the emulated drive.
#pragma once
#include "ac_preload_plan.hpp"
#include <array>
#include <cstdint>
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

// An individual read is ambiguous. Keep each matching prefix until its
// own confirmation, a seek, a cancellation or a different disc. Re-reading
// the same physical sector is allowed and cannot issue a second visit.
class Gate {
    struct Cursor { unsigned span=0, used=0; };
    std::array<Cursor,maxRequest+1> cursors{};
    uint32_t last=~0u;
public:
    void clear() { *this={}; }
    const Route* observe(const Disc& d,uint32_t lba) {
        if (lba==last) return nullptr;
        last=lba;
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
                    return &r;
                }
            }
        }
        return nullptr;
    }
};
} // namespace AcPreload::Combat
