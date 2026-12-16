// Link only the RetroAchievements component into each game. There is no
// RecompLauncher IPC. Keep the shared account in the existing OS token store.
#include "recomp/rl_ra.c"

static rl_ach_read_fn game_reader;
const char* rl__console(void) { return "ps1"; }
rl_ach_read_fn rl__read_fn(void) { return game_reader; }
void* rl__read_ud(void) { return NULL; }

rc_client_t* ac1_ra_start(rl_ach_read_fn read, const char* user, const char* token) {
    game_reader = read;
    if (!rl_ra_enable("AC1Recomp", AC1_VERSION)) return NULL;
    rc_client_set_allow_background_memory_reads(R.client, 0);
    snprintf(R.saved_user, sizeof R.saved_user, "%s", user);
    snprintf(R.saved_token, sizeof R.saved_token, "%s", token);
    login_with_saved();
    return R.client;
}
