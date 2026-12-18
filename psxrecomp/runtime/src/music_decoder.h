#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
void* ac_music_open(const char* path);
void ac_music_close(void* data);
unsigned ac_music_read(void* data, int16_t* dst, unsigned frames);
int ac_music_seek(void* data, uint64_t frame);
#ifdef __cplusplus
}
#endif
