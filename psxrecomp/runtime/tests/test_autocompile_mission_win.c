/* Windows mapped-request smoke test. The test binary acts as the packaged
 * interpreter, so the test needs no Python, game, compiler, or network.
 * Build with src/autocompile.c src/host_span_ring.c -Iinclude
 * -DPSX_OVERLAY_FLAVOR=2. Run in a private writable working directory. */
#ifndef _WIN32
int main(void) { return 77; }
#else
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "autocompile.h"
#include "overlay_loader.h"

#ifndef PSX_OVERLAY_FLAVOR
#define PSX_OVERLAY_FLAVOR 0
#endif

static unsigned rescans;
OverlayPreparedImage *overlay_loader_prepare_published(const char *path) { (void)path; return NULL; }
int overlay_loader_commit_published(OverlayPreparedImage *image) { (void)image; return 0; }
void overlay_loader_discard_prepared(OverlayPreparedImage *image) { (void)image; }
void overlay_loader_rescan(void) { ++rescans; }

#define SCRIPT "C:\\pack %AC_TEST_CACHE% & space\\helper.py"
#define PROJECT "C:\\private folder\\"
#define RUNTIME "C:\\runtime \xe9\x9b\xaa"
static char self[4096];
static int request(unsigned disc, unsigned n, int combat) {
    return autocompile_request_mission(self, SCRIPT, PROJECT, RUNTIME, n, combat, disc);
}
static int same_env(const char *name, const char *expected) {
    const char *value = getenv(name);
    return value && !strcmp(value, expected);
}

static int fake_helper(int argc, char **argv) {
    const char *cache = getenv("AC_TEST_CACHE");
    char temp[512], flavor[16];
    if (argc != 19 || !cache) return 2;
    snprintf(temp, sizeof temp, "%s\\tmp", cache);
    snprintf(flavor, sizeof flavor, "%d", (int)PSX_OVERLAY_FLAVOR);
    if (!same_env("PSX_OVERLAY_CACHE_DIR", cache) || !same_env("TEMP", temp) ||
        !same_env("TMP", temp) || !same_env("PSX_OVERLAY_CAPTURES", "unused.json") ||
        !same_env("PSX_OVERLAY_ARCH_ABI", PSX_OVERLAY_ARCH_ABI) ||
        !same_env("PSX_OVERLAY_FLAVOR", flavor)) return 3;
    const char *want[] = {NULL, "-I", "-B", "-u", "-X", "utf8", SCRIPT, "--project-root",
                          PROJECT, "--runtime-dir", NULL, "--game", NULL, "--scope", "mapped",
                          "--mode", NULL, "--mission", NULL};
    for (int i=1; i<argc; ++i) if (want[i] && strcmp(argv[i], want[i])) return 4;
    /* A legacy narrow CRT may substitute '?' in argv. Check the wide command. */
    if (!wcsstr(GetCommandLineW(), L"\"C:\\runtime \x96ea\"")) return 5;
    const char *game = argv[12], *mode = argv[16], *number = argv[18];
    if (!strcmp(game, "armored-core")) {
        if (strcmp(mode, "combat") || (strcmp(number, "1") && strcmp(number, "0"))) return 6;
    } else if (!strcmp(game, "project-phantasma")) {
        if (strcmp(mode, "combat") || strcmp(number, "33")) return 7;
    } else if (!strcmp(game, "master-of-arena")) {
        if (!strcmp(mode, "combat") && !strcmp(number, "21")) {
            puts("  compile: mapped mission");
            fflush(stdout);
            Sleep(45000);
            return 8;
        }
        if (strcmp(mode, "load") || (strcmp(number, "19") && strcmp(number, "32"))) return 9;
    } else return 10;
    puts("PSX_SHARD_RESULT ok=7 failed=0 skipped=1");
    return 0;
}

static int finish(unsigned expected, unsigned previous) {
    char status[4096], marker[64];
    ULONGLONG start = GetTickCount64();
    while (autocompile_busy() && GetTickCount64()-start < 10000) {
        autocompile_poll_main();
        Sleep(5);
    }
    snprintf(marker, sizeof marker, "\"shard_ok\":%u,", expected);
    if (autocompile_busy() || rescans != previous+1 ||
        autocompile_status_json(status, sizeof status) <= 0) return 0;
    if (strstr(status, marker) && strstr(status, "\"last_exit\":0,")) return 1;
    fprintf(stderr, "%s\n", status);
    return 0;
}

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d  %s\n", __LINE__, #x); goto cleanup; } } while (0)
int main(int argc, char **argv) {
    if (argc > 1) return fake_helper(argc, argv);
    WCHAR exe[1024];
    char cwd[MAX_PATH], cache[512], scratch[520];
    int result = 1, created = 0;
    const DWORD pathlen = GetModuleFileNameW(NULL, exe, 1024);
    const DWORD cwdlen = GetCurrentDirectoryA(sizeof cwd, cwd);
    CHECK(pathlen && pathlen < 1024 && cwdlen && cwdlen < sizeof cwd);
    CHECK(WideCharToMultiByte(CP_UTF8, 0, exe, -1, self, sizeof self, NULL, NULL));
    snprintf(cache, sizeof cache, "%s\\mapped test %lu", cwd, (unsigned long)GetCurrentProcessId());
    snprintf(scratch, sizeof scratch, "%s\\tmp", cache);
    CHECK(CreateDirectoryA(cache, NULL));
    created = 1;
    CHECK(SetEnvironmentVariableA("AC_TEST_CACHE", cache));
    CHECK(SetEnvironmentVariableA("PSX_OVERLAY_ARCH_ABI", "wrong-arch"));
    CHECK(SetEnvironmentVariableA("PSX_OVERLAY_FLAVOR", "99"));
    CHECK(!request(10,1,1));
    autocompile_set_cache_paths(cache, "unused.json");
    autocompile_configure("cmd.exe /D /C echo PSX_SHARD_RESULT ok=0 failed=0 skipped=1", cwd);
    CHECK(autocompile_session_set_interpreted(1));
    CHECK(!request(10,1,1) && !autocompile_request());
    CHECK(autocompile_session_set_interpreted(0));
    CHECK(!request(9,0,1) && !request(10,16,1) && !request(11,1,1));
    CHECK(!request(12,18,1) && !request(12,34,1) && !request(13,33,1) && !request(14,19,1));
    const unsigned good[][3] = {{10,1,1}, {11,0,1}, {12,33,1}, {13,19,0}, {14,32,0}};
    for (unsigned i=0; i<sizeof good / sizeof *good; ++i) {
        unsigned before = rescans;
        CHECK(request(good[i][0], good[i][1], good[i][2]));
        CHECK(!autocompile_request() && !request(10,1,1));
        CHECK(!autocompile_session_set_interpreted(1));
        CHECK(finish(7, before));
    }
    unsigned before = rescans;
    CHECK(autocompile_request());
    CHECK(!autocompile_cancel_mission());
    CHECK(finish(0, before));
    before = rescans;
    CHECK(request(14,21,1));
    ULONGLONG start = GetTickCount64();
    while (!autocompile_work_running() && autocompile_running() && GetTickCount64()-start < 10000)
        Sleep(5);
    CHECK(autocompile_work_running());
    CHECK(autocompile_cancel_mission());
    CHECK(!autocompile_busy() && !autocompile_cancel_mission());
    autocompile_poll_main();
    CHECK(rescans == before+1);
    CHECK(autocompile_session_set_interpreted(1));
    CHECK(autocompile_session_set_interpreted(0));
    result = 0;
cleanup:
    autocompile_shutdown();
    if (created) {
        RemoveDirectoryA(scratch);
        if (!RemoveDirectoryA(cache)) result = 1;
    }
    if (!result) puts("Windows mapped requests, native paths and cancellation passed");
    return result;
}
#endif
