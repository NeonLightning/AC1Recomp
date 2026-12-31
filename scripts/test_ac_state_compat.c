#ifdef TEST_UNITY_COMPAT
#include "unity_compat.h"
#else
#include "../psxrecomp/runtime/include/ac_state_compat.h"
#endif
#include <assert.h>
#include <string.h>

static uint32_t emitter = 0xb493b3fa;
static uint32_t current = 0xbb2d7eff;

static void check_source_abi(uint32_t entry, uint32_t codegen, uint32_t execution, uint32_t source_abi) {
    uint8_t saved[40], copy[40];
    uint32_t fields[] = {BOOT_STATE_MAGIC, 11, 0xc4daeb88, entry, codegen, source_abi, 18,
                         19, execution, 0x12345678};
    PstW w;
    pst_w_init(&w, saved, sizeof saved);
    for (unsigned i = 0; i < 10; ++i) assert(pst_w_u32(&w, fields[i]));
    memcpy(copy, saved, sizeof saved);
    assert(ac_prepare_legacy_slot(copy, sizeof copy, entry, emitter, current));
    assert(!ac_prepare_legacy_slot(copy, sizeof copy, entry, emitter, current));
    for (unsigned i = 0; i < sizeof saved; ++i)
        if (i / 4 != 4 && i / 4 != 5 && i / 4 != 8) assert(copy[i] == saved[i]);
    PstR r;
    uint32_t v;
    pst_r_init(&r, copy + 16, 4);
    assert(pst_r_u32(&r, &v) && v == emitter);
    pst_r_init(&r, copy + 20, 4);
    assert(pst_r_u32(&r, &v) && v == (uint32_t)PSX_OVERLAY_ABI_TAG);
    pst_r_init(&r, copy + 32, 4);
    assert(pst_r_u32(&r, &v) && v == current);
    assert(!ac_prepare_legacy_slot(saved, 35, entry, emitter, current));
    assert(!ac_prepare_legacy_slot(saved, 40, entry ^ 4, emitter, current));
    assert(!ac_prepare_legacy_slot(saved, 40, entry, emitter, current ^ 1));
    assert(!ac_prepare_legacy_slot(saved, 40, entry, emitter ^ 1, current));
    for (unsigned i = 0; i < 36; ++i) {
        if (i / 4 == 2) continue; /* BIOS checked by boot_state_load_buffer_checked. */
        memcpy(copy, saved, sizeof saved);
        copy[i] ^= 1;
        assert(!ac_prepare_legacy_slot(copy, sizeof copy, entry, emitter, current));
        copy[i] ^= 1;
        assert(!memcmp(copy, saved, sizeof saved));
    }
    /* A valid older execution identity does not admit an unknown flavor. */
    pst_w_init(&w, saved + 20, 4);
    assert(pst_w_u32(&w, 0x10027u));
    memcpy(copy, saved, sizeof saved);
    assert(!ac_prepare_legacy_slot(copy, sizeof copy, entry, emitter, current));
    assert(!memcmp(copy, saved, sizeof saved));
}

static void check(uint32_t entry, uint32_t codegen, uint32_t execution) {
    check_source_abi(entry, codegen, execution, 39u);
    if ((uint32_t)PSX_OVERLAY_ABI_TAG != 39u)
        check_source_abi(entry, codegen, execution, (uint32_t)PSX_OVERLAY_ABI_TAG);
}

static void check_same_profile_old_abi(uint32_t entry) {
    uint8_t saved[40], copy[40];
    uint32_t fields[] = {BOOT_STATE_MAGIC, 11, 0xc4daeb88, entry, emitter, 39, 18,
                         19, current, 0x12345678};
    PstW w;
    pst_w_init(&w, saved, sizeof saved);
    for (unsigned i = 0; i < 10; ++i) assert(pst_w_u32(&w, fields[i]));
    memcpy(copy, saved, sizeof saved);
    const int retagged = (uint32_t)PSX_OVERLAY_ABI_TAG != 39u;
    assert(ac_prepare_legacy_slot(copy, sizeof copy, entry, emitter, current) == retagged);
    if (retagged) {
        PstR r;
        uint32_t v;
        pst_r_init(&r, copy + 20, 4);
        assert(pst_r_u32(&r, &v) && v == (uint32_t)PSX_OVERLAY_ABI_TAG);
        for (unsigned i = 0; i < sizeof saved; ++i)
            if (i / 4 != 5) assert(copy[i] == saved[i]);
    } else assert(!memcmp(copy, saved, sizeof saved));
    /* A different overlay flavor must never be admitted. */
    memcpy(copy, saved, sizeof saved);
    pst_w_init(&w, copy + 20, 4);
    assert(pst_w_u32(&w, 0x10027u));
    memcpy(saved, copy, sizeof saved);
    assert(!ac_prepare_legacy_slot(copy, sizeof copy, entry, emitter, current));
    assert(!memcmp(copy, saved, sizeof saved));
}

#ifdef TEST_UNITY_COMPAT
static void reject_slot(uint32_t entry, uint32_t codegen, uint32_t execution) {
    uint8_t saved[40], copy[40];
    uint32_t fields[] = {BOOT_STATE_MAGIC, 11, 0xc4daeb88, entry, codegen, 39,
                         18, 19, execution, 0x12345678};
    PstW w;
    pst_w_init(&w, saved, sizeof saved);
    for (unsigned i = 0; i < 10; ++i) assert(pst_w_u32(&w, fields[i]));
    memcpy(copy, saved, sizeof saved);
    assert(!ac_prepare_legacy_slot(copy, sizeof copy, entry, emitter, current));
    assert(!memcmp(copy, saved, sizeof saved));
}
#endif

int main(void) {
    check_same_profile_old_abi(0x80011e6c);
#ifdef TEST_UNITY_COMPAT
    const uint32_t entries[] = {0x80011e6c, 0x80011e94, 0x80011d84};
    const uint32_t profiles[] = {0xbb2d7eff, 0x03007f1d, 0x593bacc2, 0x4c697d72, 0x1bb0b69c, 0x21b8b3ec,
                                 0x0853d203, 0xd0cb6da5, 0x53e540a1, 0x20e1e9b5};
    for (unsigned dest = 0; dest < sizeof profiles / sizeof *profiles; ++dest) {
        current = profiles[dest];
        for (unsigned i = 0; i < sizeof entries / sizeof *entries; ++i) {
            check(entries[i], 0x4933800e, 0xdbf49387);
            check(entries[i], emitter, 0xb5399905);
            for (unsigned src = 0; src < dest && src < (dest < 8 ? 6 : 8); ++src)
                check(entries[i], emitter, profiles[src]);
            check_same_profile_old_abi(entries[i]);
        }
    }
    emitter = 0x7f88aa51;
    for (unsigned dest = 8; dest < 10; ++dest) {
        current = profiles[dest];
        for (unsigned i = 0; i < sizeof entries / sizeof *entries; ++i) {
            check(entries[i], 0x4933800e, 0xdbf49387);
            check(entries[i], 0xb493b3fa, 0xb5399905);
            for (unsigned src = 0; src < 10; ++src)
                check(entries[i], 0xb493b3fa, profiles[src]);
            if (dest == 8) check(entries[i], emitter, profiles[9]);
            check_same_profile_old_abi(entries[i]);
        }
    }
    const uint32_t mission_profiles[] = {0xed069a3e, 0xd88a7120, 0x6fd56f02};
    current = profiles[8];
    for (unsigned dest = 0; dest < sizeof mission_profiles / sizeof *mission_profiles; ++dest) {
        emitter = mission_profiles[dest];
        for (unsigned i = 0; i < sizeof entries / sizeof *entries; ++i) {
            check(entries[i], 0x4933800e, 0xdbf49387);
            check(entries[i], 0xb493b3fa, 0xb5399905);
            for (unsigned src = 0; src < 10; ++src)
                check(entries[i], 0xb493b3fa, profiles[src]);
            check(entries[i], 0x7f88aa51, profiles[8]);
            check(entries[i], 0x7f88aa51, profiles[9]);
            for (unsigned src = 0; src < sizeof mission_profiles / sizeof *mission_profiles; ++src) {
                if (src < dest) check(entries[i], mission_profiles[src], profiles[8]);
                if (src > dest) reject_slot(entries[i], mission_profiles[src], profiles[8]);
                reject_slot(entries[i], mission_profiles[src], profiles[9]);
            }
            check_same_profile_old_abi(entries[i]);
        }
    }
    /* The earlier trial and migrations from it are AC1-only. */
    const uint32_t ac1_profiles[] = {0x92e28484, 0xc2905d0b};
    for (unsigned n = 0; n < sizeof ac1_profiles / sizeof *ac1_profiles; ++n) {
        current = ac1_profiles[n];
        emitter = 0x6fd56f02;
        check(entries[0], 0x4933800e, 0xdbf49387);
        check(entries[0], 0xb493b3fa, 0xb5399905);
        for (unsigned i = 0; i < sizeof profiles / sizeof *profiles; ++i)
            check(entries[0], 0xb493b3fa, profiles[i]);
        check(entries[0], 0x7f88aa51, profiles[8]);
        check(entries[0], 0x7f88aa51, profiles[9]);
        for (unsigned i = 0; i < sizeof mission_profiles / sizeof *mission_profiles; ++i) {
            check(entries[0], mission_profiles[i], profiles[8]);
            reject_slot(entries[0], mission_profiles[i], profiles[9]);
        }
        check_same_profile_old_abi(entries[0]);
        for (unsigned i = 1; i < sizeof entries / sizeof *entries; ++i) {
            if (n == 1 && i == 1) {
                check(entries[i], 0x4933800e, 0xdbf49387);
                check(entries[i], 0xb493b3fa, 0x0853d203);
                check(entries[i], 0x7f88aa51, profiles[9]);
                check(entries[i], emitter, profiles[8]);
                check_same_profile_old_abi(entries[i]);
                reject_slot(entries[i], emitter, profiles[9]);
                reject_slot(entries[i], emitter, 0x92e28484);
            } else {
                reject_slot(entries[i], 0x4933800e, 0xdbf49387);
                reject_slot(entries[i], emitter, profiles[8]);
            }
        }
        reject_slot(0x80011e95, emitter, profiles[8]);
        emitter = 0xd88a7120;
        reject_slot(entries[1], 0x6fd56f02, profiles[8]);
        reject_slot(entries[0], 0x6fd56f02, profiles[8]);
        emitter = 0x6fd56f02;
        reject_slot(entries[0], 0xd88a7120, 0x92e28484);
        if (n == 1) {
            check(entries[0], emitter, 0x92e28484);
            reject_slot(entries[1], emitter, 0x92e28484);
            reject_slot(entries[2], emitter, 0x92e28484);
        } else {
            reject_slot(entries[0], emitter, 0xc2905d0b);
        }
    }
    current = 0xc867b7a9;
    check(entries[1], 0xb493b3fa, 0x0853d203);
    check(entries[1], emitter, profiles[8]);
    check(entries[1], emitter, 0xc2905d0b);
    check_same_profile_old_abi(entries[1]);
    reject_slot(entries[0], emitter, profiles[8]);
    reject_slot(entries[2], emitter, profiles[8]);
    reject_slot(entries[1], emitter, 0x73582618);
    reject_slot(entries[1], emitter, 0x92e28484);
    reject_slot(entries[1], 0xd88a7120, 0xc2905d0b);
    current = 0xc2905d0b;
    reject_slot(entries[1], emitter, 0xc867b7a9);
    current = profiles[8];
    reject_slot(entries[0], emitter, 0x92e28484);
    reject_slot(entries[0], emitter, 0xc2905d0b);
    const uint32_t opening[] = {0xceb7a4da, 0xb79a1726};
    for (unsigned game = 0; game < 2; ++game) {
        current = opening[game];
        const uint32_t entry = entries[game];
        check(entry, 0x4933800e, 0xdbf49387);
        check(entry, 0xb493b3fa, 0x0853d203);
        check(entry, 0xd88a7120, profiles[8]);
        check(entry, emitter, profiles[8]);
        check(entry, emitter, 0xc2905d0b);
        check(entry, emitter, game ? 0xc867b7a9 : 0x92e28484);
        check_same_profile_old_abi(entry);
        reject_slot(entry, emitter, game ? 0x92e28484 : 0xc867b7a9);
        reject_slot(entry, emitter, opening[1-game]);
        reject_slot(entry, emitter, 0x444baf1c);
        reject_slot(entry, emitter, 0x0a7733a0);
        reject_slot(entry, emitter, 0x6b4ee01e);
        reject_slot(entry, emitter, 0xaad5b562);
        reject_slot(entry, emitter, 0x69cc29ce);   /* diagnostic only */
        reject_slot(entry, emitter, 0xbcc733df);   /* diagnostic only */
        reject_slot(entry, 0xd88a7120, 0xc2905d0b);
        reject_slot(entries[1-game], emitter, 0xc2905d0b);
        reject_slot(entries[2], emitter, 0xc2905d0b);
        current = game ? 0xc867b7a9 : 0xc2905d0b;
        reject_slot(entry, emitter, opening[game]);
    }
    /* The Master timer profile accepts the previous host only for Master. */
    const uint32_t master = 0x81739d13;
    current = master;
    check(entries[2], emitter, opening[0]);
    reject_slot(entries[0], emitter, opening[0]);
    reject_slot(entries[1], emitter, opening[0]);
    reject_slot(entries[2], 0xd88a7120, opening[0]);
    reject_slot(entries[2], emitter, 0x2275835e);
    reject_slot(entries[2], emitter, 0x89072ad4);
    reject_slot(entries[2], emitter, 0xfc873d5c);
    check(entries[2], 0x4933800e, 0xdbf49387);
    check(entries[2], 0xb493b3fa, 0x53e540a1);
    check(entries[2], 0xd88a7120, 0x53e540a1);
    check(entries[2], emitter, 0x53e540a1);
    check_same_profile_old_abi(entries[2]);
    reject_slot(entries[2], emitter, 0xc2905d0b);
    reject_slot(entries[2], emitter, 0x92e28484);
    reject_slot(entries[2], emitter, 0xc867b7a9);
    reject_slot(entries[2], emitter, opening[1]);
    reject_slot(entries[2], 0xb493b3fa, 0xfc873d5c); /* private scanner */
    reject_slot(entries[2], 0x4f7eacde, 0x53e540a1);
    current = opening[0];
    reject_slot(entries[2], emitter, master);
    current = 0x53e540a1;
    reject_slot(entries[2], emitter, master);
    reject_slot(entries[2], emitter, opening[0]);
#else
    check(0x80011e6c, 0x4933800e, 0xdbf49387);
    check(0x80011e6c, emitter, 0xb5399905);
    check(0x80011e94, emitter, 0xb5399905);
    check(0x80011d84, emitter, 0xb5399905);
#endif
}
