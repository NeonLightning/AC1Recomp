// miniaudio 0.11.23 + stb_vorbis f58f558c (public domain, licenses in source).
// Decode only. Playback and timing remain in the PSX mixer or SDL preview.
#ifdef _WIN32
#include <windows.h>
#endif
#define MA_NO_DEVICE_IO
#define MA_NO_ENGINE
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define STB_VORBIS_HEADER_ONLY
#include "../../third_party/music/stb_vorbis.c"
#define MINIAUDIO_IMPLEMENTATION
#include "../../third_party/music/miniaudio.h"
#undef STB_VORBIS_HEADER_ONLY
#include "../../third_party/music/stb_vorbis.c"
#include "music_decoder.h"

void* ac_music_open(const char* path) {
    ma_decoder* decoder = calloc(1, sizeof(ma_decoder));
    if (!decoder) return NULL;
    ma_decoder_config config = ma_decoder_config_init(ma_format_s16, 2, 44100);
#ifdef _WIN32
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    wchar_t* wide = count > 0 ? calloc(count, sizeof(wchar_t)) : NULL;
    ma_result result = MA_INVALID_ARGS;
    if (wide && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, count))
        result = ma_decoder_init_file_w(wide, &config, decoder);
    free(wide);
#else
    ma_result result = ma_decoder_init_file(path, &config, decoder);
#endif
    if (result != MA_SUCCESS) {
        free(decoder);
        return NULL;
    }
    return decoder;
}

void ac_music_close(void* data) {
    if (data) ma_decoder_uninit(data);
    free(data);
}

unsigned ac_music_read(void* data, int16_t* dst, unsigned frames) {
    ma_uint64 got = 0;
    if (data) ma_decoder_read_pcm_frames(data, dst, frames, &got);
    return (unsigned)got;
}

int ac_music_seek(void* data, uint64_t frame) {
    return data && ma_decoder_seek_to_pcm_frame(data, frame) == MA_SUCCESS;
}
