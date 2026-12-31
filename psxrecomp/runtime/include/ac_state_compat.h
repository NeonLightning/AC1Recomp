#pragma once
#include "boot_state.h"
#include "overlay_api.h"
#include "pst_wire.h"

/* Offline AC slots only. The HUD submission change altered the execution
 * identity without changing the saved machine. These v11 profiles have no
 * extra RAM, enhancement memory or host-provider cookie. Require the exact
 * pair, never just a matching version or entry point. The caller still runs
 * the normal header, section and resume-PC checks on this private copy.
 * A PGXP build changes only the overlay ABI flavor tag (base = 0, PGXP = 2),
 * not the saved PSX machine; retag reviewed base-flavor slots in memory. */
static inline int ac_prepare_legacy_slot(uint8_t *data, size_t size,
                                        uint32_t entry, uint32_t codegen,
                                        uint32_t execution) {
    if (size < BOOT_STATE_HEADER_WIRE_BYTES || !data ||
        codegen != 0xb493b3fau || execution != 0xbb2d7effu)
        return 0;
    if (entry != 0x80011e6cu && entry != 0x80011e94u && entry != 0x80011d84u)
        return 0;
    PstR r;
    uint32_t h[9];
    pst_r_init(&r, data, size);
    for (int i = 0; i < 9; ++i)
        if (!pst_r_u32(&r, &h[i])) return 0;
    if (h[0] != BOOT_STATE_MAGIC || h[1] != BOOT_STATE_VERSION_WITHOUT_HOST ||
        h[3] != entry || h[6] != 18u || h[7] != 19u)
        return 0;
    const uint32_t saved_abi = h[5];
    if (saved_abi != 39u && saved_abi != (uint32_t)PSX_OVERLAY_ABI_TAG)
        return 0;
    const int previous = h[4] == codegen && h[8] == 0xb5399905u;
    const int earlier = h[4] == 0x4933800eu && h[8] == 0xdbf49387u;
    const int same_profile_old_abi = saved_abi == 39u &&
        (uint32_t)PSX_OVERLAY_ABI_TAG != 39u &&
        h[4] == codegen && h[8] == execution;
    if (!previous && !earlier && !same_profile_old_abi) return 0;

    PstW w;
    pst_w_init(&w, data + 16, 4);
    if (!pst_w_u32(&w, codegen)) return 0;
    pst_w_init(&w, data + 20, 4);
    if (!pst_w_u32(&w, (uint32_t)PSX_OVERLAY_ABI_TAG)) return 0;
    pst_w_init(&w, data + 32, 4);
    return pst_w_u32(&w, execution);
}
