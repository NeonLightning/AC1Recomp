/* Synthetic state for test_master_wait.py. No player, BIOS, disc or renderer. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "psx_video_timing.h"
#include "timers.h"

typedef struct { uint32_t gpr[32]; } CPUState;
uint64_t g_guest_store_count, g_mmio_access_count, psx_cycle_count;
uint64_t s_devices_synced_cycle, psx_next_service_cycle, g_idle_skip_count, g_idle_skip_cycles;
uint32_t g_idle_skip_last_pc, g_idle_skip_last_quantum, g_psx_hblank_cycles, g_psx_cyc_batch;
int g_psx_savestate_pending, g_psx_call_bail, g_precise_mode, g_ls_mode, g_ls_replay_active;
int ac1_mission_wait, g_idle_skip_enabled, g_idle_note_suppress, g_psx_guest_time_frozen;
int psx_in_device_service, s_psx_gcs_live, g_event_step_conservative;
static int replay, missing;
static unsigned long checks;
static uint32_t counter, fraction, timer_mode, pending, advanced;
static uint8_t bank[2097152];

uint8_t *memory_get_ram_ptr(void) { return missing ? NULL : bank; }
int psx_selfcheck_resim_active(void) { return replay; }
void timers_get_snapshot(uint16_t count[3], uint32_t mode[3], uint16_t target[3],
                         int32_t irq[3], uint32_t frac[3]) {
    count[1] = (uint16_t)counter;
    mode[1] = timer_mode;
    frac[1] = fraction;
    target[1] = 0;
    irq[1] = 0;
}
uint64_t psx_get_cycle_count(void) { return psx_cycle_count + pending; }
void psx_advance_cycles(uint32_t n) { advanced += n; psx_cycle_count += n; }

#include "master_wait.h"

static void put(uint32_t at, uint32_t value) { memcpy(bank + at, &value, sizeof value); }

static void limits(void) {
    psx_cycle_count = 4000;
    g_psx_hblank_cycles = PSX_HBLANK_CYCLES_NTSC;
    for (unsigned q = 41; q <= 42; ++q)
        for (unsigned lag = 0; lag < 2150; lag += 103)
            for (unsigned f = 0; f <= g_psx_hblank_cycles; f += 11)
                for (unsigned left = 0; left < 2200; left += 13) {
                    s_devices_synced_cycle = psx_cycle_count - lag;
                    psx_next_service_cycle = psx_cycle_count + left;
                    const unsigned n = master_wait_room(q, f);
                    assert(n % q == 0);
                    if (n) {
                        assert(n + q < left);
                        assert(n + q + lag + f < g_psx_hblank_cycles);
                    } else {
                        assert(left <= 2*q || 2*q + lag + f >= g_psx_hblank_cycles);
                    }
                    ++checks;
                }
    psx_next_service_cycle = 0;
    assert(!master_wait_room(41, 10));
    psx_next_service_cycle = psx_cycle_count - 1;
    assert(!master_wait_room(41, 10));
    psx_next_service_cycle = psx_cycle_count + 4000;
    s_devices_synced_cycle = psx_cycle_count + 1;
    assert(!master_wait_room(41, 10));
    s_devices_synced_cycle = psx_cycle_count;
    assert(!master_wait_room(0, 10));
    g_psx_hblank_cycles = PSX_HBLANK_CYCLES_PAL;
    assert(!master_wait_room(41, 10));
}

static void visit(int arena, int wrap, unsigned period, unsigned fault, int enabled) {
    CPUState cpu = {0};
    const uint32_t pc = arena ? 0x8005E2D0u : 0x8005D2CCu;
    const uint32_t base = arena ? 0x801A6750u : 0x801B3D38u;
    const uint32_t start_at = arena ? 0x1ACC98u : 0x1BA730u;
    const uint32_t start = wrap ? 65529 : 3000;
    const uint32_t sp = 0x801FFF00u;
    const uint32_t elapsed = fault == 1 ? 715 : 80;
    title_wait_reset();
    advanced = pending = 0;
    missing = replay = 0;
    g_psx_hblank_cycles = PSX_HBLANK_CYCLES_NTSC;
    g_psx_call_bail = g_psx_savestate_pending = g_psx_guest_time_frozen = 0;
    g_idle_note_suppress = g_idle_skip_enabled = g_psx_cyc_batch = 0;
    g_ls_mode = g_ls_replay_active = g_precise_mode = 0;
    psx_in_device_service = g_event_step_conservative = 0;
    s_psx_gcs_live = 1;
    ac1_mission_wait = fault == 44 ? 12 : fault == 45 ? 14 : 13;
    cpu.gpr[29] = sp;
    cpu.gpr[2] = cpu.gpr[3] = elapsed;
    cpu.gpr[4] = 0xF2000001u;
    cpu.gpr[16] = base;
    cpu.gpr[31] = pc;
    counter = (uint16_t)(start + elapsed);
    timer_mode = 0x100;
    fraction = 100;
    put(0x5D29C, 1);
    put(0x5E2A0, 2);
    put(0x16724, 3);
    put(0x2B600, 4);
    put(0x3E66C, TIMER_BASE);
    put(start_at, start);
    put(sp - 0x80000008u, base);
    put(sp - 0x80000004u, pc);
    switch (fault) {
        case 2: ac1_mission_wait = 0; break;
        case 3: g_psx_savestate_pending = 1; break;
        case 4: g_psx_guest_time_frozen = 1; break;
        case 5: g_idle_skip_enabled = 1; break;
        case 6: g_idle_note_suppress = 1; break;
        case 7: g_psx_call_bail = 1; break;
        case 8: g_precise_mode = 1; break;
        case 9: g_ls_mode = 1; break;
        case 10: g_ls_replay_active = 1; break;
        case 11: psx_in_device_service = 1; break;
        case 12: s_psx_gcs_live = 2; break;
        case 13: replay = 1; break;
        case 14: missing = 1; break;
        case 15: cpu.gpr[29] = 0; break;
        case 16: cpu.gpr[29] = 0x80200004u; break;
        case 17: ++cpu.gpr[29]; break;
        case 18: ++cpu.gpr[3]; break;
        case 19: ++cpu.gpr[4]; break;
        case 20: cpu.gpr[31] = 0; break;
        case 21: put(sp - 0x80000008u, 0); break;
        case 22: put(sp - 0x80000004u, 0); break;
        case 23: put(0x3E66C, 0); break;
        case 24: put(arena ? 0x5E2A0 : 0x5D29C, 0); break;
        case 25: put(0x16724, 0); break;
        case 26: put(0x2B600, 0); break;
        case 27: timer_mode = 0; break;
        case 28: timer_mode = 0x101; break;
        case 29: fraction = g_psx_hblank_cycles; break;
        case 30: ++counter; break;
        case 31: pending = 1; break;
        case 32: g_psx_cyc_batch = 1; break;
        case 33: g_event_step_conservative = 1; break;
        case 34: ++cpu.gpr[16]; put(sp - 0x80000008u, base + 1); break;
        case 35: put(start_at, start + 65536); break;
    }
    const CPUState initial = cpu;
    for (unsigned i = 0; i < 3; ++i) {
        psx_cycle_count = 20000 + period*i;
        if (fault == 36 && i == 2) ++psx_cycle_count;
        s_devices_synced_cycle = psx_cycle_count - 5;
        psx_next_service_cycle = psx_cycle_count + (fault == 37 ? period : 700);
        g_guest_store_count += fault == 38 ? 3 : 2;
        g_mmio_access_count += fault == 39 ? 2 : 1;
        if (fault == 40 && i == 2) title_wait_reset();
        if (fault == 43) g_psx_savestate_pending = i == 1;
        psx_title_load_wait(&cpu, fault == 41 ? 0x8005D2D0u : pc);
        if (fault == 42 && i == 1) psx_title_load_wait(&cpu, pc);
        if (i < 2) assert(!advanced);
        assert(!memcmp(&cpu, &initial, sizeof cpu));
    }
    const int expected = enabled && period == (wrap ? 42u : 41u) && (!fault || fault == 42 || (arena && fault == 45));
    assert(!!advanced == expected);
    if (advanced) {
        assert(g_idle_skip_last_pc == pc && g_idle_skip_last_quantum == period);
        assert(advanced == ((700 - period - 1) / period) * period);
    }
    ++checks;
}

int main(int argc, char **argv) {
    assert(argc == 2 && !psx_title_loading());
    const int enabled = strcmp(argv[1], "enabled") == 0;
    limits();
    for (int arena = 0; arena <= 1; ++arena)
        for (int wrap = 0; wrap <= 1; ++wrap)
            for (unsigned period = 39; period <= 46; ++period)
                for (unsigned fault = 0; fault <= 45; ++fault)
                    visit(arena, wrap, period, fault, enabled);
    assert(g_idle_skip_count == (enabled ? 10u : 0u));
    printf("Master timer guards %s, %lu checks passed\n", argv[1], checks);
    return 0;
}
