#pragma once
#include <stdint.h>
static inline int16_t ac_xa_clamp(int32_t x) {
    return (int16_t)(x < -32768 ? -32768 : x > 32767 ? 32767 : x);
}
static inline int ac_xa_stereo(int32_t* xa_hist_l, int32_t* xa_hist_r, const uint8_t* data, int16_t* out) {
    static const int k0[5] = { 0, 60, 115, 98, 122 };
    static const int k1[5] = { 0, 0, -52, -55, -60 };
    int pair = 0;

    for (int g = 0; g < 18; g++) {
        const uint8_t* grp = data + g * 128;
        for (int blk = 0; blk < 4; blk++) {
            uint8_t hdr_l = grp[4 + blk * 2];
            uint8_t hdr_r = grp[4 + blk * 2 + 1];
            int shift_l = 12 - (int)(hdr_l & 0x0F);
            int shift_r = 12 - (int)(hdr_r & 0x0F);
            int filter_l = (hdr_l >> 4) & 0x03;
            int filter_r = (hdr_r >> 4) & 0x03;
            if (shift_l < 0) shift_l = 0;
            if (shift_r < 0) shift_r = 0;

            for (int i = 0; i < 28; i++) {
                uint8_t b = grp[16 + blk + i * 4];
                int32_t nib_l = b & 0x0F;
                int32_t nib_r = (b >> 4) & 0x0F;
                if (nib_l >= 8) nib_l -= 16;
                if (nib_r >= 8) nib_r -= 16;

                int32_t sample_l = (nib_l * (1 << shift_l))
                    + ((k0[filter_l] * xa_hist_l[0] + k1[filter_l] * xa_hist_l[1] + 32) >> 6);
                int32_t sample_r = (nib_r * (1 << shift_r))
                    + ((k0[filter_r] * xa_hist_r[0] + k1[filter_r] * xa_hist_r[1] + 32) >> 6);
                sample_l = ac_xa_clamp(sample_l);
                sample_r = ac_xa_clamp(sample_r);
                xa_hist_l[1] = xa_hist_l[0];
                xa_hist_l[0] = sample_l;
                xa_hist_r[1] = xa_hist_r[0];
                xa_hist_r[0] = sample_r;

                out[pair * 2 + 0] = (int16_t)sample_l;
                out[pair * 2 + 1] = (int16_t)sample_r;
                pair++;
            }
        }
    }

    return pair;
}
