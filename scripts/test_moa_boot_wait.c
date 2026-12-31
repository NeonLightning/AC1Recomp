/* Deterministic tests for the Master opening and Extra Arena polls. No disc, BIOS or player needed. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "cpu_state.h"
#include "interrupts.h"
#include "ac_moa_boot_wait.h"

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
static int disc;

uint8_t *memory_get_ram_ptr(void) { return missing ? NULL : memory; }
int psx_get_in_exception(void) { return in_exception; }
int psx_deferred_switch_is_pending(void) { return deferred; }
int psx_selfcheck_resim_active(void) { return replay; }
uint32_t psx_read_word(uint32_t a) { (void)a; assert(0); return 0; }
void psx_write_word(uint32_t a, uint32_t v) { (void)a; (void)v; assert(0); }
void psx_advance_cycles_slow(uint32_t n) { (void)n; assert(0); }
void psx_devices_service_to_now(void) { assert(0); }
static void put(unsigned at, uint32_t n) { memcpy(memory+at, &n, 4); }

enum { period=27, group=64*period, reserve=3*period, tcb=0x9398 };
static void step(unsigned block, unsigned expected) {
    psx_cycle_count += period;
    g_guest_store_count += 77;
    const uint64_t now=psx_cycle_count, skips=g_idle_skip_count, elapsed=g_idle_skip_cycles;
    CPUState before;
    memcpy(&before, &cpu, sizeof(cpu));
    moa_boot_poll(&cpu,block);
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
    ac1_mission_wait=disc;
    psx_next_service_cycle=psx_cycle_count+period*4+room;
    for (int j=0; j<3; ++j) step(tcb,0);
}
#define DENY(expr,reset) do { prime(20000); expr; step(tcb,0); reset; } while(0)
#define BLOCKED(flag) DENY((flag)=1, (flag)=0)

static const uint32_t observed[][2] = {
    {0x80043f28u, 0x80043f58u},
    {0x80043f58u, 0x80043f88u},
    {0x80043f88u, 0x80043fb8u},
    {0x80043fb8u, 0x80043ce8u},
    {0x80043ce8u, 0x80043d18u},
    {0x80043d18u, 0x80043d48u},
    {0x80043d48u, 0x80043d78u},
    {0x80043d78u, 0x80043da8u},
    {0x80043da8u, 0x80043dd8u},
    {0x80043dd8u, 0x80043e08u},
    {0x80043e08u, 0x80043e38u},
    {0x80043e38u, 0x80043e68u},
};
enum { pairs = sizeof(observed)/sizeof(observed[0]) };

static void verify_disc(int arena) {
    const unsigned stack=arena ? 0x1ffe08u : 0x1ffcf8u;
    const unsigned mark=arena ? observed[arena-1][0]-0x80000000u : 0x43ce8u;
    const unsigned caller=arena ? 0xc0504u : 0xaac08u;
    cpu.gpr[29]=0x80000000u+stack;
    cpu.gpr[31]=0x800589ecu;
    cpu.gpr[3]=0x80000000u+mark;
    cpu.gpr[16]=0x55;
    cpu.cop0[12]=0x40000401u;
    cpu.read_word=psx_read_word;
    cpu.write_word=psx_write_word;
    put(stack+20,0x80000000u+caller+8);
    put(stack+16,cpu.gpr[16]);
    put(0x43fec,cpu.gpr[3]);
    memory[mark]=16;
    put(0x43fe8,arena ? observed[arena-1][1] : 0x80043d18u);
    /* Deliberately meaningless marker words followed by zero padding. */
    put(caller,arena ? 4 : 1); put(0x589dc,2); put(0x2b4b4,3);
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
    for (int invalid=0;invalid<17;++invalid) {
        if ((!arena && invalid==13) || invalid==14) continue;
        DENY(ac1_mission_wait=invalid, ac1_mission_wait=disc);
    }
    DENY(cpu.gpr[31]=0x8004f870u, cpu.gpr[31]=0x800589ecu);
    DENY(cpu.gpr[3]^=0x10, cpu.gpr[3]^=0x10);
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
    // A matching spill at a different, still valid stack must not authorize Extra.
    if (arena) {
        put(stack+52,0x80000000u+caller+8);
        put(stack+48,cpu.gpr[16]);
        DENY(cpu.gpr[29]+=32, cpu.gpr[29]-=32);
    }
    const unsigned locations[]={stack+20,stack+16,0x43fec,0x43fe8,mark,
                              caller+16,0x589dc+84,0x2b4b4+28};
    for (size_t i=0;i<sizeof(locations)/sizeof(*locations);++i) {
        unsigned at=locations[i];
        DENY(memory[at]^=0x20, memory[at]^=0x20);
    }
    prime(20000); step(tcb,group*5);
}
static void select_pair(unsigned head, unsigned tail) {
    cpu.gpr[3]=head;
    put(0x43fec,head);
    put(0x43fe8,tail);
    memory[head-0x80000000u]=16;
}

static void rejected_for_full_window(void) {
    prime(20000);
    for (int j=0;j<6;++j) step(tcb,0);
}

static void wrong_spill(unsigned stack, unsigned caller) {
    cpu.gpr[29]=0x80000000u+stack;
    put(stack+16,cpu.gpr[16]);
    put(stack+20,caller);
    rejected_for_full_window();
}

static void test_queue_transition(void) {
    const uint32_t bad[][2]={{0x80043f28u,0x80043f28u},{0x80043f28u,0x80043f88u},
        {0x80043f58u,0x80043f58u},{0x80043f58u,0x80043f28u},
        {0x80043cb8u,0x80043ce8u},{0x80043f5cu,0x80043f8cu}};
    disc=14;
    for (unsigned i=0;i<sizeof(bad)/sizeof(*bad);++i) {
        select_pair(bad[i][0],bad[i][1]);
        rejected_for_full_window();
    }
    for (int i=0;i<pairs;++i) {
        const uint32_t head=observed[i][0], tail=observed[i][1];
        select_pair(head,head);
        rejected_for_full_window();
        for (int j=0;j<pairs;++j) if (i!=j) {
            assert(head!=observed[j][0] && tail!=observed[j][1]);
            select_pair(head,observed[j][1]);
            rejected_for_full_window();
            select_pair(head,tail);
            prime(20000);
            select_pair(observed[j][0],observed[j][1]);
            for (int k=0;k<3;++k) step(tcb,0);
            step(tcb,5*group);
        }
    }
}

static void test_shared_pair(void) {
    const unsigned extra=0x1ffe08u, intro=0x1ffcf8u;
    const uint32_t logo=0x800aac10u, arena=0x800c050cu;
    select_pair(0x80043ce8u,0x80043d18u);
    for (disc=13;disc<=14;++disc) {
        wrong_spill(extra,logo);
        wrong_spill(intro,arena);
        wrong_spill(0x1fffe8u,logo);
        wrong_spill(0x1fffe8u,arena);
        if (disc==13) wrong_spill(extra,arena);
    }
    disc=14;
    put(intro+20,logo); put(extra+20,arena);
    // Both code witnesses are present. Mismatched caller tags must deny both.
    put(0xaac08,4); put(0xc0504,1);
    wrong_spill(extra,arena); wrong_spill(intro,logo);
    put(0xaac08,1); put(0xc0504,4);
    for (int reverse=0;reverse<2;++reverse) {
        cpu.gpr[29]=0x80000000u+(reverse?extra:intro);
        prime(20000);
        cpu.gpr[29]=0x80000000u+(reverse?intro:extra);
        for (int k=0;k<3;++k) step(tcb,0);
        step(tcb,5*group);
        const uint32_t stack=cpu.gpr[29];
        prime(20000);
        cpu.gpr[29]=0x801fffe8u;
        step(tcb,0);
        cpu.gpr[29]=stack;
        for (int k=0;k<3;++k) step(tcb,0);
        step(tcb,5*group);
    }
}

int main(void) {
    for (disc=13;disc<=14;++disc) verify_disc(0);
    disc=14;
    for (int i=1;i<=pairs;++i) verify_disc(i);
    test_queue_transition();
    test_shared_pair();
    printf("Master boot poll passed %u poll checks\n",checks);
    return 0;
}
