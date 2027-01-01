// Probe the same argument parser used by the setup host and generated player.
// scripts/test_title_start.py supplies isolated directories and environments.
#include "../launcher/title_start.hpp"
#include <cstdio>
#include <string>

int main(int argc, char** argv) {
    if (argc == 3 && std::string(argv[1]) == "--profile") {
        std::puts(AcTitle::profile_dir(argv[2]).string().c_str());
        return 0;
    }
    if (argc == 3 && std::string(argv[1]) == "--cache-mode") {
        const auto& mode = AcTitle::cache_modes[AcTitle::cache_mode(argv[2])];
        std::puts(mode.value);
        std::puts(mode.label);
        return 0;
    }
    if (argc == 5 && std::string(argv[1]) == "--check-setup") {
        AcTitle::Launch launch;
        launch.disc = argv[2];
        std::puts(launch.matches_setup_disc(argv[3], argv[4]) ? "start" : "manual");
        return 0;
    }
    if (argc < 6) return 2;
    AcTitle::Launch launch;
    const std::string config = argv[1];
    if (!launch.parse(argc - 5, argv + 5, config, std::string(argv[3]) == "skip")) {
        std::puts("native");
        return 0;
    }
    std::puts("hub");
    // The UI may keep the incoming cue or pick another disc before launch.
    const std::string selected = std::string(argv[2]) == "from-args" ? launch.disc : argv[2];
    for (const auto& arg : launch.child(std::string(argv[4]) == "tools", config, selected))
        std::puts(arg.c_str());
}
