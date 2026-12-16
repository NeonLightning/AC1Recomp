/* SCUS-94182 mission pacing. The game repeatedly queries root counter 1
 * until 715 scanlines have elapsed. Skip only whole polling iterations
 * before the next exit, timer reset, wrap or observable device event. */
#include "psx_video_timing.h"

extern uint8_t *memory_get_ram_ptr(void);
extern int g_psx_savestate_pending;

static struct {
    uint64_t cycle, writes, mmio;
    uint32_t sp, elapsed, period, repeats;
} mission_wait;

static uint32_t mission_words_hash(const uint8_t *bytes, unsigned words) {
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < words; ++i) {
        uint32_t word;
        memcpy(&word, bytes + i * 4, 4);
        hash = (hash ^ word) * 16777619u;
    }
    return hash;
}

static struct {
    uint64_t cycle, io, writes, period, stores;
    uint32_t pc, sp;
} load_poll;

static void title_wait_reset(void) {
    memset(&load_poll, 0, sizeof load_poll);
    memset(&mission_wait, 0, sizeof mission_wait);
}

#define TITLE_WAIT_PC 0x8005721Cu
static uint32_t title_wait_skip(const CPUState *cpu, uint64_t now,
                                uint64_t writes, uint64_t mmio, uint64_t lag) {
    const uint32_t elapsed = cpu->gpr[2], sp = cpu->gpr[29];
    const uint64_t delta = now - mission_wait.cycle;
    /* Two identical stack spills and one counter read per pass. A counter
     * wrap takes the longer (45-cycle) subtraction path. */
    const int stable = (delta == 42 || delta == 45) &&
        writes - mission_wait.writes == 2 && mmio - mission_wait.mmio == 1 &&
        sp == mission_wait.sp && elapsed == mission_wait.elapsed &&
        elapsed < 715 && cpu->gpr[3] == elapsed && cpu->gpr[4] == 0xF2000001u &&
        cpu->gpr[31] == TITLE_WAIT_PC && sp >= 0x80000018u && sp <= 0x80200000u &&
        !g_psx_savestate_pending;
    mission_wait.repeats = stable && delta == mission_wait.period
        ? mission_wait.repeats + 1 : 0;
    mission_wait.period = stable ? (uint32_t)delta : 0;
    mission_wait.cycle = now;
    mission_wait.writes = writes;
    mission_wait.mmio = mmio;
    mission_wait.sp = sp;
    mission_wait.elapsed = elapsed;
    if (mission_wait.repeats < 1) return 0;
    mission_wait.repeats = 0;

    /* Other overlays reuse these addresses. Verify the live loop, elapsed
     * time helper and counter reader before skipping any work. */
    const uint8_t *ram = memory_get_ram_ptr();
    if (!ram || mission_words_hash(ram + 0x5720C, 7) != 0x76057BF5u ||
        mission_words_hash(ram + 0x162A0, 18) != 0xE0442A85u ||
        mission_words_hash(ram + 0x29C8C, 14) != 0x334B98F6u) return 0;
    uint32_t base, start, saved_s0, saved_ra;
    memcpy(&base, ram + 0x38EAC, 4);
    memcpy(&start, ram + 0x1AC810, 4);
    memcpy(&saved_s0, ram + (sp - 0x80000008u), 4);
    memcpy(&saved_ra, ram + (sp - 0x80000004u), 4);
    if (base != TIMER_BASE || saved_s0 != cpu->gpr[16] || saved_ra != TITLE_WAIT_PC)
        return 0;

    uint16_t count[3], target[3];
    uint32_t mode[3], frac[3];
    int32_t irq[3];
    timers_get_snapshot(count, mode, target, irq, frac);
    if (!(mode[1] & 0x100u) || (mode[1] & 1u) ||
        (uint16_t)(count[1] - start) != elapsed || frac[1] >= g_psx_hblank_cycles)
        return 0;
    /* Stop before the exit, counter reset or wrap. Preserve the
     * last scanline for the regular polling path to refresh all
     * registers. Recheck at least every eight HBlanks. */
    uint32_t ticks = 715u - elapsed;
    if (ticks > 8) ticks = 8;
    uint32_t wrap = 65536u - count[1];
    if ((mode[1] & 8u) && target[1] > count[1])
        wrap = target[1] - count[1];
    if (ticks > wrap) ticks = wrap;
    if (ticks > 1) --ticks;
    uint32_t distance = ticks * g_psx_hblank_cycles - frac[1];
    uint32_t event = devices_cycles_to_next_idle_event();
    if (event <= delta) return 0;
    if (event - delta < distance) distance = event - delta;
    if (lag >= distance) return 0;
    return (uint32_t)((distance - lag - 1) / delta * delta);
}

static uint32_t title_wait_period(void) { return mission_wait.period; }

/* SCUS-94182 card I/O and Raven's Nest. Only speed presentation for
 * the blocking load calls or the loading screen's active UI task. The
 * selection list also reads sectors continuously while awaiting input. */
static uint32_t load_word(const uint8_t *ram, uint32_t offset) {
    uint32_t value;
    memcpy(&value, ram + offset, sizeof value);
    return value;
}

static int load_acceleration_enabled(void) {
    static int enabled = -1;
    if (enabled < 0) {
        const char *value = getenv("AC1_FAST_SAVE_LOAD");
        enabled = !value || value[0] != '0';
    }
    return enabled;
}

int psx_title_loading(void) {
    if (!load_acceleration_enabled()) return 0;
    const uint8_t *ram = memory_get_ram_ptr();
    if (!ram) return 0;
    /* Match the active task pair and its callback or status flags.
     * Skip the blank directory scan and shorten the acknowledgement,
     * leaving card selection, confirmations and errors at normal speed. */
    const uint32_t task = load_word(ram, 0x1BC608);
    const uint32_t next = load_word(ram, 0x1BC60C);
    if (task == 0x801A49A8u && next == 0x801A4A78u &&
        load_word(ram, 0x1A49B4) == 0x8004B034u && ram[0x1A37CA] == 1) return 1;
    if (task == 0x801B1258u && next == 0x801B10B8u &&
        load_word(ram, 0x1B1264) == 0x8004B258u && ram[0x1A37CB] == 1) return 1;
    if (task == 0x801A37C8u &&
        next == 0x801B10B8u &&
        ram[0x1A37CA] == 1 && ram[0x1A37CB] == 1) return 1;
    if (load_word(ram, 0x1FFE80) != 0x800180D4u ||
        load_word(ram, 0x1FFE7C) != 0x8009C448u) return 0;
    switch (load_word(ram, 0x1FFE44)) {
    case 0x800551D8u: return mission_words_hash(ram + 0x551C8, 6) == 0x18C61099u;
    case 0x800552ACu: return mission_words_hash(ram + 0x5529C, 6) == 0x4EF056FEu;
    case 0x800553ECu: return mission_words_hash(ram + 0x553E4, 5) == 0xAAF48524u;
    default: return 0;
    }
}

/* Observe completed polls only at clean interrupt boundaries. Advance whole
 * iterations strictly before the next device deadline. A change in period,
 * stack, store pattern, or MMIO always falls back to ordinary execution. */
void psx_title_load_wait(CPUState *cpu, uint32_t pc) {
    extern uint64_t g_guest_store_count, g_mmio_access_count;
    extern int g_psx_call_bail, g_precise_mode, g_ls_mode, g_ls_replay_active;
    extern int psx_selfcheck_resim_active(void);
    const uint32_t sp = cpu->gpr[29], ra = cpu->gpr[31];
    const int vsync = pc == 0x80028EF4u;
    const int card = pc == 0x80029AF0u;
    if (vsync) {
        if (sp != 0x801FFE40u || (ra != 0x80028E40u && ra != 0x80028E1Cu) ||
            cpu->gpr[2] != 1 || cpu->gpr[3] != UINT32_MAX || !s_idle_host_write) return;
    } else if (card) {
        if (ra != 0x80068848u || cpu->gpr[2] != 3 || cpu->gpr[16] != 1) return;
    } else if (ra != 0x800517D8u || sp != 0x801FFE30u) return;
    if (!load_acceleration_enabled() || g_psx_savestate_pending || g_idle_note_suppress || g_psx_call_bail ||
        g_precise_mode || g_ls_mode || g_ls_replay_active || psx_in_device_service ||
        s_psx_gcs_live != 1 || psx_selfcheck_resim_active()) return;
    const uint64_t now = psx_cycle_count;
    const uint64_t delta = now - load_poll.cycle;
    const uint64_t writes = g_guest_store_count - load_poll.writes;
    const int stable = load_poll.pc == pc && load_poll.sp == sp &&
        load_poll.io == g_mmio_access_count && delta == load_poll.period &&
        delta > 0 && delta <= 1024 && writes == load_poll.stores;
    load_poll.cycle = now;
    load_poll.io = g_mmio_access_count;
    load_poll.writes = g_guest_store_count;
    load_poll.period = delta;
    load_poll.stores = writes;
    load_poll.pc = pc;
    load_poll.sp = sp;
    if (!stable) return;
    const uint8_t *ram = memory_get_ram_ptr();
    if (!ram) return;
    uint32_t count = 0;
    if (vsync) {
        /* PsyQ v_wait decrements the stack timeout on each 20-cycle pass. */
        if (delta != 20 || writes != 1 ||
            mission_words_hash(ram + 0x28EF4, 8) != 0xC404CEBEu ||
            mission_words_hash(ram + 0x28F40, 6) != 0x787B79FFu) return;
        count = load_word(ram, 0x1FFE50);
        if (count < 2 || count > 0x7FFFFFFFu) return;
    } else if (card) {
        /* Four unsuccessful TestEvent calls, using the stock OpenBIOS vector. */
        if (delta != 360 || writes != 0 ||
            mission_words_hash(ram + 0x68838, 24) != 0x3FC09B02u ||
            mission_words_hash(ram + 0x29AF0, 3) != 0x0DFE2B2Au ||
            mission_words_hash(ram + 0xB0, 3) != 0x4CF7864Fu ||
            mission_words_hash(ram + 0x2AA0, 8) != 0x1A6EE649u ||
            load_word(ram, 0x49F8) != 0xBFC0574Cu) return;
    } else {
        /* The queue test enters/leaves a critical section. Stop before
         * the next IRQ and let the real code do the next check. */
        if (load_word(ram, 0x1FFE44) != 0x800553ECu ||
            load_word(ram, 0x4A260) == load_word(ram, 0x4A264) ||
            mission_words_hash(ram + 0x517C8, 26) != 0x98B331DEu ||
            mission_words_hash(ram + 0x553E4, 5) != 0xAAF48524u ||
            mission_words_hash(ram + 0x29B40, 8) != 0x414B602Eu) return;
    }
    uint32_t event = devices_cycles_to_next_idle_event();
    const uint64_t lag = now - s_devices_synced_cycle;
    if (lag >= event || event - lag <= delta) return;
    uint32_t budget = event - (uint32_t)lag - 1;
    if (budget > 16384) budget = 16384;
    uint32_t passes = (uint32_t)(budget / delta);
    if (vsync) {
        if (passes >= count) passes = count - 1;
        s_idle_host_write(sp + 16, count - passes);
    }
    uint32_t skip = (uint32_t)delta * passes;
    ++g_idle_skip_count;
    g_idle_skip_cycles += skip;
    g_idle_skip_last_pc = pc;
    g_idle_skip_last_quantum = (uint32_t)delta;
    psx_advance_cycles(skip);
}
