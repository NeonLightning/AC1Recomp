/* Compare interrupted and uninterrupted mono XA playback using a private
 * reference BIN. Compile with -O2 -ffunction-sections -fdata-sections
 * -Ipsxrecomp/runtime/include -Wl,--gc-sections. */
#define AC_UNDUB_XA 1
#include "../psxrecomp/runtime/src/cdrom.c"
#include <assert.h>

static int16_t reference[226 * 9408 * 2];
static size_t cursor, frames_per_sector;
static unsigned first, limit;

int iso_undub_voice(void *h, uint32_t sector) {
    return h && sector >= first && sector < limit;
}
int iso_read_raw_sector(void *h, uint32_t sector, uint8_t *out, int n) {
    return !fseek(h, sector * 2352L, SEEK_SET) && fread(out, 1, n, h) == (size_t)n;
}
void spu_undub_cancel(void) {}
int spu_undub_begin(void) { return 1; }
void spu_undub_append(const int16_t *data, uint32_t frames) {
    assert(frames == frames_per_sector && cursor + frames <= 226 * 9408);
    assert(!memcmp(data, reference + cursor * 2, frames * 4));
    cursor += frames;
}

int main(int argc, char **argv) {
    assert(argc == 4);
    iso_handle = fopen(argv[1], "rb");
    first = atoi(argv[2]);
    limit = atoi(argv[3]);
    assert(iso_handle);
    unsigned lines = 0;
    for (unsigned pos = first; pos < limit; ++pos) {
        uint8_t raw[2352];
        if (!iso_read_raw_sector(iso_handle, pos, raw, sizeof raw)) return 1;
        if (raw[18] != 0x64 || (raw[19] != 0 && raw[19] != 4) || raw[17] >= 16) continue;
        if (pos >= first + 16) {
            uint8_t prev[2352];
            assert(iso_read_raw_sector(iso_handle, pos - 16, prev, sizeof prev));
            if (prev[18] == 0x64 && prev[17] == raw[17]) continue;
        }
        xa_reset_decode();
        xa_stream_coding = raw[19];
        int rate = raw[19] ? 18900 : 37800;
        frames_per_sector = raw[19] ? 9408 : 4704;
        unsigned count = 0;
        do {
            int16_t native[XA_NATIVE_FRAMES * 2];
            assert(count < 226 && iso_read_raw_sector(iso_handle, pos + count*16, raw, sizeof raw));
            if (raw[18] == 0x80) break; /* MoA uses a separate EOF sector */
            assert(raw[18] == 0x64 || raw[18] == 0xe4);
            int n = xa_decode_sector_4bit_mono(raw + 24, native);
            assert(xa_resample_to_44100(native, n, rate, reference + count*frames_per_sector*2, 9408) == (int)frames_per_sector);
            ++count;
        } while (!(raw[18] & 0x80));
        xa_reset_decode();
        assert(count);
        unsigned cut = count/2;
        assert(iso_read_raw_sector(iso_handle, pos, raw, sizeof raw));
        xa_stream_coding = raw[19];
        for (unsigned i = 0; i < cut; ++i) {
            int16_t native[XA_NATIVE_FRAMES * 2];
            assert(iso_read_raw_sector(iso_handle, pos + i*16, raw, sizeof raw));
            xa_decode_sector_4bit_mono(raw + 24, native);
        }
        xa_stream_file = raw[16];
        xa_stream_channel = raw[17];
        xa_stream_active = voice_pending = 1;
        voice_next = pos + cut*16;
        cursor = cut * frames_per_sector;
        finish_voice();
        assert(!voice_pending && cursor == count * frames_per_sector);
        ++lines;
    }
    fclose(iso_handle);
    printf("Matched %u interrupted lines\n", lines);
    return !lines;
}
