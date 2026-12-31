#pragma once
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif
/* Only committed host-side plugins contribute media. Begin/finish run once
 * around their activation callbacks. Per-frame rendering never scans mods. */
void ac_media_begin(const char* disc, const char* capture_directory);
void ac_media_capture(int enabled);
void ac_media_finish(void);
/* Return 1 for MP4, 2 for WebM or 0 to keep the stock video. */
int ac_media_movie(int lba, char* path, size_t capacity);
#ifdef __cplusplus
}
#endif
