/* Deterministic tests for the PP story poll. No disc, BIOS or player needed. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "cpu_state.h"
#include "interrupts.h"
#include "ac_pp_story_wait.h"

uint64_t g_guest_store_count, g_mmio_access_count, psx_cycle_count, psx_next_service_cycle;
uint64_t g_idle_skip_count, g_idle_skip_cycles, psx_device_service_calls;
uint32_t g_idle_skip_last_pc, g_idle_skip_last_quantum;
uint32_t g_psx_gcs_recip_q16, g_psx_cyc_batch, g_psx_cyc_batch_limit, *g_psx_cyc_local_acc;
uint32_t i_stat, i_mask;
int g_psx_guest_time_frozen, g_psx_savestate_pending, g_precise_mode, g_psx_call_bail;
int ac1_mission_wait, g_idle_note_suppress, g_idle_skip_enabled, g_ls_mode;
int g_ls_replay_active, g_event_step_conservative, g_psx_cyc_bb_defer, psx_in_device_service;
int g_dma_exec_depth, g_psx_track_last_store, g_psx_render_pass_active;
volatile int g_ds_recording;
uint32_t g_parity_trace_armed;
static int in_exception, deferred, replay, missing;
static uint8_t memory[2u<<20];
static CPUState cpu;
static unsigned checks;

uint8_t *memory_get_ram_ptr(void) { return missing ? NULL : memory; }
int psx_get_in_exception(void) { return in_exception; }
int psx_deferred_switch_is_pending(void) { return deferred; }
int psx_selfcheck_resim_active(void) { return replay; }
uint32_t psx_read_word(uint32_t a) { (void)a; assert(0); return 0; }
void psx_write_word(uint32_t a, uint32_t v) { (void)a; (void)v; assert(0); }
void psx_advance_cycles_slow(uint32_t n) { (void)n; assert(0); }
void psx_devices_service_to_now(void) { assert(0); }
static void put(unsigned at, uint32_t n) { memcpy(memory+at, &n, 4); }

enum { period=49, group=64*period, reserve=3*period, tcb=0x9398 };
static void step(unsigned block, unsigned expected) {
    psx_cycle_count += period;
    g_guest_store_count += 77;
    const uint64_t now=psx_cycle_count, skips=g_idle_skip_count, elapsed=g_idle_skip_cycles;
    CPUState before;
    memcpy(&before, &cpu, sizeof(cpu));
    pp_story_poll(&cpu,block);
    assert(!memcmp(&before,&cpu,sizeof(cpu)));
    assert(psx_cycle_count==now+expected);
    assert(g_idle_skip_count==skips+!!expected && g_idle_skip_cycles==elapsed+expected);
    if (expected) {
        assert(psx_cycle_count+reserve<=psx_next_service_cycle);
        assert(g_idle_skip_last_pc==cpu.gpr[31] && g_idle_skip_last_quantum==period);
    }
    ++checks;
}
static void prime(uint32_t room) {
    ac1_mission_wait=0;
    step(tcb,0);
    ac1_mission_wait=1;
    psx_next_service_cycle=psx_cycle_count+period*4+room;
    for (int j=0; j<3; ++j) step(tcb,0);
}
#define DENY(expr,reset) do { prime(20000); expr; step(tcb,0); reset; } while(0)
#define BLOCKED(flag) DENY((flag)=1, (flag)=0)

int sio1_link_active;
static int network_active, layout=1;
int psx_netplay_active(void) { return network_active; }
int ac_pp_mounted_layout(void) { return layout; }

static void check_card_route(void) {
    const unsigned story=checks;
    cpu.gpr[29]=0x801ffde8u;
    put(0x1ffdfc,0x800533e0u);
    put(0x1ffdf8,cpu.gpr[16]);
    put(0x533d8,4);
    put(0x412bc,0x800411ccu);
    for(unsigned i=0;i<=9;i++) {
        uint32_t head=0x8004101cu+48u*i;
        cpu.gpr[3]=head;put(0x412c0,head);
        memory[head&0x1fffffu]=16;
        prime(reserve+group);step(tcb,i==9?0:group);
        if(i==9)break;
        // Identical CPU values can reach a second caller. Switching in
        // either direction must start a new series of three real passes.
        put(0x1ffdfc,0x80093ae8u);
        prime(20000);
        put(0x1ffdfc,0x800533e0u);
        step(tcb,0);
        for(unsigned stay=0;stay<2;stay++)step(tcb,0);
        step(tcb,group*5);
        prime(20000);
        put(0x1ffdfc,0x80093ae8u);
        step(tcb,0);
        for(unsigned stay=0;stay<2;stay++)step(tcb,0);
        step(tcb,group*5);
        put(0x1ffdfc,0x800533e0u);

        prime(20000);step(tcb,group*5);
        prime(reserve+group-1);step(tcb,0);
        DENY(memory[head&0x1fffffu]=0,memory[head&0x1fffffu]=16);
        DENY(cpu.gpr[3]^=4,cpu.gpr[3]^=4);
        DENY(cpu.gpr[29]^=4,cpu.gpr[29]^=4);
        DENY(cpu.gpr[31]^=4,cpu.gpr[31]^=4);
        DENY(layout=0,layout=1);
        DENY(layout=2,layout=1);
        DENY(ac1_mission_wait=13,ac1_mission_wait=1);
        DENY(ac1_mission_wait=14,ac1_mission_wait=1);
        BLOCKED(network_active);BLOCKED(sio1_link_active);BLOCKED(g_psx_savestate_pending);
        BLOCKED(g_ds_recording);BLOCKED(g_parity_trace_armed);BLOCKED(psx_in_device_service);
        BLOCKED(g_idle_skip_enabled);BLOCKED(g_psx_track_last_store);BLOCKED(replay);
        DENY(g_guest_store_count++, (void)0);
        DENY(g_mmio_access_count++, (void)0);
        DENY(psx_device_service_calls++, (void)0);
        DENY(psx_next_service_cycle++, (void)0);
        DENY(psx_cycle_count++, (void)0);
        const unsigned loc[]={0x1ffdfc,0x1ffdf8,0x412c0,0x412bc,0x533d8+16,0x4f860+84,0x2bfb0+28};
        for(unsigned j=0;j<sizeof(loc)/sizeof(loc[0]);j++){
            unsigned at=loc[j];
            DENY(memory[at]^=0x20, memory[at]^=0x20);
        }
        prime(20000);ac_queue_poll_reset();
        for (unsigned j=0;j<3;j++) step(tcb,0);
        step(tcb,group*5);
    }
    // Invalid, empty and out-of-range queue entries never grant time.
    for (unsigned i=0;i<600;i++){
        uint32_t head=0x80040fc0u+i;
        if(head>=0x8004101cu && head<0x800411ccu && (head-0x8004101cu)%48==0)continue;
        cpu.gpr[3]=head; put(0x412c0,head);memory[head&0x1fffffu]=16;
        prime(20000);step(tcb,0);
    }
    printf("PP Nest wait passed %u poll checks\n",checks-story);
}

int main(void) {
    cpu.gpr[29]=0x801fffe8u;
    cpu.gpr[31]=0x8004f870u;
    cpu.gpr[3]=0x80042200u;
    cpu.gpr[16]=0x55;
    cpu.cop0[12]=0x40000401u;
    cpu.read_word=psx_read_word;
    cpu.write_word=psx_write_word;
    put(0x1ffffc,0x80093ae8u);
    put(0x1ffff8,cpu.gpr[16]);
    put(0x412c0,cpu.gpr[3]);
    put(0x412bc,0x80043300u);
    /* Deliberately meaningless marker words followed by zero padding. */
    put(0x93ae0,1); put(0x4f860,2); put(0x2bfb0,3);
    g_psx_gcs_recip_q16=65536;
    prime(reserve+group-1); step(tcb,0);
    prime(reserve+group); step(tcb,group);
    prime(reserve+3*group+1); step(tcb,3*group);
    prime(reserve+8*group); step(tcb,5*group);
    step(tcb,0);
    prime(20000); step(tcb+4,0);
    // Interrupt a learned sequence while every guest value still agrees.
    prime(20000); ac_queue_poll_reset();
    for (int i=0;i<3;++i) step(tcb,0);
    step(tcb,5*group);
    prime(20000); psx_next_service_cycle=0; step(tcb,0);
    prime(20000); psx_next_service_cycle=psx_cycle_count+period; step(tcb,0);
    BLOCKED(g_idle_skip_enabled); BLOCKED(g_idle_note_suppress);
    BLOCKED(g_psx_guest_time_frozen); BLOCKED(g_psx_savestate_pending);
    BLOCKED(g_psx_call_bail); BLOCKED(g_precise_mode); BLOCKED(g_ls_mode);
    BLOCKED(g_ls_replay_active); BLOCKED(psx_in_device_service); BLOCKED(g_dma_exec_depth);
    BLOCKED(g_ds_recording); BLOCKED(g_psx_render_pass_active); BLOCKED(g_psx_track_last_store);
    // An armed parity trace cancels a pending grant. Disarming cannot reuse it.
    BLOCKED(g_parity_trace_armed);
    for (int i=0;i<3;++i) step(tcb,0);
    step(tcb,5*group);
    BLOCKED(replay); BLOCKED(g_event_step_conservative); BLOCKED(g_psx_cyc_batch);
    BLOCKED(in_exception); BLOCKED(deferred); BLOCKED(cpu.pc); BLOCKED(missing);
    DENY(ac1_mission_wait=0, ac1_mission_wait=1);
    DENY(g_psx_gcs_recip_q16--, g_psx_gcs_recip_q16++);
    DENY(g_psx_cyc_local_acc=&i_stat, g_psx_cyc_local_acc=NULL);
    DENY(cpu.write_word=NULL, cpu.write_word=psx_write_word);
    DENY(cpu.read_word=NULL, cpu.read_word=psx_read_word);
    DENY(cpu.cop0[12]^=1u, cpu.cop0[12]^=1u);
    DENY(cpu.cop0[13]=0x400, cpu.cop0[13]=0);
    DENY(i_stat=i_mask=1, i_stat=i_mask=0);
    DENY(cpu.gpr[29]+=4, cpu.gpr[29]-=4);
    DENY(cpu.gpr[29]--, cpu.gpr[29]++);
    DENY(cpu.gpr[4]++, cpu.gpr[4]--);
    DENY(g_psx_cyc_bb_defer++, g_psx_cyc_bb_defer--);
    DENY(psx_device_service_calls++, (void)0);
    DENY(psx_next_service_cycle++, (void)0);
    DENY(g_mmio_access_count++, (void)0);
    DENY(g_guest_store_count++, (void)0);
    DENY(psx_cycle_count++, (void)0);
    const unsigned locations[]={0x1ffffc,0x1ffff8,0x412c0,0x412bc,0x42200,
                              0x93ae0+16,0x4f860+84,0x2bfb0+28};
    for (size_t i=0;i<sizeof(locations)/sizeof(*locations);++i) {
        unsigned at=locations[i];
        DENY(memory[at]^=0x20, memory[at]^=0x20);
    }
    prime(20000); step(tcb,group*5);
    printf("PP story wait passed %u poll checks\n",checks);
    check_card_route();
    return 0;
}
