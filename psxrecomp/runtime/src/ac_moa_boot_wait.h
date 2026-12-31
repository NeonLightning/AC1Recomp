// Master critical-section waits with separate witnesses for the first logo
// and the Disc 2 Extra Arena transition. Keep guest instructions on the disc.
#pragma once
#include "ac_critical_poll.h"
static void moa_boot_poll(const CPUState *cpu, uint32_t tcb)
{
    static const ACQueueProfile intro={
        27, 0x800589ecu, 0x800aac10u, 0x43fec, 0x43fe8,
        0xaac08, 0x9053ba03u, 0x589dc, 0xc3cd2652u, 0x2b4b4, 0x414b602eu,
        0x80043ce8u, 0x80043d18u
    };
    // Extra Arena uses a distinct stack and caller. Only the witnessed
    // nonempty pairs may coalesce. One wraps and another shares the
    // opening pointers, so the addresses alone cannot identify a wait.
#define MOA_EXTRA_PAIR(first, last) { \
        27, 0x800589ecu, 0x800c050cu, 0x43fec, 0x43fe8, \
        0xc0504, 0xbfca34b1u, 0x589dc, 0xc3cd2652u, 0x2b4b4, 0x414b602eu, \
        (first), (last) }
    static const ACQueueProfile extra[] = {
        MOA_EXTRA_PAIR(0x80043f28u, 0x80043f58u),
        MOA_EXTRA_PAIR(0x80043f58u, 0x80043f88u),
        MOA_EXTRA_PAIR(0x80043f88u, 0x80043fb8u),
        MOA_EXTRA_PAIR(0x80043fb8u, 0x80043ce8u),
        MOA_EXTRA_PAIR(0x80043ce8u, 0x80043d18u),
        MOA_EXTRA_PAIR(0x80043d18u, 0x80043d48u),
        MOA_EXTRA_PAIR(0x80043d48u, 0x80043d78u),
        MOA_EXTRA_PAIR(0x80043d78u, 0x80043da8u),
        MOA_EXTRA_PAIR(0x80043da8u, 0x80043dd8u),
        MOA_EXTRA_PAIR(0x80043dd8u, 0x80043e08u),
        MOA_EXTRA_PAIR(0x80043e08u, 0x80043e38u),
        MOA_EXTRA_PAIR(0x80043e38u, 0x80043e68u),
    };
#undef MOA_EXTRA_PAIR

    // A failed dispatch must end a learned sequence even if the next
    // call restores the old stack and values.
    const ACQueueProfile *site = NULL;
    if (cpu->gpr[29]==0x801ffcf8u &&
        (ac1_mission_wait==13 || ac1_mission_wait==14)) {
        site=&intro;
    } else if (ac1_mission_wait==14 && cpu->gpr[29]==0x801ffe08u) {
        switch (cpu->gpr[3]) {
        case 0x80043f28u: site=&extra[0]; break;
        case 0x80043f58u: site=&extra[1]; break;
        case 0x80043f88u: site=&extra[2]; break;
        case 0x80043fb8u: site=&extra[3]; break;
        case 0x80043ce8u: site=&extra[4]; break;
        case 0x80043d18u: site=&extra[5]; break;
        case 0x80043d48u: site=&extra[6]; break;
        case 0x80043d78u: site=&extra[7]; break;
        case 0x80043da8u: site=&extra[8]; break;
        case 0x80043dd8u: site=&extra[9]; break;
        case 0x80043e08u: site=&extra[10]; break;
        case 0x80043e38u: site=&extra[11]; break;
        default: break;
        }
    }
    if (!site) {
        ac_queue_poll_reset();
        return;
    }
    // Recheck both pointers, the CPU and memory state, pending device
    // work and code signatures before advancing any complete groups.
    ac_queue_poll(cpu,tcb,site);
}
