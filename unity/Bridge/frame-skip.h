#pragma once
#include <stdint.h>

// Only a scheduled local combat presentation gets a nonzero period. All
// timestamps use SDL performance-counter ticks, including the GL queue.
typedef struct {
    uint64_t period, deadline;
    int turbo;
} AcSkipTiming;

#ifdef __cplusplus
extern "C" {
#endif
AcSkipTiming ac_skip_timing(void);
void ac_note_picture(void);
uint64_t ac_last_picture(void);
enum AcSkipEvent { AC_SKIP_SCHEDULED, AC_SKIP_UNREAD, AC_SKIP_VULKAN, AC_SKIP_GL };
void ac_skip_event(enum AcSkipEvent event, int turbo);
#ifdef __cplusplus
}
#endif

static inline int ac_recent_picture(uint64_t last, uint64_t now, uint64_t period) {
    // Subtraction avoids overflow. Never hold the first frame after a gap.
    return period && last && now >= last && (now - last) / 2 < period;
}

// The stock two-deep queue rule is independent of the optional early drop.
// One frame in flight is normal. Only drop it after its successor is due,
// if a fresh picture reached Unity recently and no UI would be lost.
static inline int ac_skip_late_gl(AcSkipTiming t, int ahead, int overlay, int skipped,
                                  uint64_t last, uint64_t now) {
    return ahead == 1 && !overlay && !skipped && t.deadline && now >= t.deadline &&
           now - t.deadline < t.period && ac_recent_picture(last, now, t.period);
}

// Turbo already batches guest ticks. Do not change the batch or wait time.
// Suppress a redundant scheduled present only while the previous fresh
// picture is still waiting for Unity. Always service a new request.
static inline int ac_skip_unconsumed(AcSkipTiming t, int ready, int skipped,
                                    uint64_t last, uint64_t now) {
    return t.turbo && ready && !skipped && ac_recent_picture(last, now, t.period);
}

// Track the displayed source, not the alternating destination bank. An
// out-of-range or wrapped write is conservatively treated as visible.
typedef struct {
    int mode, x, y, w, h, linear, force, scale, aspect_w, aspect_h, margin;
} AcSkipView;

typedef struct {
    AcSkipView view;
    uint64_t submitted;
    int valid, dirty, bank, turbo;
} AcSkipHistory;

static inline void ac_skip_write(AcSkipHistory *s, int y0, int y1, int rows) {
    if (!s->valid || s->dirty) return;
    int edge = s->view.linear ? 1 : 0;
    if (y0 > y1 || y0 < 0 || y1 >= rows ||
        (y0 < s->view.y + s->view.h + edge && y1 >= s->view.y - edge))
        s->dirty = 1;
}

static inline int ac_skip_same_view(const AcSkipView *a, const AcSkipView *b) {
    return a->mode == b->mode && a->x == b->x && a->y == b->y &&
           a->w == b->w && a->h == b->h && a->linear == b->linear &&
           a->force == b->force && a->scale == b->scale &&
           a->aspect_w == b->aspect_w && a->aspect_h == b->aspect_h &&
           a->margin == b->margin;
}

// Only the render producer mutates this history. A failed or unfinished
// transfer cannot supply a reference. A repeat consumes the reference,
// so two scheduled deliveries can never be skipped in a row.
static inline int ac_skip_unchanged(AcSkipHistory *s, AcSkipView v, AcSkipTiming t,
                                    uint64_t now, int rows, int bank, int completed, int blocked) {
    if (blocked || !t.period || (v.mode != 1 && v.mode != 2) || v.w <= 0 ||
        v.y < 0 || v.h <= 0 || v.h > rows || v.y > rows - v.h) {
        s->valid = 0;
        return 0;
    }
    if (s->valid && !s->dirty && completed && s->bank == (bank ^ 1) &&
        s->turbo == t.turbo && ac_recent_picture(s->submitted, now, t.period) &&
        ac_skip_same_view(&s->view, &v)) {
        s->valid = 0;
        return 1;
    }
    s->view = v;
    s->submitted = now;
    s->valid = 1;
    s->bank = bank;
    s->turbo = t.turbo;
    s->dirty = 0;
    return 0;
}
