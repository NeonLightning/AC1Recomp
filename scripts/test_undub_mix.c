/* Test the host-only continuation with the real SPU queues and mixer. */
#define AC_UNDUB_XA 1
#include "../psxrecomp/runtime/src/spu.c"
#include <assert.h>

int main(void) {
    const int16_t pcm[] = {16000, -16000, 8000, -8000};
    RREG(0x1F801DB0u) = RREG(0x1F801DB2u) = 0x4000;
    cd_read_pos = SPU_CD_RING_FRAMES - 1;
    cd_write_pos = 0;
    cd_frame_count = 1;
    cd_ring[2 * cd_read_pos] = 6000;
    cd_ring[2 * cd_read_pos + 1] = -6000;
    assert(spu_undub_begin() && cd_frame_count == 0);
    spu_undub_append(pcm, 2);
    spu_cd_audio_reset();
    RREG(0x1F801DB0u) = RREG(0x1F801DB2u) = 0;
    const int expected[] = {3000, 8000, 4000, 0};
    for (int i = 0; i < 4; ++i) {
        int32_t left = 1, right = 1;
        mix_undub(&left, &right);
        assert(left == expected[i]+1 && right == 1-expected[i]);
    }
    assert(spu_undub_begin());
    spu_undub_append(pcm, 2);
    spu_undub_cancel();
    assert(speech_end == 0);
    // The game has switched the CD input off and changed its input gain.
    // The continuation still reaches the output with the previous gain.
    RREG(0x1F801DAAu) = 0xc000;
    RREG(0x1F801D80u) = RREG(0x1F801D82u) = 0x2000;
    RREG(0x1F801DB0u) = RREG(0x1F801DB2u) = 0x4000;
    assert(spu_undub_begin());
    spu_undub_append(pcm, 2);
    spu_cd_audio_reset();
    RREG(0x1F801DB0u) = RREG(0x1F801DB2u) = 0;
    int16_t actual[6];
    spu_render_block(actual, 3);
    assert(actual[0] == 4000 && actual[1] == -4000);
    assert(actual[2] == 2000 && actual[3] == -2000);
    assert(actual[4] == 0 && actual[5] == 0);
    return 0;
}

uint64_t s_frame_count;
uint64_t psx_get_cycle_count(void) { return 0; }
void psx_irq_raise(uint32_t bit, uint32_t detail) {}
bool spu_shadow_enabled(void) { return false; }
void spu_shadow_process(int16_t *samples, int frames) {}
void audio_trace_pcm(int tap, const int16_t *samples, int frames) {}
