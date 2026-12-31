// Offline, title-specific critical-section polling. A profile is static in
// one generated game. Never infer a wait from the syscall address alone.
// Keep the BIOS call, game logic, device service and IRQ delivery on their
// normal paths. Coalesce only whole repeats before the next device deadline.
#pragma once
#include "psx_cycles.h"
#include "parity_trace.h"
extern uint8_t *memory_get_ram_ptr(void);
extern uint32_t psx_read_word(uint32_t);
extern void psx_write_word(uint32_t, uint32_t);
extern uint64_t g_guest_store_count, g_mmio_access_count;
extern int g_psx_guest_time_frozen, g_psx_savestate_pending, g_precise_mode;
extern int ac1_mission_wait, g_idle_note_suppress, g_ls_mode;
extern int g_dma_exec_depth, g_psx_track_last_store, g_psx_render_pass_active;
extern volatile int g_ds_recording;
extern int psx_selfcheck_resim_active(void);
extern uint32_t i_stat, i_mask;

static uint32_t ac_poll_word(const uint8_t *ram, unsigned ix)
{
    uint32_t x;
    memcpy(&x, ram+ix, sizeof(x));
    return x;
}

static uint32_t ac_poll_tag(const uint8_t *ram, unsigned ix, unsigned n)
{
    uint32_t h = 2166136261u;
    for (; n; --n, ix+=4u) h = (h ^ ac_poll_word(ram,ix)) * 16777619u;
    return h;
}

typedef struct {
    CPUState cpu;
    uint64_t time, deadline, service, io, writes;
    uint32_t head, tail, caller;
    int defer;
    uint8_t mark, count;
} ACQueueProbe;

typedef struct {
    uint32_t period, syscall_return, caller_return, head_addr, tail_addr;
    uint32_t caller_pc, caller_tag, callee_pc, callee_tag, wrappers_pc, wrappers_tag;
    // Zero for the bounded Phantasma queue, exact observed pair for Master.
    uint32_t expected_head, expected_tail;
} ACQueueProfile;

static ACQueueProbe ac_queue_prior;

// A state restore can rewind the counters too. Even a matching live
// snapshot must establish a new sequence of complete passes after resume.
static inline void ac_queue_poll_reset(void) { ac_queue_prior.count=0; }

static inline void ac_queue_poll(const CPUState *cpu, uint32_t tcb, const ACQueueProfile *site)
{
    // Keep the interpreter's 64-entry polling cadence aligned. Leave at
    // least three real passes on this side of the next scheduled service.
    enum { batch=64 };
    const unsigned period=site->period, reserve=period*3;
    ACQueueProbe *const p=&ac_queue_prior;
    const uint64_t now=psx_cycle_count, until=psx_next_service_cycle;
    const unsigned previous=p->count;
    p->count=0;
    if (!ac1_mission_wait || cpu->gpr[31]!=site->syscall_return ||
        (site->expected_head && ac1_mission_wait!=13 && ac1_mission_wait!=14) ||
        until<=now || until-now<reserve+batch*period ||
        g_idle_skip_enabled || g_idle_note_suppress || g_psx_guest_time_frozen ||
        g_psx_savestate_pending || g_psx_call_bail || g_precise_mode ||
        g_ls_mode || g_ls_replay_active || psx_in_device_service ||
        g_dma_exec_depth || g_ds_recording || g_psx_render_pass_active ||
        // A parity trace observes each dispatch and TCB write, even in a quiet run.
        g_psx_track_last_store || g_parity_trace_armed || psx_selfcheck_resim_active()) return;
    if (g_psx_gcs_recip_q16!=65536u || g_event_step_conservative ||
        g_psx_cyc_batch || g_psx_cyc_local_acc || cpu->read_word!=psx_read_word ||
        cpu->write_word!=psx_write_word || psx_get_in_exception() ||
        psx_deferred_switch_is_pending() || (i_stat&i_mask) ||
        cpu->cop0[12]!=0x40000401u || (cpu->cop0[13]&0x700u) || cpu->pc!=0) return;

    const uint8_t *ram=memory_get_ram_ptr();
    const uint32_t sp=cpu->gpr[29];
    if (!ram || tcb!=0x9398u || sp<0x801f0000u || sp>0x801fffe8u || (sp&3u) ||
        ac_poll_word(ram,sp-0x80000000u+20)!=site->caller_return ||
        ac_poll_word(ram,sp-0x80000000u+16)!=cpu->gpr[16]) return;
    const uint32_t head=ac_poll_word(ram,site->head_addr), tail=ac_poll_word(ram,site->tail_addr);
    if (head!=cpu->gpr[3]) return;
    if (site->expected_head) {
        if (head!=site->expected_head || tail!=site->expected_tail) return;
    } else if (head<0x80040000u || head>=0x8004f860u) return;
    const uint8_t mark=ram[head-0x80000000u];
    if (site->expected_head && mark!=16) return;

    // Two stack spills and the fixed enter/exit TCB writes, no peripheral
    // access. The nesting depth may be nonzero, but no cycles can be owed.
    // Two callers can poll the same queue with identical registers and
    // stack pointer. Never carry a learned sequence across a caller change.
    const int steady=previous && p->caller==site->caller_return && now>p->time && now-p->time==period &&
        p->deadline==until && p->defer==g_psx_cyc_bb_defer &&
        psx_device_service_calls==p->service && g_guest_store_count-p->writes==77u &&
        g_mmio_access_count==p->io && head==p->head && tail==p->tail && p->mark==mark;
    p->time=now; p->writes=g_guest_store_count; p->io=g_mmio_access_count;
    p->service=psx_device_service_calls; p->deadline=until; p->defer=g_psx_cyc_bb_defer;
    p->head=head; p->tail=tail; p->caller=site->caller_return; p->mark=mark;
    if (!steady || memcmp(&p->cpu,cpu,sizeof(*cpu))) {
        p->count=1;
        memcpy(&p->cpu,cpu,sizeof(*cpu));
        return;
    }
    if (previous<3) { p->count=(uint8_t)(previous+1); return; }
    // Match live caller, callee and both critical-section wrappers.
    if (ac_poll_tag(ram,site->caller_pc,5)!=site->caller_tag ||
        ac_poll_tag(ram,site->callee_pc,22)!=site->callee_tag ||
        ac_poll_tag(ram,site->wrappers_pc,8)!=site->wrappers_tag) return;
    uint64_t groups=(until-now-reserve)/(period*batch);
    if (groups>5) groups=5;
    const uint32_t span=(uint32_t)groups*period*batch;
    psx_advance_cycles(span);
    ++g_idle_skip_count;
    g_idle_skip_cycles+=span;
    g_idle_skip_last_pc=cpu->gpr[31];
    g_idle_skip_last_quantum=period;
}
