// The mounted drive remains the sole owner of emulation, Undub and mod
// semantics. Resolve every read against the exact verified mounted view.
#include "ac_preload_reader.hpp"
#include "ac_preload_pp.hpp"
#include "ac_preload_moa.hpp"
#include "ac_preload_render.hpp"

namespace AcPreload {
static Drive* mounted = nullptr;
static const Combat::Disc* mountedCombat=nullptr;
// Drive ownership changes only on the guest thread, after joining the
// previous reader. A rollback can restore the same revision on a new visit.
static uint64_t mountGeneration=0;
uint64_t mountEpoch() { return mountGeneration; }

// Check the mounted directory records and the data archive table. Even
// with matching track size, a different index invalidates all numeric cues.
static bool matchesLayout(GameDisc& disc,const Combat::Disc& plan) {
    if (disc.GetSectorCount()!=plan.sectors) return false;
    psx_sha256_ctx ctx;
    uint8_t data[2048], digest[32];
    psx_sha256_init(&ctx);
    for (unsigned i=0;i<plan.directoryCount;++i) {
        if (!disc.ReadSector(plan.directories[i],data)) return false;
        psx_sha256_update(&ctx,data,sizeof data);
    }
    psx_sha256_final(&ctx,digest);
    if (std::memcmp(digest,plan.digest,sizeof digest) ||
        !disc.ReadSector(plan.tableSector,data)) return false;
    psx_sha256_init(&ctx);
    psx_sha256_update(&ctx,data,sizeof data);
    psx_sha256_final(&ctx,digest);
    return !std::memcmp(digest,plan.tableHash,sizeof digest);
}

static const Combat::Disc* combatLayout(GameDisc& disc) {
    const auto count=disc.PS1::ISOReader::GetSectorCount();
    if (count==Combat::Project::Stock::disc.sectors) {
        const auto& layout=disc.liveUndub() ? Combat::Project::Undub::disc : Combat::Project::Stock::disc;
        return matchesLayout(disc,layout) ? &layout : nullptr;
    }
    if (!disc.liveUndub() && count==Combat::Project::Undub::disc.sectors) {
        const auto& layout=Combat::Project::Undub::disc;
        return matchesLayout(disc,layout) ? &layout : nullptr;
    }
    // The Master discs share a boot program, sector count and archive
    // table. Fingerprint the directory on the actual mounted view.
    return Combat::Master::identify(count,disc.liveUndub(),
        [&](const Combat::Disc& candidate) { return matchesLayout(disc,candidate); });
}

unsigned mountedRevision() {
    return mountedCombat ? mountedCombat->revision : 0;
}

extern "C" int ac_pp_mounted_layout(void) {
    if (!mountedCombat || mountedCombat->revision!=Combat::pp) return 0;
    return mountedCombat==&Combat::Project::Undub::disc ? 2 : 1;
}
struct Source {
    GameDisc reader;
    bool open(const std::string& path, unsigned revision) {
        if (mountedCombat && revision==mountedCombat->revision)
            return mounted && reader.openReadAhead(path,*mounted) &&
                   combatLayout(reader)==mountedCombat;
        const auto wanted = revision == 10 ? GameDisc::Revision::Original : GameDisc::Revision::Rerelease;
        if (GameDisc::identifyAC(path) != wanted || !mounted || !reader.openReadAhead(path,*mounted) ||
            reader.PS1::ISOReader::GetSectorCount() != 223112u) return false;
        psx_sha256_ctx ctx;
        psx_sha256_init(&ctx);
        uint8_t block[2048], digest[32];
        for (auto lba : Plan::directories) {
            if (!reader.PS1::ISOReader::ReadSector(lba,block)) return false;
            psx_sha256_update(&ctx,block,sizeof block);
        }
        psx_sha256_final(&ctx,digest);
        return !std::memcmp(digest,Plan::opening[revision == 11 ? 1 : 0].digest,sizeof digest);
    }
    bool raw(unsigned lba, uint8_t* dst) { return reader.ReadRawSector(lba,dst); }
};

static std::unique_ptr<Engine<Source>> engine;
#ifdef AC1_FMV_WINDOW
// Mounted reads only. Sector coordinates include a live Undub relocation.
// The reader's worker uses its own private drive and never owns the cursor.
// Publishing the sector and stream together prevents a reader from observing
// a new location with the old film's identity. Stream zero keeps the existing
// opening-only handoff and cut timing. Other tags affect precision only.
struct FilmWindows {
    static constexpr unsigned mask=(1u<<24)-1;
    std::array<Plan::Extent,std::size(Plan::movies)> extra{};
    Plan::Movie opening{};
    unsigned count=0;

    void configure(const DriveLayout& layout, unsigned sectors) {
        *this={};
        const Plan::Extent* films=layout.movies;
        unsigned n=std::size(layout.movies);
        if (const auto* d=layout.combat) {
            if (!Combat::mapped(d->revision) || !d->spans || sectors!=d->sectors) return;
            const bool project=d->revision==Combat::pp;
            if (project && !layout.projectAudio) return;
            const unsigned tracks=project ? std::size(Plan::audio) : 23u;
            const auto s=d->streams;
            if (s.count!=tracks+5 || unsigned(s.start)+s.count>d->spanCount) return;
            n=s.count-tracks;
            films=d->spans+s.start+tracks;
            // Master opens on its second STR. The credits and ending
            // must never inherit the opening cut or menu timing.
            if (!project && (films[1].start!=d->opening.first ||
                films[1].start+films[1].length!=d->opening.end)) return;
            opening=d->opening;
        } else opening=layout.film;
        if (sectors>mask || n>extra.size()) return;
        unsigned end=0,used=0;
        for (unsigned i=0;i<n;++i) {
            const auto& f=films[i];
            if (!f.length || f.start<end || f.start>=sectors ||
                f.length>sectors-f.start) return;
            end=f.start+f.length;
            if (f.start>=opening.first && end<=opening.end) continue;
            if (f.start<opening.end && end>opening.first) return;
            extra[used++]=f;
        }
        count=used;
    }
    unsigned cursor(unsigned lba) const {
        if (lba>=opening.first && lba<opening.end) return lba;
        for (unsigned i=0;i<count;++i) {
            if (lba<extra[i].start) break;
            if (lba-extra[i].start<extra[i].length)
                return ((i+1u)<<24) | lba;
        }
        return 0;
    }
};
static FilmWindows filmWindows;
static std::atomic<unsigned> movieCursor{0};
extern "C" unsigned ac_movie_cursor(unsigned* stream) {
    const unsigned current=movieCursor.load(std::memory_order_relaxed);
    *stream=current>>24;
    return current & FilmWindows::mask;
}
extern "C" unsigned ac_opening_cursor(void) {
    unsigned stream;
    const unsigned lba=ac_movie_cursor(&stream);
    return stream ? 0u : lba;
}
#endif

void stop() {
#ifdef AC1_FMV_WINDOW
    movieCursor.store(0,std::memory_order_relaxed);
    filmWindows={};
#endif
    Render::clear();
    engine.reset();
}

uint64_t loadingStatus() {
    return engine ? engine->loadingStatus() : 0;
}
uint32_t arenaWarmup(unsigned revision,const uint8_t* ram,uint64_t now) {
    return engine && mountedCombat && revision==mountedCombat->revision &&
        engine->discRevision()==revision ? engine->arenaWarmup(ram,now) : 0;
}
void finishLoading() {
    if (engine) engine->finishLoading();
}

static void attach(Drive* drive) {
    // A temporary remount during a failed restore must not reuse sectors
    // from another object, even when the disc count happens to match.
    stop();
    ++mountGeneration;
    mounted = drive;
    mountedCombat=nullptr;
    try { if (drive) mountedCombat=combatLayout(*drive); }
    catch (...) { /* Unrecognized mounts retain ordinary demand reads. */ }
}

// A verified live Undub has its own sector numbering. Keep all progress
// and all data reads in that address space. The sizes of voice sections
// inside the mission archive change independently, so relocating a whole
// mission by one constant offset would drop some of the requested data.
static bool undubLayout(GameDisc& disc,DriveLayout& layout) {
    if (!disc.liveUndub() || disc.GetSectorCount()!=526419936u/2352u ||
        disc.PS1::ISOReader::GetSectorCount()!=223112u) return false;
    uint8_t original[2048],translated[2048],directory[2048];
    constexpr unsigned base=72189, relocated=72765;
    if (!disc.PS1::ISOReader::ReadSector(base,original) ||
        !disc.ReadSector(relocated,translated) || !disc.ReadSector(123,directory)) return false;
    auto u16=[](const uint8_t* p){return unsigned(p[0]) | (unsigned(p[1])<<8);};
    auto u32=[&](const uint8_t* p){return u16(p) | (u16(p+2)<<16);};
    const auto count=u16(original);
    if (count!=205 || u16(translated)!=count || u16(original+2)!=1 ||
        u16(translated+2)!=1 || u16(original+2+count*2)!=13142 ||
        u16(translated+2+count*2)!=13421) return false;
    for (unsigned i=1;i<=count;++i) {
        if (u16(original+2*i)>u16(original+2*i+2) ||
            u16(translated+2*i)>u16(translated+2*i+2)) return false;
    }
    auto boundary=[&](unsigned offset) {
        if (!offset) return 0u;
        for (unsigned i=1;i<=count+1;++i)
            if (u16(original+2*i)==offset) return u16(translated+2*i);
        return ~0u;
    };
    layout.shift=855;
    for (unsigned i=0;i<layout.ranges.size();++i) {
        auto& r=layout.ranges[i];
        if (Plan::spans[i].file==0) {
            const auto first=boundary(r.start-base),last=boundary(r.start-base+r.length);
            if (last>13421 || first>=last) return false;
            r={relocated+first,static_cast<uint16_t>(last-first)};
        } else if (r.start==base-1) r.start=relocated-1;
        else if (r.start>=85331) r.start+=layout.shift;
        if (r.start+r.length>disc.GetSectorCount()) return false;
    }
    // XA files are consecutive, with lengths supplied by the live index.
    // Only accept the verified directory with the expected file count.
    unsigned next=124,track=0;
    for (unsigned i=0;i<sizeof directory && directory[i];i+=directory[i]) {
        const auto* row=directory+i;
        if (row[0]<34 || i+row[0]>sizeof directory || 33u+row[32]>row[0]) return false;
        if (row[25]&2u) continue;
        auto lba=u32(row+2),bytes=u32(row+10);
        if (track>=std::size(layout.audio) || lba!=next || !bytes ||
            bytes%2048 || bytes/2048>65535) return false;
        layout.audio[track++]={lba,static_cast<uint16_t>(bytes/2048)};
        next+=bytes/2048;
    }
    if (track!=std::size(layout.audio) || next!=relocated-1) return false;
    for (auto& m:layout.movies) m.start+=layout.shift;
    auto& film=layout.film;
    film.previous+=layout.shift;
    film.cue+=layout.shift;
    film.until+=layout.shift;
    film.directory+=layout.shift;
    film.first+=layout.shift;
    film.second+=layout.shift;
    film.end+=layout.shift;
    return true;
}

bool start(const char* path, unsigned revision, const Cache& cache) {
    stop();
    const char* setting = std::getenv("AC1_PRECACHE");
    if ((setting && !std::strcmp(setting,"0")) ||
        std::getenv("AC1_RUNTIME_SCAN") || !mounted || !path || !*path ||
        (revision != 10 && revision != 11 &&
         (!mountedCombat || mountedCombat->revision!=revision))) return false;
    try {
        DriveLayout layout;
        if (mountedCombat) {
            if (mountedCombat->revision!=revision) return false;
            layout.combat=mountedCombat;
            layout.setProjectAudio();
#ifdef AC1_FMV_WINDOW
            filmWindows.configure(layout,mounted->GetSectorCount());
#endif
            engine=std::make_unique<Engine<Source>>(path,revision,cache,layout);
            const bool prepatched=!mounted->liveUndub() &&
                (mountedCombat==&Combat::Project::Undub::disc ||
                 (Combat::master(revision) && mountedCombat->sectors==Combat::Master::Disc1Undub::disc.sectors));
            std::fprintf(stderr,"[Loading] combat layout %u verified (%s), %u routes\n",
                revision,mounted->liveUndub() ? "live Undub" : prepatched ? "prepatched Undub" : "original",
                mountedCombat->routeCount);
            return true;
        }
        if (mounted->liveUndub()) {
            if (!undubLayout(*mounted,layout)) {
                std::fprintf(stderr,"[Loading] Unsupported live disc layout, using the mounted drive\n");
                return false;
            }
        } else if (mounted->GetSectorCount()!=223112u) return false;
#ifdef AC1_FMV_WINDOW
        filmWindows.configure(layout,mounted->GetSectorCount());
#endif
        engine = std::make_unique<Engine<Source>>(path,revision,cache,layout);
        std::fprintf(stderr,"[Loading] AC1 US 1.%u layout %s\n",revision-10,
                     mounted->liveUndub() ? "live Undub" : "original");
        return true;
    } catch (...) { return false; }
}

void dispatch(Event e, unsigned request, uint32_t kit) {
    if (e==Event::None) return;
    Render::clear();
    if (engine) engine->dispatch(e,request,kit);
    if ((e==Event::Test || e==Event::Sortie) && engine && engine->available() && engine->batch())
        Render::start(engine->discRevision(),e==Event::Test ? 0u : request);
}

static bool read(Drive* drive, unsigned lba, bool raw, uint8_t* dst) {
#ifdef AC1_FMV_WINDOW
    if (engine && drive==mounted) {
        movieCursor.store(raw ? filmWindows.cursor(lba) : 0u,std::memory_order_relaxed);
    }
#endif
    return engine && drive == mounted && engine->read(lba,raw,dst);
}
} // namespace AcPreload
