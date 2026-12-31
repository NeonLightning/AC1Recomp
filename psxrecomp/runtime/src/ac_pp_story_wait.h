// Project Phantasma new-pilot and card-load queues. The live routine
// and stack are checked on every grant. No guest instructions are embedded.
#pragma once
#include "ac_critical_poll.h"
extern int ac_pp_mounted_layout(void);
extern int sio1_link_active;
extern int psx_netplay_active(void);
static void pp_story_poll(const CPUState *cpu, uint32_t tcb)
{
    static const ACQueueProfile site={
        49, 0x8004f870u, 0x80093ae8u, 0x412c0, 0x412bc,
        0x93ae0, 0xecf1ad20u, 0x4f860, 0x65dfe18cu, 0x2bfb0, 0x414b602eu, 0, 0
    };
    // The retail PP card load uses the same queue service from a different
    // caller. Admit only the nine nonempty heads seen before the Nest.
    // Keep the story path unchanged for all other stacks and callers.
    if (cpu->gpr[29]==0x801ffde8u) {
        const uint8_t *mem=memory_get_ram_ptr();
        if (mem && ac_poll_word(mem,0x1ffdfcu)==0x800533e0u) {
            const uint32_t head=ac_poll_word(mem,site.head_addr);
            const uint32_t first=0x8004101cu, tail=0x800411ccu;
            if (ac1_mission_wait!=1 || head<first || head>=tail ||
                (head-first)%48u || ac_poll_word(mem,site.tail_addr)!=tail ||
                mem[head-0x80000000u]!=16 || sio1_link_active ||
                psx_netplay_active() || ac_pp_mounted_layout()!=1) {
                ac_queue_poll_reset();
                return;
            }
            ACQueueProfile load=site;
            load.caller_return=0x800533e0u;
            load.caller_pc=0x533d8u;
            load.caller_tag=0x06f1d60eu;
            ac_queue_poll(cpu,tcb,&load);
            return;
        }
    }
    ac_queue_poll(cpu,tcb,&site);
}
