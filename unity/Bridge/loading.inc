#include <memory>

// Keep a single visit's prepared image references alive. Opening an image
// does not register candidates or select code owners. Lazy dispatch keeps
// its normal manifest order, ABI, pair and live-byte validation.
struct UnityImages {
    struct Release {
        void operator()(OverlayPreparedImage* image) const {
            overlay_loader_discard_prepared(image);
        }
    };
    std::array<std::unique_ptr<OverlayPreparedImage,Release>,80> images{};
    unsigned serial=0, next=0, held=0;
    uint64_t bytes=0, elapsed=0;
    uint64_t peakMs=0, peakOpening=0, releaseMs=0;
    unsigned peakFirst=0, peakLast=0, peakAttempts=0;
    static constexpr uint64_t limit=64ull*1024*1024;
    void sample(const AcPreload::MissionTable& table,uint64_t word) {
        const auto visit=unsigned(word>>32);
        const auto request=unsigned(word>>22)&63u;
        if (!visit || !table.accepts(ac_preload_revision,request) || table.folder.empty() ||
            request>=table.files.size() || (word & (7ull<<29)) ||
            __atomic_load_n(&ac_io->showing,__ATOMIC_ACQUIRE)!=visit ||
            autocompile_busy() || overlay_loader_load_frozen()) return;
        const auto& keys=table.files[request];
        if (keys.empty() || keys.size()>images.size()) return;
        if (serial!=visit) {
            // Release only our speculative references, during a loading
            // screen. The loader retains every successfully used image.
            const auto releasing=SDL_GetTicks();
            for (auto& image:images) image.reset();
            releaseMs=SDL_GetTicks()-releasing;
            serial=visit;
            next=held=peakFirst=peakLast=peakAttempts=0;
            bytes=elapsed=peakMs=peakOpening=0;
        }
        if (next==keys.size()) return;
        const unsigned first=next;
        const auto start=SDL_GetTicks();
        // Limit work between input and presentation updates. Most
        // visits finish these checks while the game reads the disc.
        unsigned attempts=0;
        uint64_t opening=0;
        for (unsigned chunk=0;chunk<4 && next<keys.size();++chunk) {
            // A miss can block on cold storage too. Check the time before
            // consuming the next slot even when the last check failed.
            if (chunk && SDL_GetTicks()!=start) break;
            const auto& key=keys[next++];
            const auto binary=table.folder/(key+AcPreload::moduleExtension);
            const auto size=table.regularBytes(binary);
            if (!size || size>limit-bytes || !table.regularBytes(table.folder/(key+".ranges"))) continue;
            const auto beforeOpen=SDL_GetTicks();
#ifdef _WIN32
            auto* image=overlay_loader_prepare_published(AcPreload::pathBytes(binary).c_str());
#else
            auto* image=overlay_loader_prepare_published(binary.c_str());
#endif
            opening+=SDL_GetTicks()-beforeOpen;
            ++attempts;
            if (image) {
                images[held++].reset(image);
                bytes+=size;
            }
        }
        const auto slice=SDL_GetTicks()-start;
        elapsed+=slice;
        if (!peakFirst || slice>peakMs) {
            peakMs=slice;
            peakOpening=opening;
            peakAttempts=attempts;
            peakFirst=first+1; // One-based, inclusive slots within this destination.
            peakLast=next;
        }
    }
};

// Briefing and sortie share one request. The compiler owns all child
// processes, including a build that outlives a cancelled briefing.
struct UnityMissions {
    AcPreload::MissionTable table;
    UnityImages prepared;
    std::filesystem::path python, helper, project, runtime;
    // Zero is a real destination. Only an absent visit is idle.
    static constexpr unsigned idle=51;
    unsigned current=idle, pending=idle, running=idle;
    unsigned planned=0, left=0;
    uint64_t nextCheck=0;
    bool buildOnLoad=false;
    // A failed load may return to the same disc on a new reader. The shared
    // verified table and policy survive, but no per-visit state or held image
    // may cross the boundary. The compiler owns any still-running child.
    uint64_t driveEpoch=0;
    void bindMaster(unsigned revision,uint64_t epoch) {
        if (!AcPreload::Combat::master(table.revision) || table.folder.empty() ||
            (driveEpoch==epoch && table.revision==revision)) return;
        current=pending=running=idle;
        planned=left=0;
        nextCheck=0;
        prepared={};
        driveEpoch=epoch;
        if (AcPreload::Combat::master(revision)) table.revision=revision;
    }
    // A shared cache can contain only the other revision's schedule. In
    // that case read the disc normally and never build against that list.
    unsigned readsOnlyRevision=0;
    unsigned policyRevision() const {
        return table.folder.empty() ? readsOnlyRevision : table.revision;
    }
    bool allowLiveCompile() const {
        // Pressure includes previous menus and boot screens. Never turn it
        // into a compiler job during a scheduled run, even on state restore.
        const unsigned revision=policyRevision();
        if (AcPreload::Combat::master(revision) && ac_master_mount) return false;
        return !revision || ac_preload_revision!=revision ||
               (revision==11 && ac_preload_signals.allowReprintDiscovery());
    }

    void sample(uint64_t word) {
        if (table.folder.empty() || !buildOnLoad) return;
        if (!table.accepts(ac_preload_revision,unsigned(word>>22)&63u)) word=0;
        if (running!=idle && !autocompile_busy()) {
            const unsigned missing=table.missing(running);
            std::fprintf(stderr,"[Loading] request %u completed, %u missing\n",running,missing);
            if (running==current) left=missing;
            running=idle;
        }
        const unsigned request=word ? unsigned(word>>22)&63u : idle;
        if (current!=request) {
            current=request;
            pending=idle;
            left=planned=table.missing(request);
            nextCheck=SDL_GetTicks()+200;
            if (request!=idle) {
                if (left && request!=running) pending=request;
                std::fprintf(stderr,"[Loading] request %u needs %u modules\n",request,left);
            }
        }
        if (pending!=idle && !autocompile_busy()) {
            if (autocompile_request_mission(AcPreload::pathBytes(python).c_str(),
                                            AcPreload::pathBytes(helper).c_str(),
                                            AcPreload::pathBytes(project).c_str(),
                                            AcPreload::pathBytes(runtime).c_str(),
                                            pending,!table.priority.empty(),table.revision)) running=pending;
            else std::fprintf(stderr,"[Loading] request %u using runtime fallback\n",pending);
            pending=idle;
        }
        // Check only the selected files. Do not scan the cache on every
        // frame or every iteration of the paused handoff loop.
        if (left && outstanding() && SDL_GetTicks()>=nextCheck) {
            left=table.missing(current);
            nextCheck=SDL_GetTicks()+200;
        }
    }
    bool outstanding() const {
#ifdef _WIN32
        // AC_DONE can still have publications waiting on this thread.
        return pending!=idle || (running!=idle && current==running && autocompile_busy());
#else
        return pending!=idle || (running!=idle && current==running && autocompile_running());
#endif
    }
    uint64_t progress(uint64_t word) const {
        if (!word || !planned || !outstanding()) return 0;
        const unsigned done=left<planned ? planned-left : 0;
        return (word & 0xffffffff00000000ull) | (uint64_t(done)<<16) | planned;
    }
};
// Cache discovery runs before the disc serial is known. Keep the two
// policy files independent even when the same AC1 cache contains both.
static UnityMissions unity_missions, unity_reprint;
static bool unity_has_schedule() {
    return !unity_missions.table.folder.empty() || !unity_reprint.table.folder.empty();
}

static void unity_select_missions(unsigned revision) {
    const bool scheduled=unity_has_schedule();
    if (revision==11) unity_missions=std::move(unity_reprint);
    if (AcPreload::Combat::master(revision))
        unity_missions.bindMaster(revision,ac_master_mount);
    unity_reprint={};
    if (unity_missions.table.revision!=revision) unity_missions={};
    if (unity_missions.table.folder.empty()) {
        // Only a recognized mounted layout with an existing, validated
        // sibling schedule gets this guard. An empty or unverified cache
        // keeps ordinary discovery. No prepared image or fast-load gate
        // can use the sibling's destinations.
        if (scheduled && (revision==10 || revision==11)) {
            unity_missions.readsOnlyRevision=revision;
            std::fprintf(stderr,"[Loading] US 1.%u schedule absent, using disc reads only. "
                                "Run Quick setup for this disc to restore the schedule.\n",revision-10);
        }
        return;
    }
    std::fprintf(stderr,"[Loading] %s schedule ready, startup replay skipped\n",
                 revision==11 ? "US 1.1 pilot" : "mission");
    std::fprintf(stderr,"[Loading] %s\n",unity_missions.buildOnLoad ?
        (unity_missions.table.priority.empty() ? "native builds on mission load" :
         "combat focused builds on mission load") : "using prepared modules, no live compiler");
}

// A launcher override wins. Older schedules have no policy. Keep those
// installs usable without implicitly opting into a multi-minute build.
enum class UnityCachePolicy { Reuse, Combat, Load };
static UnityCachePolicy unity_cache_policy(const std::filesystem::path& folder,bool pilot=false,unsigned title=10) {
    using Policy=UnityCachePolicy;
    if (const char* mode=std::getenv("AC1_MISSION_CACHE")) {
        if (!std::strcmp(mode,"combat")) return Policy::Combat;
        return !std::strcmp(mode,"load") ? Policy::Load : Policy::Reuse;
    }
    namespace fs=std::filesystem;
    std::error_code ec;
    auto file=folder/(title==13 ? "moa-missions-v1.mode" :
                      title==12 ? "pp-missions-v1.mode" :
                      pilot ? "ac1-us11-pilot-v1.mode" : "ac1-missions-v3.mode");
    if (!fs::is_regular_file(fs::symlink_status(file,ec)) || ec) return Policy::Reuse;
    const auto size=fs::file_size(file,ec);
    if (ec || (size!=5 && size!=7)) return Policy::Reuse;
    char bytes[7];
    std::ifstream in(file,std::ios::binary);
    if (!in.read(bytes,size) || in.peek()!=EOF) return Policy::Reuse;
    if (size==7 && !std::memcmp(bytes,"combat\n",7)) return Policy::Combat;
    if (size==5 && !std::memcmp(bytes,"load\n",5)) return Policy::Load;
    return Policy::Reuse;
}

template<class Hash> static void unity_prepare_missions(const std::filesystem::path& root,
        const std::filesystem::path& tools,const std::filesystem::path& python,Hash sha256,unsigned title=10) {
    namespace fs=std::filesystem;
    auto bind=[&](UnityMissions& job,bool pilot) {
        job={};
        try {
            std::error_code ec;
#ifdef _WIN32
            // CreateProcessW uses the configured toolchain working directory.
            // Resolve all four arguments here, before that directory changes.
            if (root.empty() || tools.empty() || python.empty()) return;
            const auto helper=fs::absolute(root)/"scripts/precompile_cache.py";
#else
            const auto helper=root/"scripts/precompile_cache.py";
#endif
            if (!fs::is_regular_file(fs::symlink_status(helper,ec)) || ec ||
                !job.table.load(ac_preload_cache.folder,sha256,pilot,title)) return;
            const auto mode=unity_cache_policy(job.table.folder,pilot,title);
            job.buildOnLoad=mode==UnityCachePolicy::Load;
            if (mode==UnityCachePolicy::Combat) {
                job.buildOnLoad=job.table.focus(root/"scripts/ac1_combat.txt",sha256);
                if (!job.buildOnLoad)
                    std::fprintf(stderr,"[Loading] combat list unavailable, reusing existing code\n");
            }
#ifdef _WIN32
            job.python=fs::absolute(python);
            job.project=fs::absolute(root);
            job.runtime=fs::absolute(tools).parent_path();
#else
            job.python=python;
            job.project=root;
            job.runtime=tools.parent_path();
#endif
            job.helper=helper;
        } catch (...) { job={}; }
    };
    bind(unity_missions,false);
    if (title==10) bind(unity_reprint,true);
    else unity_reprint={};
}

// The CD owner publishes one atomic snapshot. Unity may only acknowledge
// the visit it actually presented. Never gate on a future guest read, a
// render upload, an XA ring, a cache check, or a child awaiting poll_main.
static uint64_t unity_loading_sample(uint32_t returnHint=0) {
    if (!ac_io || ac_close_pending(ac_io)) return 0;
    if (ac_master_mount && unity_missions.driveEpoch!=ac_master_mount)
        unity_missions.bindMaster(ac_preload_revision,ac_master_mount);
    uint64_t word = AcPreload::loadingStatus();
    if (word || unity_missions.current!=UnityMissions::idle || unity_missions.running!=UnityMissions::idle) {
        try { unity_missions.sample(word); }
        catch (...) { unity_missions={}; }
    }
    // The global compiler may still be finishing a withdrawn mission.
    // A scheduled visit with all of its own pairs must not wait for it.
    // AC Test has no overlay build request. Live reprint discovery may
    // still be finishing an unrelated job when this read-only visit opens.
    const bool garage = ((word>>22)&63u)==AcPreload::garageTestDestination;
    if (word && !garage && (unity_missions.outstanding() ||
        (unity_missions.allowLiveCompile() && autocompile_work_running()))) word |= 1ull<<31;
    // Hint-only frames keep loading, showing and presented at zero.
    if (!word && !returnHint && AcPreload::Combat::master(ac_preload_revision) &&
        !sio1_link_active && !psx_netplay_active())
        returnHint=AcPreload::arenaWarmup(ac_preload_revision,g_psx_ram,SDL_GetTicks());
    // An attached cable has no preload visit. Pass only the LV channel
    // identity so the presenter can recognise the stock match caption.
    if (!word && sio1_link_active) returnHint=0x4c560001u;
    const uint64_t modules=word ? unity_missions.progress(word) : returnHint;
    __atomic_store_n(&ac_io->modules,modules,__ATOMIC_RELEASE);
    __atomic_store_n(&ac_io->loading,word,__ATOMIC_RELEASE);
    return word;
}

// Advance the guest only behind the matching Unity mission screen. The
// reader must have finished and the game must already be using those reads.
// A briefing, a delayed acknowledgement or a fallback keeps normal pacing.
static bool unity_mission_fast_load() {
    static const bool enabled=[] {
        const char* setting=std::getenv("AC1_FAST_MISSION_LOAD");
        return !setting || std::strcmp(setting,"0")!=0;
    }();
    if (!enabled || !ac_io || unity_missions.table.folder.empty()) return false;
    using S=AcPreload::Signals::Step;
    if (!AcPreload::Combat::mapped(ac_preload_revision) && ac_preload_signals.step!=S::Launch &&
        ac_preload_signals.step!=S::Testing) return false;
    const auto word=AcPreload::loadingStatus();
    const auto visit=unsigned(word>>32), request=unsigned(word>>22)&63u;
    if (!visit || (word & (7ull<<28))!=(1ull<<28) || !(word & (2047ull<<11)) ||
        !unity_missions.table.accepts(ac_preload_revision,request) ||
        request>=unity_missions.table.files.size() || unity_missions.table.files[request].empty() ||
        __atomic_load_n(&ac_io->showing,__ATOMIC_ACQUIRE)!=visit) return false;
    // The same request can still be compiling when the reader finishes.
    // Keep the queued audio during that visible interval too. Entry below
    // still waits for publication and rescan before allowing the first tick.
    if (autocompile_busy() || unity_missions.outstanding()) {
        if (!unity_missions.buildOnLoad || unity_missions.pending!=UnityMissions::idle ||
            unity_missions.running!=request || unity_missions.current!=request ||
            !autocompile_running()) return false;
    }
    return !sio1_link_active && !g_fast_loading_optout &&
           !cdrom_xa_stream_active() && !mdec_recently_active(8);
}

// The accelerated interval uses the runtime's discard-only SPU sink.
// Hold the playback device so its consumer cannot run past queued audio.
static bool unity_mission_audio_held=false;
static void unity_mission_audio_hold(bool hold) {
    if (hold==unity_mission_audio_held) return;
    unity_mission_audio_held=hold;
    psx_sdl_audio_set_paused(sdl_audio_device,hold);
    if (!hold) {
        present_session_reset();
        g_audio_cycle_resync=1;
    }
}

static void unity_prepare_images(uint64_t word) {
    if (!word || !ac_io || ac_close_pending(ac_io)) return;
    try { unity_missions.prepared.sample(unity_missions.table,word); }
    catch (...) { /* A failed optional map cannot block mission entry. */ }
}

// Opening a cold library can block even when all module files are present.
// Apply the normal audio decision first. A close, save restore or a different
// visit during input handling must never start work from the earlier snapshot.
static void unity_mission_tick(uint64_t sampled,bool accelerating) {
    unity_mission_audio_hold(accelerating);
    if (sampled && sampled==AcPreload::loadingStatus()) unity_prepare_images(sampled);
}

static void unity_mission_entry() {
    if (!ac_io) return;
    auto word = AcPreload::loadingStatus();
    if (!word || (word & (1ull<<30))) return;
    const auto serial = static_cast<unsigned>(word>>32);
    const auto start = SDL_GetTicks();
    auto advanced=start;
    unsigned remaining=~0u;
    bool paused = false, abort = false;
    const char* fallback = nullptr;
    // The simulation is at the first mission call, before its body. Only
    // independent workers and the presentation process can make progress.
    auto idle = [&]() {
        if (!paused) {
            paused = true;
            freeze_heartbeat_set_paused(1);
            psx_sdl_audio_set_paused(sdl_audio_device,1);
        }
        SDL_PumpEvents();
        if (ac_close_pending(ac_io) || SDL_HasEvent(SDL_EVENT_QUIT)) { abort=true; return; }
        starvation_watchdog_heartbeat();
        SDL_Delay(1);
    };
    while (!abort) {
        // Do not start additional work or wait for a disconnected Unity
        // surface. Leave cancellation and save flushing to normal shutdown.
        if (ac_close_pending(ac_io)) { abort=true; break; }
#ifdef _WIN32
        // Windows has no shared closing word. Drain one ready publication
        // while the compiler is running too, or a full FIFO can stall it.
        if (SDL_HasEvent(SDL_EVENT_QUIT)) { abort=true; break; }
        if (autocompile_busy()) autocompile_poll_main();
#else
        // Linux publication is additive. Only the owner thread may join
        // a finished compiler and make its new cache index visible.
        if (autocompile_busy() && !autocompile_running()) autocompile_poll_main();
#endif
        word=unity_loading_sample();
        if (!word || (word>>32)!=serial) { fallback="superseded"; break; }
        unity_prepare_images(word);
        const bool building = (word & (1ull<<31)) != 0 || unity_missions.outstanding();
        // A failed background read already fell back to the mounted disc.
        const bool pending = !(word & ((1ull<<28)|(1ull<<29)));
        if (!building && !pending) break;
        // A completed pair resets the stall clock. Stop only the mapped
        // child on timeout. Preserve every published pair for later visits.
        if (building && unity_missions.outstanding() && unity_missions.left<remaining) {
            advanced=SDL_GetTicks();
            remaining=unity_missions.left;
        }
        if (building ? SDL_GetTicks()-advanced>=120000u : SDL_GetTicks()-start>=1500u) {
            fallback = building ? "compiler" : "reader";
            if (building && unity_missions.running!=UnityMissions::idle &&
                autocompile_cancel_mission()) {
                // Consume the stopped request without scheduling another
                // visit before the guest has actually selected one.
                unity_missions.pending=UnityMissions::idle;
                unity_missions.running=UnityMissions::idle;
            }
            break;
        }
        idle();
    }
    // A build can finish on the final simulation tick. Give new images
    // a short turn on the visible loading screen before control passes.
    // Only a productive scan may continue. Never wait for a missing file,
    // an inactive renderer, or a new worker.
    auto& images=unity_missions.prepared;
    const auto preparing=SDL_GetTicks();
    if (unity_missions.buildOnLoad && unity_missions.planned && !fallback) {
        const unsigned request=unsigned(word>>22)&63u;
        const auto& table=unity_missions.table;
        while (!abort && word && (word>>32)==serial && images.serial==serial &&
               request<table.files.size() && images.next<table.files[request].size() &&
               SDL_GetTicks()-preparing<150u && AcPreload::loadingStatus()==word) {
            const unsigned before=images.next;
            try { images.sample(table,word); }
            catch (...) { break; }
            if (images.next==before || images.next==table.files[request].size()) break;
            idle();
        }
    }
    const auto done=SDL_GetTicks();
    const auto showing=[&] { return __atomic_load_n(&ac_io->showing,__ATOMIC_ACQUIRE)==serial; };
    // A last CD read and the first update can share one emulated frame.
    // Publish the actual last count and let Unity draw it before clearing.
    // Never invent progress for an unrequested or mismatched sector.
    const unsigned seen=(word>>11)&2047, total=word&2047;
    if (total && seen==total && !fallback) {
        while (!abort && showing() && __atomic_load_n(&ac_io->presented,__ATOMIC_ACQUIRE)!=serial) {
            if (SDL_GetTicks()-done>=250u) { fallback="presentation"; break; }
            idle();
        }
    }
    // A zero-miss visit can still end partway through opening ready
    // images. Count inspected slots separately from successfully held
    // libraries. Never rescan, wait, or extend the screen for diagnostics.
    const unsigned visitRequest=unsigned(word>>22)&63u;
    const auto& visits=unity_missions.table;
    if (!abort && !fallback && serial && (word>>32)==serial &&
        (word & (15ull<<28))==(1ull<<28) && showing() &&
        !visits.folder.empty() && visits.accepts(ac_preload_revision,visitRequest) &&
        visitRequest<visits.files.size()) {
        const auto slots=visits.files[visitRequest].size();
        const bool scanned=images.serial==serial;
        const unsigned checked=scanned ? images.next : 0u;
        if (checked<slots)
            std::fprintf(stderr,"[Loading] visit %u request %u image scan %s, "
                         "checked %u/%zu held %u planned %u\n",
                         serial,visitRequest,scanned ? "incomplete" : "not started",checked,slots,
                         scanned ? images.held : 0u,
                         unity_missions.current==visitRequest ? unity_missions.planned : 0u);
    }
    // The existing total spans multiple screen updates. Report a slice
    // crossing a 60 Hz frame budget separately, without logging in the loop.
    if (images.serial==serial && (images.peakMs>=17 || images.releaseMs>=17))
        std::fprintf(stderr,"[Loading] visit %u image preparation peak %llu ms "
                     "slots %u..%u open attempts %u in %llu ms, previous references released in %llu ms\n",
                     serial,(unsigned long long)images.peakMs,
                     images.peakFirst,images.peakLast,images.peakAttempts,
                     (unsigned long long)images.peakOpening,(unsigned long long)images.releaseMs);
    if (images.serial==serial && images.held)
        std::fprintf(stderr,"[Loading] visit %u prepared %u images from %u checks in %llu ms\n",
                     serial,images.held,images.next,(unsigned long long)images.elapsed);
    // Sampling a different visit has already published its own counts.
    // Do not finish its reader or wait for an obsolete acknowledgement.
    const bool sameVisit=(word>>32)==serial && (AcPreload::loadingStatus()>>32)==serial;
    if (sameVisit) {
        AcPreload::finishLoading();
        __atomic_store_n(&ac_io->modules,0,__ATOMIC_RELEASE);
        __atomic_store_n(&ac_io->loading,0,__ATOMIC_RELEASE);
    }
    const auto closed = SDL_GetTicks();
    while (sameVisit && !abort && showing()) {
        if (SDL_GetTicks()-closed>=250u) { fallback="display"; break; }
        idle();
    }
    if (paused) {
        unity_mission_audio_held=false;
        psx_sdl_audio_set_paused(sdl_audio_device,0);
        freeze_heartbeat_set_paused(0);
        present_session_reset();
        g_audio_cycle_resync=1;
        dynres_note_savestate_loaded();
    } else unity_mission_audio_hold(false);
    std::fprintf(stderr,"[Loading] visit %u worker %llu ms display %llu ms reads %u/%u %s\n",
        serial,(unsigned long long)(done-start),(unsigned long long)(SDL_GetTicks()-done),seen,total,
        abort ? "quit" : fallback ? fallback : "ready");
}
