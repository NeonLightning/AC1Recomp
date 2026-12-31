// Compile with -std=c++17. No SDL, game data, audio device or timer needed.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <initializer_list>
#include "../psxrecomp/runtime/include/frame_pacing.h"

#include "../psxrecomp/runtime/src/ac_preload_combat.hpp"
static FramePacer s_frame_pacer{0};
static bool boot, syncAudio, locked, consuming;
static bool psx_bios_hle_boot_turbo_active() { return boot; }
static bool psx_audio_sync_enabled() { return syncAudio; }
static bool psx_selfcheck_input_locked() { return locked; }
static bool psx_start_consumer_enabled() { return consuming; }
// Use the production statement that Unity stages into the vblank callback.
static void field(bool early, unsigned flags, unsigned ac_preload_revision) {
    boot=early;
    const bool turbo_loads_active=flags&1;
    const bool quiet=!(flags&2);
    const bool ac_io=!(flags&4);
    const bool manual_turbo_requested=flags&8;
    const bool fmv_skip_active=flags&16;
    syncAudio=flags&32;
    locked=flags&64;
    consuming=flags&128;
#include "../unity/Bridge/boot-clock.inc"
}
int main() {
    unsigned edges=0;
    for (unsigned r:{0u,9u,10u,11u,12u,13u,14u,15u,31u,32u})
        for (unsigned flags=0;flags<256;++flags) {
            s_frame_pacer.next_deadline=123456789;
            field(false,0,r);
            field(true,0,r);
            field(true,0,r);
            assert(s_frame_pacer.next_deadline==123456789);
            field(false,flags,r);
            bool allow=!flags && (r>=10 && r<=14);
            assert(s_frame_pacer.next_deadline==(allow?0u:123456789u));
            s_frame_pacer.next_deadline=987654321;
            field(false,0,r);
            assert(s_frame_pacer.next_deadline==987654321);
            ++edges;
        }
    printf("%u startup deadline transitions passed including exclusions\n",edges);
}
