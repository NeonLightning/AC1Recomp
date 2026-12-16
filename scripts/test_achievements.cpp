// Offline integration test. No account, network or game data required.
// Optionally pass a local CUE to compare the runtime and upstream disc readers.
#include "atomic_file_write.h"
#include "host_osd.h"
#include "savestate.h"
#include "../launcher/ra/runtime.inc"
#include <cassert>
#include <iostream>
static uint8_t memory[8 * 1024 * 1024];
uint8_t* g_psx_ram = memory;
static uint8_t scratch[1024];
uint8_t* memory_get_scratchpad_ptr() { return scratch; }
static bool unlocked, submitted;
void host_osd_push(const char* msg, int) {
    std::cout << msg << '\n';
    if (strstr(msg, "Unlocked: Test")) unlocked = true;
}
int savestate_slot_path(int, char* out, size_t cap) {
    return snprintf(out, cap, "fixture.pst") > 0;
}

static void server(const rc_api_request_t* req, rc_client_server_callback_t cb, void* data, rc_client_t*) {
    std::string args(req->post_data);
    const char* json = R"({"Success":true})";
    if (args.find("r=login") == 0)
        json = R"({"Success":true,"User":"Fixture","Token":"dummy","Score":0,"SoftcoreScore":0,"Messages":0})";
    else if (args.find("r=achievementsets") == 0)
        json = R"({"Success":true,"GameId":1,"Title":"Fixture","ConsoleId":12,"ImageIconUrl":"https://example.org/icon.png","RichPresenceGameId":1,"RichPresencePatch":"","Sets":[{"AchievementSetId":1,"GameId":1,"Title":null,"Type":"core","ImageIconUrl":"https://example.org/icon.png","Achievements":[{"ID":22,"Title":"Test","Description":"Test","Flags":3,"Points":1,"MemAddr":"0xH0010=1.2.","Author":"Tester","BadgeName":"00001","Created":1234567800,"Modified":1234567800}],"Leaderboards":[]}]})";
    else if (args.find("r=awardachievement") == 0) {
        assert(args.find("&h=0") != std::string::npos);
        submitted = true;
        json = R"({"Success":true,"AchievementID":22,"Score":0,"SoftcoreScore":1})";
    } else {
        assert(args.find("r=startsession") == 0);
        assert(args.find("&h=0") != std::string::npos);
    }
    rc_api_server_response_t r{json, strlen(json), 200};
    cb(&r, data);
}

int main(int argc, char** argv) {
    using namespace Achievements;
    assert(std::getenv("AC1_ISOLATED_TEST") && !std::filesystem::exists("fixture.pst"));
    rc_client_user_t fake{};
    fake.username = "Fixture";
    fake.token = "dummy";
    assert(account().token.empty());
    assert(remember(fake));
    assert(account().username == "Fixture" && account().token == "dummy");
    assert(forget() && account().token.empty());
    if (argc > 1) {
        char reference[33]{};
        rc_hash_iterator_t iterator{};
        rc_hash_initialize_iterator(&iterator, argv[1], nullptr, 0);
        rc_hash_get_default_cdreader(&iterator.callbacks.cdreader);
        assert(rc_hash_generate(reference, RC_CONSOLE_PLAYSTATION, &iterator));
        rc_hash_destroy_iterator(&iterator);
        assert(disc_hash(argv[1]) == reference);
        std::cout << "Disc hashes match\n";
    }
    auto* c = create(read_ram);
    assert(c && !rc_client_get_hardcore_enabled(c));
    shutdown();
    uint8_t out[4];
    assert(read_ram(0x1ffffc, out, 4, nullptr) == 4);
    assert(!read_ram(0x1ffffd, out, 4, nullptr));
    memory[0x200000] = 42;
    scratch[0] = 7;
    assert(read_ram(0x200000, out, 1, nullptr) == 1 && out[0] == 7);
    assert(!read_ram(0x200400, out, 1, nullptr));
    assert(!read_ram(0xffffffff, out, 1, nullptr));
    game = rc_client_create(read_ram, server);
    rc_client_set_hardcore_enabled(game, 0);
    rc_client_set_allow_background_memory_reads(game, 0);
    rc_client_set_event_handler(game, event);
    hash = "0123456789abcdef0123456789abcdef";
    rc_client_begin_login_with_token(game, "Fixture", "dummy", authenticated, nullptr);
    tick();
    assert(ready);
    tick();
    // Save one hit on the synthetic two-hit condition. Without restoring
    // progress the single hit after load cannot unlock it.
    memory[16] = 1;
    tick();
    assert(!unlocked);
    memory[16] = 0;
    tick();
    std::ofstream("fixture.pst") << "dummy";
    slot_progress(false, 1);
    assert(std::filesystem::file_size("fixture.pst.ra") > 32);
    rc_client_reset(game);
    slot_progress(true, 1);
    tick();
    memory[16] = 1;
    tick();
    assert(unlocked && submitted);
    rc_client_destroy(game);
}
