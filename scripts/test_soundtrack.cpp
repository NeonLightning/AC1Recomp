// Run with a scratch folder containing BGM00_00.{wav,mp3,flac,ogg},
// each a 0.2s tone, and a malformed broken.mp3. No game files required.
#include "../psxrecomp/runtime/src/music.hpp"
#include <cassert>
using namespace Music;
using Block = std::array<int16_t,4704>;

int main(int argc, char** argv) {
    assert(argc == 2);
    auto root = fs::absolute(fs::u8path(argv[1]));
    auto ini = root/"test-music.ini";
    Settings config;
    config.enabled = true;
    config.folder = root.u8string();
    auto init = [&](Player& player,int game) {
        auto id = std::to_string(game);
        std::ofstream out(ini);
        config.save(out,"music."+id+".");
        out.close();
        assert(out);
        auto env = id + "|" + ini.u8string();
#ifdef _WIN32
        _putenv_s("AC1_MUSIC",env.c_str());
#else
        setenv("AC1_MUSIC",env.c_str(),1);
#endif
        player.init();
    };
    Block original, silence{};
    original.fill(111);
    for (auto ext : {"mp3","flac","ogg","wav"}) {
        Player player;
        config.choice[0] = std::string("BGM00_00.")+ext;
        init(player,0);
        Block first{}, second{};
        for (int i=0; i<12; ++i) {
            Block audio = original;
            player.mix(124+i*8,0,false,audio.data(),2352);
            assert(audio != original && audio != silence);
            if (i==0) first=audio;
            if (i==1) second=audio;
        }
        // This position is several loops into a resampled 48 kHz file.
        // Compare the next decoded block, not just the recorded frame number.
        const auto state = root / "test-soundtrack.pst";
        std::ofstream(state) << "private test";
        player.state(state.u8string().c_str(), true);
        Block continued = original, resumed = original;
        player.mix(124+12*8,0,false,continued.data(),2352);
        Player fromFile;
        init(fromFile,0);
        fromFile.state(state.u8string().c_str(), false);
        fromFile.mix(124+12*8,0,false,resumed.data(),2352);
        assert(continued == resumed && continued != original && continued != silence);
        Block audio = original;
        player.mix(124,0,true,audio.data(),2352);
        assert(audio == first);
        player.mix(124,0,false,audio.data(),2352);
        assert(audio == second);
        Player restored;
        init(restored,0);
        restored.mix(132,0,false,audio.data(),2352);
        assert(audio == second);
        std::printf("%s loop, repeat, seek and sample-exact resume passed\n",ext);
    }
    config.loop=false;
    config.choice[1]="broken.mp3";
    config.choice[2]="missing.wav";
    config.choice[3]="-";
    Player player;
    init(player,0);
    Block audio = original;
    player.mix(124+8*10,0,false,audio.data(),2352);
    assert(audio==silence);
    audio=original;
    for (unsigned i=1;i<=3;++i) player.mix(124+i,i,false,audio.data(),2352);
    assert(audio==original);
    config.choice.fill("");
    config.volume=0;
    Player muted;
    init(muted,0);
    muted.mix(124,0,false,audio.data(),2352);
    assert(audio==silence);
    audio=original;
    muted.mix(43756,0,false,audio.data(),2352);
    assert(audio==original);
    config.enabled=false;
    Player disabled;
    init(disabled,0);
    disabled.mix(124,0,false,audio.data(),2352);
    assert(audio==original);
    config.enabled=true;
    config.volume=100;
    config.shuffle=true;
    Player shuffled;
    init(shuffled,1);
    int replaced=0;
    for (unsigned i=0;i<5;++i) {
        audio=original;
        shuffled.mix(128+i,i,false,audio.data(),2352);
        if (audio!=original) ++replaced;
    }
    assert(replaced==4);
    std::puts("volume, disabled mode and shuffle passed");
    config.choice.fill("BGM00_00.wav");
    for (int g=0;g<3;++g) {
        Player all;
        init(all,g);
        for (int i=0;i<nest(g);++i) {
            audio=original;
            all.mix(banks[g][i/8].start+i%8,i%8,false,audio.data(),2352);
            assert(audio!=original && audio!=silence);
        }
        audio=original;
        assert(all.menu(audio.data(), 2352));
        assert(audio!=original && audio!=silence);
        audio=original;
        all.mix(120000,0,false,audio.data(),2352);
        assert(audio==original);
    }
    std::puts("fallback, stop and all music slots passed");
}
