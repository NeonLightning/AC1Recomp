/* SLUS-00670 only, included by psx_cycles.c. A.C. Test and missions share
 * one timer poll. Arena has a different overlay and a different time base.
 * Neither site is a general idle, fast-forward or save-loading hint. */
#pragma once
#include "psx_video_timing.h"
#include <stdlib.h>
#include <string.h>

extern uint8_t *memory_get_ram_ptr(void);
extern uint64_t g_guest_store_count, g_mmio_access_count;
extern int g_psx_savestate_pending, g_psx_call_bail, g_precise_mode;
extern int g_ls_mode, g_ls_replay_active, ac1_mission_wait;
extern int psx_selfcheck_resim_active(void);

typedef struct {
    uint64_t cycle, stores, io;
    uint32_t pc, sp, elapsed, start, period;
} ProjectWait;

static ProjectWait project_wait;

static void title_wait_reset(void) {
    memset(&project_wait, 0, sizeof project_wait);
}

int psx_title_loading(void) { return 0; }

static uint32_t project_word(const uint8_t *ram, uint32_t offset) {
    uint32_t value;
    memcpy(&value, ram + offset, sizeof value);
    return value;
}

static uint32_t project_tag(const uint8_t *ram, uint32_t offset, unsigned words) {
    uint32_t tag = 2166136261u;
    for (unsigned i = 0; i < words; ++i)
        tag = (tag ^ project_word(ram, offset + 4 * i)) * 16777619u;
    return tag;
}

/* A timer read synchronizes the devices. Allow for any cycles already
 * charged since that snapshot. Stay strictly inside this scanline and
 * before the next internal service event, leaving one real pass to spare. */
static uint32_t project_wait_room(uint32_t period, uint32_t frac) {
    if (!period || g_psx_hblank_cycles != PSX_HBLANK_CYCLES_NTSC ||
        frac >= g_psx_hblank_cycles || s_devices_synced_cycle > psx_cycle_count ||
        psx_next_service_cycle <= psx_cycle_count) return 0;
    const uint64_t lag = psx_cycle_count - s_devices_synced_cycle;
    uint64_t room = g_psx_hblank_cycles - frac;
    if (room <= lag) return 0;
    room -= lag;
    const uint64_t event = psx_next_service_cycle - psx_cycle_count;
    if (room > event) room = event;
    if (room <= 2ull * period) return 0;
    return (uint32_t)((room - period - 1) / period) * period;
}

void psx_title_load_wait(CPUState *cpu, uint32_t pc) {
    if (pc != 0x80055644u && pc != 0x800566C4u) return;
    static int enabled = -1;
    if (enabled < 0) {
        const char *value = getenv("AC1_PP_WAIT");
        enabled = !value || !*value || !strcmp(value, "on");
    }
    /* The main loop enables this only during quiet offline play. The IRQ
     * dispatcher calls here only when there is no pending interrupt. */
    if (!enabled || !ac1_mission_wait || g_idle_skip_enabled || g_idle_note_suppress ||
        g_psx_guest_time_frozen || g_psx_savestate_pending || g_psx_call_bail ||
        g_precise_mode || g_ls_mode || g_ls_replay_active || psx_in_device_service ||
        s_psx_gcs_live != 1 || g_event_step_conservative || g_psx_cyc_batch ||
        psx_get_cycle_count() != psx_cycle_count || psx_selfcheck_resim_active()) {
        title_wait_reset();
        return;
    }
    const int arena = pc == 0x800566C4u;
    const uint32_t elapsed = cpu->gpr[2], sp = cpu->gpr[29];
    const uint8_t *ram = memory_get_ram_ptr();
    if (!ram || elapsed >= 715u || sp < 0x80000018u || sp > 0x80200000u || (sp & 3u) ||
        cpu->gpr[3] != elapsed || cpu->gpr[4] != 0xF2000001u || cpu->gpr[31] != pc ||
        cpu->gpr[16] != (arena ? 0x80193A70u : 0x801A15B8u) ||
        project_word(ram, sp - 0x80000008u) != cpu->gpr[16] ||
        project_word(ram, sp - 0x80000004u) != pc ||
        project_word(ram, 0x3B970u) != TIMER_BASE) {
        title_wait_reset();
        return;
    }

    /* Overlay addresses are reused. Check the complete PP polling loop
     * and both resident helper fingerprints before learning a pass. */
    if (project_tag(ram, arena ? 0x56694u : 0x55614u, 15) !=
            (arena ? 0x86255DB4u : 0xAACCF4BAu) ||
        project_tag(ram, 0x16E80u, 16) != 0xDCB8D00Au ||
        project_tag(ram, 0x2C0ECu, 14) != 0x406F3502u) {
        title_wait_reset();
        return;
    }
    const uint32_t start = project_word(ram, arena ? 0x199FB8u : 0x1A7FB0u);
    uint16_t count[3], target[3];
    uint32_t mode[3], frac[3];
    int32_t irq[3];
    timers_get_snapshot(count, mode, target, irq, frac);
    if (start > 65535u || !(mode[1] & 0x100u) || (mode[1] & 1u) ||
        frac[1] >= g_psx_hblank_cycles || (uint16_t)(count[1] - start) != elapsed) {
        title_wait_reset();
        return;
    }

    /* Require an exact repeated elapsed count, two identical stack spills
     * and one timer read on each of two consecutive whole passes. */
    const ProjectWait prev = project_wait;
    const uint64_t delta = psx_cycle_count - prev.cycle;
    if (prev.pc == pc && !delta && prev.stores == g_guest_store_count &&
        prev.io == g_mmio_access_count) return;
    project_wait = (ProjectWait){psx_cycle_count, g_guest_store_count,
                                 g_mmio_access_count, pc, sp, elapsed, start, 0};
    if (prev.pc != pc || prev.sp != sp || prev.start != start ||
        prev.elapsed != elapsed || g_guest_store_count - prev.stores != 2 ||
        g_mmio_access_count - prev.io != 1) return;
    /* Both verified PP sites take one extra cycle after a counter wrap. */
    const uint32_t period = count[1] < start ? 42u : 41u;
    if (delta != period) return;
    project_wait.period = period;
    if (prev.period != period) return;

    const uint32_t advance = project_wait_room(period, frac[1]);
    if (!advance) return;
    title_wait_reset();
    ++g_idle_skip_count;
    g_idle_skip_cycles += advance;
    g_idle_skip_last_pc = pc;
    g_idle_skip_last_quantum = period;
    psx_advance_cycles(advance);
}
