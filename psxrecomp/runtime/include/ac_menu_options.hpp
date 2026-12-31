#pragma once

// AC-specific session settings live outside the shared PSX menu ID range.
namespace AcMenu {
enum Id {
    First = 100, Deadzone = First, Proportional, LowLatency, Speed, Toggle,
    Mipmap, Anisotropy, MovieFilter, Movies,
    Soundtrack, MusicVolume, Loop, Seamless, Normalize, Finish, Fade, Live, Shuffle, Originals,
    Aspect, Dynamic, Floor, SpuHQ, Rewind, Depth, Interval, EnableCheats, Credits, Armor, Energy, Ammo, Parts, Plus, TimeLimit, Weak, Lock30, MouseAimSensitivity, DynamicFrameSkip, End
};
inline constexpr bool cheat(int id) { return id >= Credits && id <= Weak; }
inline constexpr unsigned bit(int id) { return 1u << (id - Credits); }
inline constexpr int minimum(int id) {
    return id == MouseAimSensitivity ? 25 : id == Speed ? 2 : id == Anisotropy ? 1 : 0;
}
inline constexpr int maximum(int id) {
    switch (id) {
    case Deadzone: return 50;
    case Speed: case Anisotropy: return 16;
    case Aspect: return 2;
    case Floor: return 13;
    case Interval: return 4;
    case Depth: case MovieFilter: return 3;
    case MusicVolume: return 100;
    case Fade: return 5000;
    case MouseAimSensitivity: return 200;
    default: return 1;
    }
}
}
