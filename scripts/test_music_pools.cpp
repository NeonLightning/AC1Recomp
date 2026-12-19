// Standalone regression test. Pass a fresh, empty temporary directory.
#include "../psxrecomp/runtime/src/music.hpp"
#include <cassert>
#include <thread>
using namespace Music;
using Block = std::array<int16_t, 4704>;

static void tone(const fs::path &path, int16_t value) {
    constexpr uint32_t bytes = 6 * 2352 * 4;
    std::ofstream f(path, std::ios::binary);
    auto put = [&](unsigned v, int n) {
        while (n--) {
            f.put(char(v & 255));
            v >>= 8;
        }
    };
    f << "RIFF";
    put(36 + bytes, 4);
    f << "WAVEfmt ";
    put(16, 4);
    put(1, 2);
    put(2, 2);
    put(44100, 4);
    put(44100 * 4, 4);
    put(4, 2);
    put(16, 2);
    f << "data";
    put(bytes, 4);
    for (unsigned i = 0; i < bytes / 2; ++i)
        put(uint16_t(value), 2);
    assert(f);
}

int main(int argc, char **argv) {
    if (argc != 2)
        return 2;
    auto root = fs::absolute(fs::u8path(argv[1]));
    if (!fs::is_empty(root))
        return 2;
    auto ini = root / "launcher.ini", state = root / "slot.pst";
    auto env = "0|" + ini.u8string();
#ifdef _WIN32
    _putenv_s("AC1_MUSIC", env.c_str());
#else
    setenv("AC1_MUSIC", env.c_str(), 1);
#endif
    std::ofstream(state) << "test";
    Settings s;
    s.folder = root.u8string();
    s.enabled = true;
    s.live = false;
    s.seamless = false;
    auto init = [&](Player &p) {
        {
            std::ofstream out(ini);
            s.save(out, "music.0.");
        }
        p.init();
    };
    auto read = [](Player &p, unsigned slot, unsigned sector) {
        Block pcm;
        pcm.fill(17);
        p.mix(124 + slot + sector * 8, slot, false, pcm.data(), 2352);
        return pcm;
    };
    auto restore = [&](Player &p, unsigned slot, unsigned sector) {
        p.state(state.u8string().c_str(), true);
        auto expected = read(p, slot, sector);
        Player restored;
        init(restored);
        restored.state(state.u8string().c_str(), false);
        assert(expected == read(restored, slot, sector));
    };
    tone(root / "BGM00_00.wav", 2000);
    tone(root / "BGM00_01.wav", 8000);
    auto pooldir = root / "BGM00_00";
    fs::create_directory(pooldir);
    tone(pooldir / "one.wav", 10000);
    tone(pooldir / "two.wav", -10000);
    assert(slots(0) == 17 && slots(1) == 17 && slots(2) == 33);
    Player menu;
    Block block{};
    init(menu);
    assert(!menu.menu(block.data(), 128));
    // A session setting overrides only its own field, even on live reload.
    static int sessionVolume = 25;
    Player adjusted;
    adjusted.init([](Settings& options) {
        options.volume = sessionVolume;
        options.live = true;
    });
    assert(adjusted.options().volume == 25);
    sessionVolume = 0;
    adjusted.updateOptions();
    assert(adjusted.options().volume == 0);
    read(adjusted, 0, 0);
    assert(adjusted.options().live && adjusted.options().volume == 0);
    assert(menu.options().volume == s.volume);
    auto nestDir = root / label(nest(0));
    fs::create_directory(nestDir);
    tone(nestDir / "a.wav", 4000);
    tone(nestDir / "b.wav", -4000);
    Player hub;
    init(hub);
    assert(hub.menu(block.data(), 128));
    int opening = block[0];
    assert(std::abs(opening) == 4000);
    hub.state(state.u8string().c_str(), true);
    Player resumed;
    init(resumed);
    resumed.state(state.u8string().c_str(), false);
    assert(resumed.menu(block.data(), 128) && block[0] == opening);
    resumed.leaveMenu();
    assert(resumed.menu(block.data(), 128) && block[0] == -opening);
    assert(read(resumed, 1, 0)[0] == 8000);
    s.choice[nest(0)] = "-";
    Player original;
    init(original);
    assert(!original.menu(block.data(), 128));
    s.choice[nest(0)].clear();
    std::puts("Menu pool, state, original and XA handoff passed");
    // With only one custom song the original must alternate with it,
    // regardless of which choice won the first draw.
    s.originals = true;
    fs::remove(nestDir / "b.wav");
    Player rotation;
    init(rotation);
    bool custom = rotation.menu(block.data(), 2352);
    if (custom) {
        for (int i = 1; i < 6; ++i) assert(rotation.menu(block.data(), 2352));
        assert(!rotation.menu(block.data(), 2352));
    }
    rotation.state(state.u8string().c_str(), true);
    Player resumedOriginal;
    init(resumedOriginal);
    resumedOriginal.state(state.u8string().c_str(), false);
    assert(!resumedOriginal.menu(block.data(), 2352));
    for (int i = 0; i < 2251; ++i) {
        if (resumedOriginal.menu(block.data(), 2352)) {
            assert(i >= 2247 && block.front() == 4000);
            break;
        }
        assert(i < 2250);
    }
    Player xa;
    init(xa);
    unsigned n = 0;
    if (read(xa, 1, n++)[0] == 8000) {
        while (n < 6) assert(read(xa, 1, n++)[0] == 8000);
        assert(read(xa, 1, n++)[0] == 17);
    }
    assert(read(xa, 1, n++)[0] == 17);
    xa.state(state.u8string().c_str(), true);
    Player xaResume;
    init(xaResume);
    xaResume.state(state.u8string().c_str(), false);
    unsigned cycles = banks[0][0].count / 8;
    bool returned = false;
    for (unsigned i = 0; i <= cycles; ++i) {
        auto sector = n++ % cycles;
        block.fill(17);
        xaResume.mix(125 + 8*sector, 1, sector + 1 == cycles, block.data(), 2352);
        if (block.front() != 17) {
            assert(i >= cycles - 2 && block.front() == 8000);
            returned = true;
            break;
        }
    }
    assert(returned);
    s.choice[1] = "BGM00_01.wav";
    Player pinned;
    init(pinned);
    for (int i = 0; i < 20; ++i) assert(read(pinned, 1, i)[0] == 8000);
    s.choice[1].clear();
    s.originals = false;
    std::puts("Original rotation, menu and XA resume, manual priority passed");
    Player poolPlayer;
    init(poolPlayer);
    int first = read(poolPlayer, 0, 0)[0];
    assert(std::abs(first) == 10000);
    for (int i = 1; i < 6; ++i)
        assert(read(poolPlayer, 0, i).back() == first);
    assert(read(poolPlayer, 0, 6)[0] == -first);
    restore(poolPlayer, 0, 7);
    s.choice[0] = "BGM00_00.wav";
    Player manual;
    init(manual);
    assert(read(manual, 0, 0)[0] == 2000);
    s.choice[0] = "-";
    Player disc;
    init(disc);
    assert(read(disc, 0, 0)[0] == 17);
    std::puts("Random rotation, state after a loop and manual overrides passed");
    s.choice[0] = "BGM00_00.wav";
    s.fade = 150;
    Player blend;
    init(blend);
    read(blend, 0, 0);
    auto transition = read(blend, 1, 0);
    assert(transition.front() == 2000 && transition.back() > 2000 && transition.back() < 8000);
    restore(blend, 1, 1);
    s.fade = 0;
    s.finish = true;
    Player finish;
    init(finish);
    assert(read(finish, 0, 0)[0] == 2000);
    for (int i = 0; i < 5; ++i)
        assert(read(finish, 1, i)[0] == 2000);
    assert(read(finish, 1, 5)[0] == 8000);
    s.finish = false;
    s.normalize = true;
    Player norm;
    init(norm);
    assert(read(norm, 0, 0)[0] == 4125);
    assert(read(norm, 1, 0)[0] == 4125);
    std::puts("Crossfade, mid-fade state, finish-song and normalization passed");
    s.choice[0] = "";
    s.normalize = false;
    s.seamless = true;
    Player seamless;
    init(seamless);
    for (int i = 0; i < 5; ++i)
        read(seamless, 0, i);
    auto edge = read(seamless, 0, 5);
    assert(std::abs(edge[0]) == 10000 && edge[0] * edge.back() < 0 && std::abs(edge.back()) > 9800);
    s.live = true;
    Player live;
    init(live);
    assert(read(live, 1, 0)[0] == 8000);
    fs::create_directory(root / "BGM00_01");
    tone(root / "BGM00_01" / "new.wav", 5000);
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    assert(read(live, 1, 1)[0] == 5000);
    std::puts("Seamless overlap and live pool addition passed");
}
