// Standalone SDL3 test with a local FFmpeg executable. No game files needed.
#include <SDL3/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../psxrecomp/runtime/include/gpu_fmv_hd.h"
#define PSX_SDL3 1
#define AC1_MEDIA_MODS 1
extern void register_test_movie(const char* root);
#include "../psxrecomp/runtime/src/ac_movies.h"

static int movies_enabled = 1;
static int requested_fps = 60;
int ac_movie_output_fps(void) { return requested_fps; }
int ac_menu_movies_enabled(void) { return movies_enabled; }

int main(int argc, char **argv) {
    const int output_fps = argc == 3 ? atoi(argv[2]) : 60;
    requested_fps = output_fps;
    assert(output_fps == 30 || output_fps == 60);
    assert(SDL_Init(0));
    FmvHdImage image;
    FmvHdTimeline t={.stream_lba=157932};
    assert(getenv("AC1_TEST_MOVIE_MOD"));
    register_test_movie(getenv("AC1_TEST_MOVIE_MOD"));
    movies_enabled = 0;
    assert(!ac_movie_lookup(t,&image));
    movies_enabled = 1;
    for (int i=0;i<3000 && !ac_movie_lookup(t,&image);++i) SDL_Delay(2);
    assert(ac_movie_lookup(t,&image) && image.w>0 && image.h>0);
    uint64_t first=image.serial;
    assert(ac_movie_lookup(t,&image) && image.serial==first);
    // The fixture alternates light and dark at the expected output cadence.
    // Sample exactly one second of guest time, independent of host speed.
    if (argc >= 2) {
        const int source_fps = atoi(argv[1]);
        for (int frame = 0; frame < output_fps; ++frame) {
            // Display changes must not reinterpret frames queued by FFmpeg.
            if (frame == output_fps / 2) requested_fps = output_fps == 30 ? 60 : 30;
            t.cycle = frame * (33868800 / output_fps);
            for (int i = 0; i < 2000 && image.serial < first + frame; ++i) {
                SDL_Delay(1);
                assert(ac_movie_lookup(t, &image));
            }
            assert(image.serial == first + frame);
            // For 60 -> 30 the fixture changes every pair of source frames.
            int source_frame = ((2 * frame + 1) * source_fps - 1) / (2 * output_fps);
            if (source_fps == 60 && output_fps == 30) source_frame /= 2;
            assert((image.rgba[0] > 128) == (source_frame & 1));
            // Repeated presents while paused must not consume a frame.
            assert(ac_movie_lookup(t, &image) && image.serial == first + frame);
        }
        t.cycle = 33868800;
        for (int i = 0; i < 2000 && ac_movie_lookup(t, &image); ++i) SDL_Delay(1);
        assert(!ac_movie_lookup(t, &image));
    }
    ++t.epoch;
    ac_movie_lookup(t,&image);
    assert(ac_movie.epoch==1 && ac_movie.origin==t.cycle && ac_movie.fps==requested_fps);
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
