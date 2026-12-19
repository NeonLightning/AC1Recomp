// Standalone SDL3 test with a local FFmpeg executable. No game files needed.
#include <SDL3/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../psxrecomp/runtime/include/gpu_fmv_hd.h"
#define PSX_SDL3 1
#include "../psxrecomp/runtime/src/ac_movies.h"

static int movies_enabled = 1;
int ac_menu_movies_enabled(void) { return movies_enabled; }

int main(int argc, char **argv) {
    assert(SDL_Init(0));
    FmvHdImage image;
    FmvHdTimeline t={.stream_lba=157932};
    assert(getenv("AC1_VIDEO_DIR"));
    movies_enabled = 0;
    assert(!ac_movie_lookup(t,&image));
    movies_enabled = 1;
    for (int i=0;i<3000 && !ac_movie_lookup(t,&image);++i) SDL_Delay(2);
    assert(ac_movie_lookup(t,&image) && image.w>0 && image.h>0);
    uint64_t first=image.serial;
    assert(ac_movie_lookup(t,&image) && image.serial==first);
    // The fixture alternates light and dark on every source frame.
    // Sample exactly one second of guest time, independent of host speed.
    if (argc == 2) {
        const int source_fps = atoi(argv[1]);
        for (int frame = 0; frame < 60; ++frame) {
            t.cycle = frame * (33868800 / 60);
            for (int i = 0; i < 2000 && image.serial < first + frame; ++i) {
                SDL_Delay(1);
                assert(ac_movie_lookup(t, &image));
            }
            assert(image.serial == first + frame);
            assert((image.rgba[0] > 128) == ((frame * source_fps / 60) & 1));
            // Repeated presents while paused must not consume a frame.
            assert(ac_movie_lookup(t, &image) && image.serial == first + frame);
        }
        t.cycle = 33868800;
        for (int i = 0; i < 2000 && ac_movie_lookup(t, &image); ++i) SDL_Delay(1);
        assert(!ac_movie_lookup(t, &image));
    }
    ++t.epoch;
    ac_movie_lookup(t,&image);
    assert(ac_movie.epoch==1 && ac_movie.origin==t.cycle);
    t.stream_lba=158787; // Live Undub, only the original filename exists.
    for (int i=0; i<3000 && !ac_movie_lookup(t,&image); ++i) SDL_Delay(2);
    assert(ac_movie_lookup(t,&image) && strstr(ac_movie.path,"157932."));
    t.stream_lba=900;
    assert(!ac_movie_lookup(t,&image));
    assert(!ac_movie.worker);
    ac_movie_stop();
    ac_movie_stop();
    SDL_Quit();
}
