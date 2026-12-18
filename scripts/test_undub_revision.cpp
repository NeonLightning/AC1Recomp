// Arguments are original US disc, rerelease and prepatched Undub.
#include "../psxrecomp/runtime/src/undub.hpp"
#include <cstdio>
int main(int argc, char** argv) {
    using Rev = GameDisc::Revision;
    if (argc != 4) return 2;
    const Rev expected[] = {Rev::Unknown, Rev::Original, Rev::Rerelease, Rev::Patched};
    for (int i = 0; i < argc; ++i) {
        if (GameDisc::identifyAC(i ? argv[i] : "") != expected[i]) return 1;
        std::printf("Verified revision %d\n", i);
    }
}
