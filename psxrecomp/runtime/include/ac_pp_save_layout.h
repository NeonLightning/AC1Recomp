#pragma once
#include "boot_state.h"
#include "pst_wire.h"
#include "psx_sha256.h"
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

/* A v11 slot stores CD positions but no patch identity. PP keeps the whole
 * GG/STR ISO directory in RAM in some scenes. The standard self-record's
 * extent is only a search hint. Require the SHA-256 of all 2048 bytes from
 * the independently verified mounted image. Never infer a layout from a
 * save version, a filename, the current CD position or an isolated LBA. */
enum { AC_PP_UNKNOWN = 0, AC_PP_US = 1, AC_PP_UNDUB = 2 };
typedef struct {
    uint32_t extent;
    uint8_t sha256[32];
} AcPpDirectory;

static const AcPpDirectory ac_pp_str_directories[2] = {
    {128439u, {
        0xef, 0x13, 0xd9, 0x74, 0xae, 0x3c, 0x69, 0xf7,
        0x8a, 0xbf, 0xad, 0x41, 0x31, 0x14, 0x72, 0x4b,
        0x79, 0xb5, 0x1b, 0x99, 0x66, 0x74, 0x7f, 0x4c,
        0x32, 0x59, 0xa9, 0x0f, 0xd3, 0x96, 0x96, 0x04}},
    {131765u, {
        0xfd, 0x29, 0x44, 0xb0, 0xc2, 0x4a, 0xde, 0x2f,
        0xcf, 0x46, 0x87, 0xca, 0xaf, 0x31, 0x63, 0xbc,
        0xb2, 0xb9, 0xc7, 0xb0, 0xb7, 0x56, 0x37, 0x34,
        0xd8, 0x05, 0xe0, 0xd0, 0x64, 0x75, 0x15, 0x72}},
};

static inline int ac_pp_ram_layout(const uint8_t *ram, size_t size,
                                   const AcPpDirectory directories[2]) {
    enum { SECTOR = 2048 };
    if (!ram || size < SECTOR) return AC_PP_UNKNOWN;
    const uint8_t *last = ram + size - SECTOR;
    int match = AC_PP_UNKNOWN;
    unsigned candidates = 0;
    for (int i = 0; i < 2; ++i) {
        const uint32_t extent = directories[i].extent;
        const uint8_t *cursor = ram;
        while (cursor <= last) {
            const uint8_t *hit = (const uint8_t *)memchr(
                cursor + 2, (uint8_t)extent, (size_t)(last - cursor) + 1);
            if (!hit) break;
            const uint8_t *dir = hit - 2;
            cursor = dir + 1;
            if (dir[3] != (uint8_t)(extent >> 8) ||
                dir[4] != (uint8_t)(extent >> 16) || dir[5] != (uint8_t)(extent >> 24) ||
                dir[32] != 1 || dir[33] != 0) continue;
            /* Bound work on malformed or repetitive inputs. A second,
             * conflicting directory makes the whole hint inconclusive. */
            if (++candidates > 16) return AC_PP_UNKNOWN;
            uint8_t hash[32];
            psx_sha256_compute(dir, SECTOR, hash);
            if (memcmp(hash, directories[i].sha256, sizeof(hash))) continue;
            if (match) return AC_PP_UNKNOWN;
            match = i == 0 ? AC_PP_US : AC_PP_UNDUB;
            break;
        }
    }
    return match;
}

/* Called after the regular header and offline migration checks. Read only
 * the normal v11 slot framing and its one 2 MiB RAM section. Malformed,
 * ambiguous and unfamiliar states are left to the unmodified full loader.
 * Nothing here can authorize a load or alter a byte of the source. */
static inline int ac_pp_slot_layout(const uint8_t *file, size_t size,
                                    const AcPpDirectory directories[2]) {
    if (!file || size < BOOT_STATE_HEADER_WIRE_BYTES || size > 16u * 1024u * 1024u)
        return AC_PP_UNKNOWN;
    PstR r;
    uint32_t h[9];
    pst_r_init(&r, file, size);
    for (int i = 0; i < 9; ++i)
        if (!pst_r_u32(&r, &h[i])) return AC_PP_UNKNOWN;
    if (h[0] != BOOT_STATE_MAGIC || h[1] != BOOT_STATE_VERSION_WITHOUT_HOST ||
        h[3] != 0x80011e94u || h[7] != 19u) return AC_PP_UNKNOWN;

    const uint8_t *ram = NULL;
    size_t bytes = 0;
    uint32_t flags = 0;
    for (uint32_t i = 0; i < h[7]; ++i) {
        uint32_t tag, pad;
        uint64_t len;
        if (!pst_r_u32(&r, &tag) || !pst_r_u32(&r, &pad) || !pst_r_u64(&r, &len) ||
            (pad != 0 && pad != BOOT_STATE_SEC_ZLIB) || len > (uint64_t)(r.end - r.p))
            return AC_PP_UNKNOWN;
        if (tag == BS_SEC_RAM) {
            if (ram) return AC_PP_UNKNOWN;
            ram = r.p;
            bytes = (size_t)len;
            flags = pad;
        }
        r.p += (size_t)len;
    }
    if (r.p != r.end || !ram) return AC_PP_UNKNOWN;
    enum { RAM_BYTES = 2 * 1024 * 1024 };
    if (!flags)
        return bytes == RAM_BYTES ? ac_pp_ram_layout(ram, bytes, directories) : AC_PP_UNKNOWN;
    pst_r_init(&r, ram, bytes);
    uint32_t raw;
    if (!pst_r_u32(&r, &raw) || raw != RAM_BYTES) return AC_PP_UNKNOWN;
    uint8_t *copy = (uint8_t *)malloc(raw);
    if (!copy) return AC_PP_UNKNOWN;
    uLongf len = raw;
    int layout = AC_PP_UNKNOWN;
    if (uncompress(copy, &len, r.p, (uLong)(r.end - r.p)) == Z_OK && len == raw)
        layout = ac_pp_ram_layout(copy, raw, directories);
    free(copy);
    return layout;
}

static inline const char *ac_pp_layout_refusal(int mounted, int saved) {
    if (mounted == AC_PP_UNDUB && saved == AC_PP_US)
        return "Use the original US disc with Undub off. Rerun setup if you changed discs.";
    if (mounted == AC_PP_US && saved == AC_PP_UNDUB)
        return "Turn Undub on with the original disc, or run setup with the patched disc.";
    return NULL;
}
