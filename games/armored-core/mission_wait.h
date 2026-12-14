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

static void title_wait_reset(void) {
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
