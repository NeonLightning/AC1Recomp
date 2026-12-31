/* Standalone fixture. No game data or existing save paths required.
 * cc -std=c11 -Ipsxrecomp/runtime/include scripts/test_pp_save_layout.c \
 *    psxrecomp/runtime/src/psx_sha256.c -lz -o test_pp_save_layout
 */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include "ac_pp_save_layout.h"

enum { RAM = 2 * 1024 * 1024, DIR = 2048, RAM_HEADER = 36 };
static uint8_t memory[RAM], file[RAM + 16384];
static AcPpDirectory directory[2];
static uint8_t synthetic[2][DIR];

static void fixtures(void) {
    for (int i = 0; i < 2; ++i) {
        directory[i].extent = 0x10111u + 7u * i;
        uint8_t *sector = synthetic[i];
        for (int j = 0; j < DIR; ++j) sector[j] = (uint8_t)(i + j * 9);
        PstW w;
        pst_w_init(&w, sector + 2, 4);
        assert(pst_w_u32(&w, directory[i].extent));
        sector[32] = 1;
        sector[33] = 0;
        psx_sha256_compute(sector, DIR, directory[i].sha256);
    }
}

static size_t slot(int compressed) {
    PstW w;
    const uint32_t header[9] = {BOOT_STATE_MAGIC, 11, 0, 0x80011e94u, 0, 0, 18, 19, 0};
    pst_w_init(&w, file, sizeof(file));
    for (int i = 0; i < 9; ++i) assert(pst_w_u32(&w, header[i]));
    assert(pst_w_u32(&w, BS_SEC_RAM));
    assert(pst_w_u32(&w, compressed ? BOOT_STATE_SEC_ZLIB : 0));
    if (compressed) {
        uLongf bytes = compressBound(RAM);
        uint8_t *packed = (uint8_t *)malloc(bytes);
        assert(packed && compress2(packed, &bytes, memory, RAM, 1) == Z_OK);
        assert(pst_w_u64(&w, bytes + 4));
        assert(pst_w_u32(&w, RAM));
        assert(pst_w_bytes(&w, packed, bytes));
        free(packed);
    } else {
        assert(pst_w_u64(&w, RAM));
        assert(pst_w_bytes(&w, memory, RAM));
    }
    /* Framing only. The real loader still verifies every actual device. */
    for (int i = 0; i < 18; ++i) {
        assert(pst_w_u32(&w, 32u + i));
        assert(pst_w_u32(&w, 0) && pst_w_u64(&w, 0));
    }
    return w.written;
}
static void expect_unknown(size_t n) {
    assert(ac_pp_slot_layout(file, n, directory) == AC_PP_UNKNOWN);
}
static void check_format(int compressed, int expected) {
    size_t n = slot(compressed);
    uint8_t before[32], after[32];
    psx_sha256_compute(file, n, before);
    assert(ac_pp_slot_layout(file, n, directory) == expected);
    assert(ac_pp_slot_layout(file, n, ac_pp_str_directories) == AC_PP_UNKNOWN);
    psx_sha256_compute(file, n, after);
    assert(memcmp(before, after, sizeof(before)) == 0);
    for (size_t j = 0; j < RAM_HEADER + 17; ++j) expect_unknown(j);
    expect_unknown(n - 1);
    expect_unknown(n + 1);
    const size_t invalid[] = {0, 4, 12, 28, RAM_HEADER, RAM_HEADER + 4, RAM_HEADER + 15};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        file[invalid[i]] ^= 0x80;
        expect_unknown(n);
        file[invalid[i]] ^= 0x80;
    }
    file[n - 16] = BS_SEC_RAM;
    expect_unknown(n);
    file[n - 16] = 49;
    if (compressed) {
        file[RAM_HEADER + 16] ^= 1;
        expect_unknown(n);
        file[RAM_HEADER + 16] ^= 1;
        file[RAM_HEADER + 20] ^= 0x80;
        expect_unknown(n);
    }
}

int main(void) {
    fixtures();
    assert(ac_pp_slot_layout(NULL, 96, directory) == AC_PP_UNKNOWN);
    assert(ac_pp_ram_layout(memory, DIR - 1, directory) == AC_PP_UNKNOWN);
    for (int i = 0; i < 2; ++i) {
        const size_t offset = i == 0 ? 0 : RAM - DIR;
        memset(memory, 0, sizeof(memory));
        memcpy(memory + offset, synthetic[i], DIR);
        for (int mode = 0; mode < 2; ++mode) check_format(mode, i + 1);
        memory[offset + DIR - 1] ^= 1;
        assert(ac_pp_ram_layout(memory, RAM, directory) == AC_PP_UNKNOWN);
    }
    memset(memory, 0, sizeof(memory));
    memcpy(memory + 99, synthetic[0], DIR);
    assert(ac_pp_ram_layout(memory, RAM, directory) == AC_PP_US);
    memcpy(memory + 12913, synthetic[1], DIR);
    assert(ac_pp_ram_layout(memory, RAM, directory) == AC_PP_UNKNOWN);
    for (int i = 0; i < 17; ++i) memcpy(memory + i * DIR, synthetic[0], 34);
    assert(ac_pp_ram_layout(memory, RAM, directory) == AC_PP_UNKNOWN);
    for (int mounted = 0; mounted <= 3; ++mounted) {
        for (int saved = 0; saved <= 3; ++saved) {
            const char *why = ac_pp_layout_refusal(mounted, saved);
            if (mounted == AC_PP_US && saved == AC_PP_UNDUB)
                assert(why && strstr(why, "Undub on"));
            else if (mounted == AC_PP_UNDUB && saved == AC_PP_US)
                assert(why && strstr(why, "Undub off"));
            else
                assert(!why);
        }
    }
    puts("PP save layout checks passed.");
    return 0;
}
