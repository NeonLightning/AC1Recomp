#pragma once
#include "ac_preload.hpp"
#include "ac_preload_combat.hpp"
#include <cstdlib>
#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

namespace AcPreload {
using Block = std::array<uint8_t,2352>;
constexpr unsigned maxSectors = 1536;
constexpr unsigned maxFiles = 96;
constexpr unsigned maxBytes = 64u << 20;

constexpr bool valid(const Plan::Job& job) {
    const auto spans = job.spans;
    const auto modules = job.modules;
    static_assert(std::size(Plan::audio) <= 32);
    if ((uint64_t(job.primes) >> std::size(Plan::audio)) != 0) return false;
    if (!spans.count || spans.start + spans.count > std::size(Plan::spans) ||
        modules.count > maxFiles || modules.start + modules.count > std::size(Plan::modules)) return false;
    unsigned n = 0;
    for (unsigned i = 0; i < spans.count; ++i) {
        const auto s = Plan::spans[spans.start+i];
        if (!s.count || s.file >= std::size(Plan::files) ||
            s.offset+s.count > Plan::files[s.file].length || s.count > maxSectors-n) return false;
        n += s.count;
    }
    for (unsigned i = 0; i < modules.count; ++i)
        if (Plan::modules[modules.start+i] >= std::size(Plan::keys)) return false;
    return true;
}
template<size_t N> constexpr bool sortedTracks(const Plan::Extent (&tracks)[N]) {
    unsigned end = 0;
    for (auto track : tracks) {
        if (track.start < end || !track.length || track.start >= 223112u ||
            track.length > 223112u-track.start) return false;
        end = track.start + track.length;
    }
    return true;
}

template<size_t N> constexpr const Plan::Extent* findTrack(
        const Plan::Extent (&tracks)[N], uint32_t lba) {
    if (lba < tracks[0].start || lba >= tracks[N-1].start + tracks[N-1].length) return nullptr;
    unsigned lo = 0, hi = N;
    while (lo < hi) {
        const unsigned mid = lo + (hi-lo)/2;
        const auto& r = tracks[mid];
        if (lba < r.start) hi = mid;
        else if (lba-r.start >= r.length) lo = mid+1;
        else return &r;
    }
    return nullptr;
}

constexpr bool all_valid() {
    constexpr auto film = Plan::film;
    if (film.first >= film.second || film.second >= film.end || film.end > 223112u ||
        !film.capacity || film.capacity > maxSectors) return false;
    if (!valid(Plan::missionReturn)) return false;
    if (!sortedTracks(Plan::audio) || !sortedTracks(Plan::movies)) return false;
    for (auto f : Plan::files)
        if (f.start >= 223112u || f.length > 223112u-f.start) return false;
    for (const auto& d : Plan::opening)
        if (!valid(d.registration) || !valid(d.test) || !valid(d.garage)) return false;
    for (const auto& m : Plan::missions)
        if (!valid(m.briefing) || !valid(m.map)) return false;
    if (!Plan::kitLength || Plan::kitStart + Plan::kitLength > 0x200000u) return false;
    for (const auto& k : Plan::kits)
        if (!k.crc || !valid(k.job) || k.job.modules.count) return false;
    unsigned last = 0;
    for (const auto& entry : Plan::menus) {
        if (entry.id != ++last || !valid(entry.job) || !entry.pc || !entry.caller ||
            ((entry.pc|entry.caller)&3u)) return false;
    }
    if (last < Plan::shop || !Plan::shop) return false;
    unsigned prev = 0;
    for (auto& entry : Plan::previews) {
        if (!entry.id || entry.cue <= prev || !valid(entry.job)) return false;
        prev = entry.cue;
        bool resident = false;
        auto list = Plan::menus[Plan::shop-1].job.spans;
        for (unsigned i=0; i<list.count; ++i) {
            auto span = Plan::spans[list.start+i];
            auto delta = entry.cue - (Plan::files[span.file].start + span.offset);
            if (delta < span.count) resident = true;
        }
        if (!resident) return false;
    }
    return true;
}
static_assert(all_valid(), "Bad AC1 read-ahead spans");

// The shared menu blocks retain boot priority in the worker. The sorted
// directory below answers a CD request without scanning the phase list.
constexpr unsigned menuIndex(uint32_t lba) {
    if (lba < Plan::lookup[0].first ||
        lba >= Plan::lookup[std::size(Plan::lookup)-1].first +
               Plan::lookup[std::size(Plan::lookup)-1].count) return maxSectors;
    unsigned lo = 0, hi = unsigned(std::size(Plan::lookup));
    while (lo < hi) {
        const unsigned mid = lo + (hi-lo)/2;
        const auto& r = Plan::lookup[mid];
        if (lba < r.first) hi = mid;
        else if (lba-r.first >= r.count) lo = mid+1;
        else return r.offset + lba-r.first;
    }
    return maxSectors;
}

constexpr bool validMenu() {
    if (!valid(Plan::menu) || Plan::menu.primes ||
        !valid(Plan::boot) || Plan::boot.modules.count) return false;
    unsigned prev = 0, sum = 0, offset = 0;
    for (auto r : Plan::lookup) {
        if (r.first < prev || !r.count || r.first >= 223112u || r.count > 223112u-r.first) return false;
        prev = r.first + r.count;
        sum += r.count;
    }
    const auto list = Plan::menu.spans;
    for (unsigned i = 0; i < list.count; ++i) {
        const auto s = Plan::spans[list.start+i];
        const auto first = Plan::files[s.file].start + s.offset;
        for (unsigned j = 0; j < s.count; ++j)
            if (menuIndex(first+j) != offset++) return false;
    }
    return offset == sum;
}

static_assert(validMenu(), "AC1 menu lookup differs from its ordered sectors");

// Entries are physical sectors on this particular mount. The worker and
// the consumer must use the same addresses, including changed voice spans.
constexpr unsigned audioLead=8;
struct DriveLayout {
    const Combat::Disc* combat=nullptr;
    Plan::Extent audio[std::size(Plan::audio)]{};
    Plan::Extent movies[std::size(Plan::movies)]{};
    Plan::Movie film=Plan::film;
    std::array<Plan::Extent,std::size(Plan::spans)> ranges{};
    unsigned shift=0;
    bool projectAudio=false;
    // Only verified PP mounts call this. Their first 20 stream records
    // cover the XA directory. The following five belong to the films.
    void setProjectAudio() {
        projectAudio=false;
        if (!combat || combat->revision!=Combat::pp || !combat->spans) return;
        constexpr auto tracks=std::size(Plan::audio);
        static_assert(tracks==20);
        const auto list=combat->streams;
        if (list.count!=tracks+5 || list.start+list.count>combat->spanCount) return;
        const auto* xa=combat->spans+list.start;
        if (xa[tracks].start!=combat->opening.first || xa[0].start!=128 ||
            (xa[10].start!=55440 && xa[10].start!=55744)) return;
        unsigned next=xa[0].start;
        for (unsigned i=0;i<tracks;++i) {
            if (xa[i].start!=next || xa[i].length<audioLead ||
                next>=combat->sectors || xa[i].length>combat->sectors-next) return;
            next+=xa[i].length;
        }
        if (next+1!=combat->tableSector) return;
        std::copy_n(xa,tracks,audio);
        projectAudio=true;
    }
    DriveLayout() {
        std::copy(std::begin(Plan::audio),std::end(Plan::audio),audio);
        std::copy(std::begin(Plan::movies),std::end(Plan::movies),movies);
        for (unsigned i=0;i<ranges.size();++i) {
            const auto& s=Plan::spans[i];
            ranges[i]={Plan::files[s.file].start+s.offset,s.count};
        }
    }
};

struct Batch {
    const DriveLayout* drive = nullptr;
    Plan::List spans{}, equipment{};
    unsigned size = 0;
    Plan::List modules{};
    uint32_t primes = 0;
    std::unique_ptr<Block[]> data;
    // There is one producer. Publish an immutable prefix to the CD thread.
    // Only the movie wraps, and only after the consumer retires a slot.
    std::atomic<unsigned> ready{0}, retired{0}, files{0};
    std::atomic<bool> finished{false}, stopped{false};
    bool movie = false, catalog = false;
    uint8_t group = 0;
    unsigned cursor = 0;
    unsigned first = Plan::film.first, end = Plan::film.end;
    unsigned hits = 0, misses = 0;

    // Host-only progress. The consumer can seek or reread a sector, and
    // worker publication is independent of the game's own CD requests.
    uint32_t serial = 0;
    unsigned destination = 0, consumed = 0;
    bool briefing = false;
    std::bitset<maxSectors> seen;
    uint64_t status() const {
        static_assert(maxSectors < (1u<<11));
        if (!serial || !size || size>maxSectors || movie) return 0;
        const bool complete = finished.load(std::memory_order_acquire);
        const bool fallback = misses || stopped.load(std::memory_order_acquire);
        // Bits 0..10 total, 11..21 requested, 22..27 destination.
        // 28 complete, 29 drive fallback, 30 briefing, 31 reserved for
        // compiler activity. High word identifies one specific visit.
        return (uint64_t(serial)<<32) | (uint64_t(briefing)<<30) |
               (uint64_t(fallback)<<29) | (uint64_t(complete)<<28) |
               (destination<<22) | (consumed<<11) | size;
    }

    Plan::Extent range(unsigned i) const {
        if (drive && drive->combat) return drive->combat->spans[i];
        if (drive) return drive->ranges[i];
        const auto& s=Plan::spans[i];
        return {Plan::files[s.file].start+s.offset,s.count};
    }
    void prepare(Plan::Job job, Plan::List extra = {},const DriveLayout* layout=nullptr) {
        drive=layout;
        spans = job.spans;
        modules = job.modules;
        primes = job.primes;
        equipment = extra;
        size = 0;
        for (const auto list : {spans,equipment})
            for (unsigned i = 0; i < list.count; ++i) size += range(list.start+i).length;
    }
    void prepareCombat(const DriveLayout& layout,Plan::List schedule) {
        drive=&layout;
        spans=schedule;
        size=0;
        for (unsigned i=0;i<spans.count;++i) size+=range(spans.start+i).length;
    }
    unsigned index(uint32_t lba) const {
        unsigned n = 0;
        for (const auto list : {spans,equipment}) for (unsigned i = 0; i < list.count; ++i) {
            const auto span = range(list.start+i);
            const auto offset = lba - span.start;
            if (offset < span.length) return n + offset;
            n += span.length;
        }
        return n;
    }
    void observed(unsigned i) {
        if (serial && i<size && !seen[i]) { seen[i]=true; ++consumed; }
    }
    bool copy(unsigned i, bool raw, uint8_t* dst) {
        observed(i);
        if (ready.load(std::memory_order_acquire) <= i) {
            ++misses;
            return false;
        }
        const Block& sector = data[movie ? i % Plan::film.capacity : i];
        // Only verified Mode 2 data uses the 24-byte header.
        if (!raw && sector[15] != 2) return false;
        std::memcpy(dst, sector.data() + (raw ? 0 : 24), raw ? 2352 : 2048);
        ++hits;
        return true;
    }
};

// Reader owns a second handle on the same mounted image. Its open() checks
// disc identity and directory layout. It never changes emulated drive state.
template<class Reader> class Engine {
    uint32_t nextSerial = 0;
    const unsigned revision;
    const std::string path;
    const Cache cache;
    const DriveLayout layout;
    Combat::Gate gate;
    const bool stats=std::getenv("AC1_PRECACHE_STATS")!=nullptr;
    std::atomic<bool> initialized{false};
    std::mutex mutex;
    std::condition_variable wake;
    bool quitting = false;
    std::shared_ptr<Batch> pending, pendingResume;
    uint64_t pendingTicket = 0;
    std::atomic<uint64_t> ticket{0};
    // Only the CD/simulation thread accesses current, previous and logoSeen.
    std::shared_ptr<Batch> current, sound, preview;
    enum class Role { Primary, Sound, Preview };
    Batch menu, boot;
    // An XA request may cross Control or Abort. Publish each bounded prefix
    // once per verified mount. It covers a burst while the worker wakes up.
    static constexpr unsigned lead = audioLead;
    using Head = std::array<Block,lead>;
    std::array<std::unique_ptr<Head>,std::size(Plan::audio)> heads;
    std::atomic<uint32_t> published{0};
    void prime(Reader& source, uint32_t bits, uint64_t id) {
        bits &= ~published.load(std::memory_order_relaxed);
        for (unsigned i = 0; bits; ++i, bits >>= 1u) {
            if (stale(id)) return;
            if (!(bits&1u) || layout.audio[i].length < lead) continue;
            std::unique_ptr<Head> prefix(new Head);
            unsigned n = 0;
            for (; n < lead; ++n) {
                if (stale(id)) return;
                if (!source.raw(layout.audio[i].start+n,(*prefix)[n].data())) break;
            }
            if (stale(id)) return;
            if (n != lead) continue;
            heads[i] = std::move(prefix);
            published.fetch_or(1u<<i,std::memory_order_release);
        }
    }
    bool readHead(uint32_t lba, uint8_t* dst) const {
        auto bits = published.load(std::memory_order_acquire);
        if (!bits) return false;
        const auto* file = findTrack(layout.audio,lba);
        if (!file || lba-file->start >= lead) return false;
        const auto slot = static_cast<unsigned>(file-layout.audio);
        if (!(bits & (1u<<slot))) return false;
        const auto& block = (*heads[slot])[lba-file->start];
        std::memcpy(dst,block.data(),block.size());
        return true;
    }
    bool readMenu(uint32_t lba, bool raw, uint8_t* dst) {
        const unsigned i = layout.shift ? menu.index(lba) : menuIndex(lba);
        if (i < menu.size) return menu.copy(i,raw,dst);
        if (raw && readHead(lba,dst)) return true;
        if (boot.size && lba <= layout.film.directory) {
            const auto j = boot.index(lba);
            if (j < boot.size) return boot.copy(j,raw,dst);
        }
        return false;
    }
    bool previous = false, logoSeen = false, inSortie = false;
    uint32_t nextRaw = 0;
    std::thread worker;

    bool stale(uint64_t id) const { return ticket.load(std::memory_order_acquire) != id; }

    void warmFiles(Batch& b, uint64_t id) {
        // No executable mappings or cache writes. Keep the dispatcher's own
        // ABI, segment, candidate ordering and live-byte checks authoritative.
        namespace fs = std::filesystem;
        auto regular = [](const fs::path& p) {
            std::error_code ec;
            return fs::is_regular_file(fs::symlink_status(p,ec)) && !ec;
        };
        if (cache.folder.empty() || cache.marker.empty() || !regular(cache.folder/cache.marker)) return;
        std::error_code ec;
        if (fs::canonical(cache.folder,ec) != cache.folder || ec) return;
        unsigned budget = maxBytes;
        std::array<char,65536> buf;
        for (unsigned i = 0; i < b.modules.count; ++i) {
            if (stale(id) || !budget) return;
            const auto key = Plan::keys[Plan::modules[b.modules.start+i]];
            char stem[32];
            std::snprintf(stem,sizeof stem,"%08X_%08X",unsigned(key.address),unsigned(key.crc));
            fs::path file = cache.folder / stem;
            if (!regular(fs::path(file).concat(".ranges"))) continue;
#ifdef _WIN32
            file += ".dll";
#else
            file += ".so";
#endif
            if (!regular(file)) continue;
            std::ifstream in(file, std::ios::binary | std::ios::ate);
            if (!in) continue;
            const auto length = in.tellg();
            if (length <= 0 || length > std::streamoff(budget)) continue;
            unsigned left = static_cast<unsigned>(length);
            in.seekg(0);
            while (left) {
                if (stale(id)) return;
                const unsigned n = left > buf.size() ? unsigned(buf.size()) : left;
                budget -= n;
                if (!in.read(buf.data(), n)) break;
                left -= n;
            }
            if (!left) b.files.fetch_add(1, std::memory_order_release);
        }
    }

    void fill(Reader& source, Batch& b, uint64_t id) {
        if (!b.data) b.data.reset(new Block[b.movie ? Plan::film.capacity : b.size]);
        if (b.movie) {
            // A full ring retries the same slot. Only a successful read
            // may advance the published prefix.
            for (unsigned i = b.ready.load(std::memory_order_relaxed); i < b.end-b.first; ) {
                if (stale(id) || b.stopped.load(std::memory_order_acquire)) return;
                if (i >= Plan::film.capacity + b.retired.load(std::memory_order_acquire)) {
                    std::unique_lock<std::mutex> lock(mutex);
                    wake.wait_for(lock, std::chrono::milliseconds(4), [&] {
                        return stale(id) || b.stopped.load(std::memory_order_acquire) ||
                               i < Plan::film.capacity + b.retired.load(std::memory_order_acquire);
                    });
                    if (stale(id)) return;
                    continue;
                }
                auto* dst = b.data[i%Plan::film.capacity].data();
                if (!(i < lead && readHead(b.first+i,dst)) && !source.raw(b.first+i,dst)) return;
                b.ready.store(++i, std::memory_order_release);
            }
            return;
        }
        unsigned n = 0;
        for (const auto list : {b.spans,b.equipment}) for (unsigned i = 0; i < list.count; ++i) {
            const auto span = b.range(list.start+i);
            const auto first = span.start;
            for (unsigned k = 0; k < span.length; ++k) {
                if (stale(id) || !source.raw(first+k,b.data[n].data())) return;
                b.ready.store(++n, std::memory_order_release);
            }
        }
        if (b.primes) prime(source,b.primes,id);
        if (revision==10 && b.modules.count) warmFiles(b,id);
        b.finished.store(true,std::memory_order_release);
    }

    void run() noexcept {
        try {
            Reader source;
            if (!source.open(path,revision)) return;
            // On a verified mount, keep one immutable copy of the common
            // title and menu inputs. More specific jobs may preempt it.
            if (layout.combat) boot.prepareCombat(layout,layout.combat->mount);
            else {
                menu.prepare(Plan::menu,{},&layout);
                if (revision == 10) boot.prepare(Plan::boot,{},&layout);
            }
            if (boot.size>maxSectors || menu.size>maxSectors) return;
            initialized.store(true,std::memory_order_release);
            if (boot.size) fill(source,boot,0);
            if (menu.size) fill(source,menu,0);
            for (;;) {
                std::shared_ptr<Batch> job, resume;
                uint64_t id;
                {
                    std::unique_lock<std::mutex> lock(mutex);
                    wake.wait(lock,[&] { return quitting || pending; });
                    if (quitting) return;
                    job = std::move(pending);
                    resume = std::move(pendingResume);
                    id = pendingTicket;
                }
                if (!stale(id)) fill(source,*job,id);
                if (!job->movie && !job->finished.load(std::memory_order_relaxed))
                    job->stopped.store(true,std::memory_order_release);
                if (resume && !stale(id)) fill(source,*resume,id);
                // Project's first mission reads CPU20 then BGM00 after
                // its data. The load fence has already been published.
                // Keep this speculative work off the progress counter.
                if (layout.projectAudio && !resume && !job->movie && job->destination==2 &&
                    job->finished.load(std::memory_order_acquire) && !stale(id)) {
                    try {
                        prime(source,1u<<10,id);
                        prime(source,1u,id);
                    } catch (...) { /* Keep ordinary streaming available. */ }
                }
            }
        } catch (...) {
            // Any resource failure leaves all requests on ordinary reads.
            initialized.store(false,std::memory_order_release);
        }
    }

    void post(std::shared_ptr<Batch> job, Role role = Role::Primary, bool keepStream = false) {
        const auto id = ticket.fetch_add(1,std::memory_order_release) + 1;
        {
            std::lock_guard<std::mutex> lock(mutex);
            pending = job;
            pendingResume = keepStream ? sound : nullptr;
            pendingTicket = id;
        }
        if (role == Role::Sound) sound = std::move(job);
        else if (role == Role::Preview) {
            sound.reset();
            preview = std::move(job);
        } else {
            if (!keepStream) sound.reset();
            preview.reset();
            current = std::move(job);
        }
        wake.notify_one();
    }

    void retireSound() {
        // The active stream can outlive a transition. Its end or a seek
        // must not cancel the next menu job on the same reader.
        sound->stopped.store(true,std::memory_order_release);
        sound.reset();
        wake.notify_one();
    }

    bool streamRead(Batch& b, bool raw, uint8_t* dst, bool audio) {
        const auto i = b.cursor++;
        const bool cached = audio && raw && i < lead && readHead(b.first+i,dst);
        if (cached) ++b.hits;
        const bool ok = cached || b.copy(i,raw,dst);
        b.retired.store(b.cursor,std::memory_order_release);
        if (b.first+b.cursor == b.end) {
            if (audio) retireSound();
            else post(nullptr);
        } else wake.notify_one();
        return ok;
    }

    const Plan::Preview* findPreview(uint32_t lba) const {
        lba-=layout.shift;
        if (lba < Plan::previews[0].cue || lba > Plan::previews[std::size(Plan::previews)-1].cue)
            return nullptr;
        for (auto& entry : Plan::previews) {
            if (entry.cue == lba) return &entry;
            if (entry.cue > lba) break;
        }
        return nullptr;
    }

    void selectPreview(const Plan::Preview& group) {
        if (preview && preview->group == group.id) return;
        if (!current->finished.load(std::memory_order_acquire)) return;
        try {
            auto next = std::make_shared<Batch>();
            next->prepare(group.job,{},&layout);
            if (next->size>maxSectors) return;
            next->group = group.id;
            post(std::move(next),Role::Preview);
        } catch (...) {}
    }

    // A single raw XA transfer can run across consecutive tracks. Keep
    // the same bounded ring until a seek, a gap or the end of the XA area.
    // Never read into a directory or movie on this evidence.
    unsigned streamEnd(const Plan::Extent* file, bool xa) const {
        auto end=file->start+file->length;
        if (xa && revision==10) {
            for (auto* it=file+1;it!=std::end(layout.audio) && it->start==end;++it)
                end+=it->length;
        }
        return end;
    }

    // An actual raw XA or unprimed movie read. At a file boundary one
    // request identifies the stream. For seeks require two consecutive
    // requests, so an isolated probe never starts a full rolling window.
    void track(unsigned lba, bool sequential) {
        const auto* file = findTrack(layout.audio,lba);
        const bool xa=file!=nullptr;
        if (!file) file = findTrack(layout.movies,lba);
        if (!file || (!sequential && lba != file->start)) return;
        const unsigned end=streamEnd(file,xa);
        if (lba+1u>=end) return;
        if (current && (current->movie || current->catalog ||
                !current->finished.load(std::memory_order_acquire))) return;
        try {
            auto next = std::make_shared<Batch>();
            next->movie = true;
            next->first = lba+1;
            next->end = end;
            post(std::move(next),Role::Sound);
        } catch (...) {}
    }
    // Serve a confirmed data request from the mounted prefix while a
    // matching route worker wakes. Never credit an unrequested sector.
    bool fromPrefix(unsigned lba,bool raw,uint8_t* dst) {
        auto at=boot.index(lba);
        return at<boot.size && boot.copy(at,raw,dst);
    }

    void startRoute(const Combat::Route& r) {
        try {
            auto next=std::make_shared<Batch>();
            next->prepareCombat(layout,r.reads);
            if (!next->size || next->size>maxSectors) { clear(); return; }
            if (!++nextSerial) ++nextSerial;
            next->serial=nextSerial;
            next->destination=r.request;
            post(std::move(next));
            if (stats) std::fprintf(stderr,"[Loading] route %u visit %u queued %u sectors\n",
                                    r.request,nextSerial,current->size);
        } catch (...) { clear(); }
    }

    bool combatRead(uint32_t lba,bool raw,uint8_t* dst,bool sequential) {
        const auto& d=*layout.combat;
        // Use the same bounded ring and retirement protocol as AC1. A
        // seek or logo skip retires it immediately. No progress window
        // is visible during a stream, including on a substituted movie.
        if (sound) {
            if (raw && lba==sound->first+sound->cursor)
                return streamRead(*sound,true,dst,true);
            retireSound();
        }
        if (current && current->movie) {
            const auto& f=d.opening;
            auto& b=*current;
            if (lba==f.second && lba>b.first+b.cursor && lba-(b.first+b.cursor)<f.capacity)
                b.cursor=lba-b.first;
            if (lba==b.first+b.cursor && lba<b.end) return streamRead(b,raw,dst,false);
            clear();
        }
        if (auto* r=gate.observe(d,lba)) startRoute(*r);
        if (current) {
            auto& b=*current;
            auto i=b.index(lba);
            if (i<b.size) {
                if (b.ready.load(std::memory_order_acquire)<=i && fromPrefix(lba,raw,dst)) {
                    b.observed(i);
                    ++b.hits;
                    return true;
                }
                return b.copy(i,raw,dst);
            }
        }
        const auto& f=d.opening;
        if (!current && f.first && previous && lba==f.cue) {
            try {
                auto b=std::make_shared<Batch>();
                b->movie=true;
                b->first=f.first;
                b->end=f.end;
                post(std::move(b));
                if (stats) std::fprintf(stderr,"[Loading] opening stream primed at %u\n",lba);
            } catch (...) { clear(); }
        }
        previous=f.first && lba==f.previous;
        if (raw && (!current || (!current->movie && current->finished.load(std::memory_order_acquire)))) {
            for (unsigned i=d.streams.start;i<d.streams.start+d.streams.count;++i) {
                const auto& s=d.spans[i];
                if (lba<s.start) break;
                if ((!sequential && lba!=s.start) || lba+1>=s.start+s.length) continue;
                try {
                    auto next=std::make_shared<Batch>();
                    next->movie=true;
                    next->first=lba+1;
                    next->end=s.start+s.length;
                    post(std::move(next),Role::Sound);
                } catch (...) { /* Ordinary mounted reads stay available. */ }
                break;
            }
        }
        // Arm the ring before serving its first sector from the prefix.
        if (raw && layout.projectAudio && readHead(lba,dst)) return true;
        return fromPrefix(lba,raw,dst);
    }
public:
    Engine(std::string name, unsigned rev, Cache local = {},const DriveLayout& disc = {}) :
        revision(rev), path(std::move(name)), cache(std::move(local)), layout(disc),
        worker([this] { run(); }) {}
    ~Engine() {
        ticket.fetch_add(1,std::memory_order_release);
        {
            std::lock_guard<std::mutex> lock(mutex);
            quitting = true;
        }
        wake.notify_one();
        worker.join();
    }
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
    unsigned discRevision() const { return revision; }
    bool available() const { return initialized.load(std::memory_order_acquire); }
    const Batch* batch() const { return current.get(); }
    uint64_t loadingStatus() const {
        return current && available() ? current->status() : 0;
    }
    uint32_t arenaWarmup(const uint8_t* ram=nullptr,uint64_t now=0) {
        if (!layout.combat || !Combat::master(revision) || revision!=layout.combat->revision ||
            current || !available()) return 0;
        // Only an existing mounted reader may label replay or return.
        // It supplies no read schedule and cannot ask for fast loading.
        const uint32_t result=gate.resultHint(revision,ram,now);
        if (result) return sound ? 0 : result;
        gate.samplePicker(revision,ram,now);
        return sound ? 0 : gate.arenaWarmup();
    }
    void finishLoading() {
        gate.endWarmup();
        if (current) {
            if (stats && current->serial &&
                (layout.combat || current->destination==garageTestDestination))
                std::fprintf(stderr,"[Loading] route %u visit %u requested %u/%u hits %u misses %u\n",
                    current->destination,current->serial,current->consumed,current->size,
                    current->hits,current->misses);
            current->serial = 0;
        }
    }
    const Batch& common() const { return menu; }
    const Batch& mounting() const { return boot; }
    const Batch* audioBatch() const { return sound.get(); }
    const Batch* previewBatch() const { return preview.get(); }
    void clear() {
        if (layout.combat) gate.clear();
        if (current || sound) post(nullptr);
        previous = false;
        nextRaw = 0;
    }

    void dispatch(Event e, unsigned request, uint32_t kit = 0) {
        if (e == Event::None) return;
        if (layout.combat) {
            if (e==Event::Control) { finishLoading(); current.reset(); }
            else clear();
            return;
        }
        // The same call site handles both kinds of exit. Only a confirmed
        // mission has the additional results screen. Preserve that context
        // across the handoff to gameplay, never across Cancel or a load.
        const bool results = inSortie && e == Event::Menu && request == Plan::testReturn;
        if (e != Event::Control) inSortie = false;
        previous = false;
        nextRaw = 0;
        if (e == Event::Control && sound) {
            current.reset();
            return;
        }
        if (!available() || e == Event::Control || e == Event::Cancel) {
            clear();
            return;
        }
        auto& d = Plan::opening[revision == 11 ? 1 : 0];
        const Plan::Job* job = nullptr;
        if (e == Event::Register) job = &d.registration;
        if (e == Event::Test) job = &d.test;
        if (e == Event::Garage) job = &d.garage;
        const bool garage = e == Event::Menu && request == Plan::testStart;
        if (revision == 11 && garage) job = &Plan::menus[Plan::testStart-1].job;
        if (revision == 10) {
            if (e == Event::Results && request == Plan::testReturn) job = &Plan::missionReturn;
            if (e == Event::Menu) {
                if (auto* entry = menuEntry(request))
                    job = results ? &Plan::missionReturn : &entry->job;
            }
            const auto* m = e == Event::Menu ? nullptr : mission(request);
            if (m && e == Event::Briefing && request != 49) job = &m->briefing;
            if (m && e == Event::Sortie) {
                inSortie = true;
                job = &m->map;
            }
        }
        if (!job) { clear(); return; }
        try {
            auto next = std::make_shared<Batch>();
            Plan::List extra{};
            // Only the matching verified loadout may add a P0 tail. A hint
            // never controls guest state or changes the requested LBA.
            if ((revision == 10 || garage) && kit) {
                for (const auto& k : Plan::kits) {
                    if (k.crc != kit) continue;
                    if ((garage && k.test) ||
                        (e == Event::Sortie && request < 64 && ((k.missions >> request) & 1u)))
                        extra = k.job.spans;
                    break;
                }
            }
            next->prepare(*job,extra,&layout);
            if (next->size > maxSectors) next->prepare(*job,{},&layout);
            if (next->size > maxSectors) { clear(); return; }
            next->catalog = e == Event::Menu && request == Plan::shop;
            // This one garage selection enters combat. Publish the existing
            // verified job and its loadout tail as one visit, without
            // treating its menu ID as a campaign or qualifier request.
            if (garage || e == Event::Sortie || e == Event::Test || e == Event::Briefing) {
                if (!++nextSerial) ++nextSerial;
                next->serial = nextSerial;
                next->destination = garage ? garageTestDestination : e == Event::Test ? 0 : request;
                next->briefing = e == Event::Briefing;
            }
            // Qualification and Abort can return mid-sentence.
            // Keep the live ring, fill the small UI job, then continue
            // from the already published prefix on this same worker.
            const bool keep = e == Event::Garage || e == Event::Results || (e == Event::Menu && request == Plan::testReturn);
            post(std::move(next),Role::Primary,keep);
        } catch (...) { clear(); }
    }

    bool read(uint32_t lba, bool raw, uint8_t* dst) {
        const auto& film = layout.film;
        if (!available()) return false;
        const bool sequential = raw && lba == nextRaw && lba != 0;
        nextRaw = raw ? lba+1 : 0;
        if (layout.combat) return combatRead(lba,raw,dst,sequential);
        if (sound) {
            if (raw && lba == sound->first+sound->cursor) return streamRead(*sound,true,dst,true);
            retireSound();
        }
        if (!current) {
            if (raw) track(lba,sequential);
            if (!logoSeen && previous && lba == film.cue) {
                logoSeen = true;
                try {
                    auto next = std::make_shared<Batch>();
                    next->movie = true;
                    next->first=film.first;
                    next->end=film.end;
                    post(std::move(next));
                } catch (...) { clear(); }
            }
            previous = lba == film.previous;
            return readMenu(lba,raw,dst);
        }
        Batch& b = *current;
        if (!b.movie) {
            if (b.catalog) {
                if (const auto* group = findPreview(lba)) selectPreview(*group);
                if (preview) {
                    const unsigned j = preview->index(lba);
                    if (j < preview->size) return preview->copy(j,raw,dst);
                }
            }
            const unsigned i = b.index(lba);
            if (i < b.size) return b.copy(i,raw,dst);
            if (raw) track(lba,sequential);
            return readMenu(lba,raw,dst);
        }
        if (!b.cursor && ((lba >= film.cue && lba < film.until) || lba == film.directory))
            return readMenu(lba,raw,dst);
        // ACOPA can finish slightly before the end of the file. ACOPB
        // begins inside the same read-ahead window. Retire only that tail.
        if (lba == film.second && lba > film.first+b.cursor &&
            lba-(film.first+b.cursor) < film.capacity) b.cursor = lba-film.first;
        if (lba != film.first + b.cursor || lba >= film.end) {
            clear();
            return readMenu(lba,raw,dst);
        }
        return streamRead(b,raw,dst,false);
    }
};
} // namespace AcPreload
