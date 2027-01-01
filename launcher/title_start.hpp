#pragma once
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace AcTitle {
// Keep these in launcher.ini order. The native builder treats an unknown
// override as Quick and defaults to Combat focused when no override is set.
struct CacheMode { const char* value; const char* label; };
inline constexpr CacheMode cache_modes[] = {
    {"quick", "Quick setup"}, {"full", "Full setup"},
    {"load", "Build on load"}, {"combat", "Combat focused"}
};

inline int cache_mode(const std::string& value) {
    for (int i = 0; i < 4; ++i)
        if (value == cache_modes[i].value) return i;
    return 0;
}

// Play can activate the profile already staged by the launcher. Never take
// a filesystem path from the environment or redirect a developer build.
inline std::filesystem::path profile_dir(const std::filesystem::path& bin) {
    const char* active = std::getenv("AC1_ACTIVE_PROFILE");
    if (!active || active[0] != '1' || active[1] || bin.filename() != "build-release")
        return bin;
    const auto runtime = bin.parent_path();
    std::error_code ec;
    if (runtime.filename() == "runtime" &&
        std::filesystem::is_regular_file(runtime / "setup-files.json", ec)) return runtime;
    return bin;
}

// Parse only interactive options we can round-trip. Other invocations belong
// to the native runtime, which receives its original argv without modification.
struct Launch {
    std::vector<std::string> overrides;
    std::string disc;
    bool explicit_launcher = false;

    bool parse(int argc, char* const argv[], const std::filesystem::path& game_config,
               bool skip_launcher = false) {
        namespace fs = std::filesystem;
        *this = {};
        for (const char* key : {"AC1_DISC_TOOLS", "PSX_SIO1_FD", "PSX_SIO1_PORT",
                                "PSX_HEADLESS", "PSX_HIDDEN_WINDOW", "AC1_NATIVE",
                                "AC1_UNITY_RENDER_CHILD", "AC1_UNITY_TRANSPORT",
                                "RECOMPLAUNCHER_DATA", "PSX_NETPLAY"})
            if (std::getenv(key)) return false;
        const char* no_forward = std::getenv("PSXRECOMP_NO_FORWARD");
        if (no_forward && *no_forward && *no_forward != '0') return false;
        bool skip = skip_launcher || std::getenv("PSX_NO_LAUNCHER");
        std::error_code ec;
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--launcher") {
                explicit_launcher = true;
            } else if (arg == "--no-launcher") {
                skip = true;
            } else if (arg == "--game-mode" || arg == "--no-game-mode") {
                overrides.push_back(arg);
            } else {
                if (++i == argc || !*argv[i]) return false;
                std::string value = argv[i];
                if (value.rfind("--", 0) == 0) return false;
                if (arg == "--game") {
                    if (!fs::equivalent(value, game_config, ec)) return false;
                    continue;
                }
                if (arg == "--disc" || arg == "--memcard-dir" || arg == "--bios") {
                    // The packaged child starts in runtime/, independent of caller cwd.
                    const auto path = fs::absolute(value, ec);
                    if (ec) return false;
                    value = path.string();
                    if (arg == "--disc") {
                        disc = value;
                        continue;
                    }
                } else if (arg != "--renderer" && arg != "--window-title" && arg != "--debug-port") {
                    return false;
                }
                overrides.push_back(arg);
                overrides.push_back(value);
            }
        }
        return explicit_launcher || !skip;
    }

    // Never generate from a cached substitute when --disc was rejected.
    bool matches_setup_disc(const char* initial, const char* selected) const {
        if (disc.empty() || !initial || !*initial || !selected || !*selected) return false;
        std::error_code ec;
        return std::filesystem::equivalent(disc, initial, ec) && !ec &&
               std::filesystem::equivalent(initial, selected, ec) && !ec;
    }

    std::string option(const std::string& name) const {
        for (size_t i = overrides.size(); i > 1; --i)
            if (overrides[i - 2] == name) return overrides[i - 1];
        return {};
    }

    std::vector<std::string> child(bool tools, const std::string& game_config,
                                   const std::string& selected_disc) const {
        std::vector<std::string> args{tools ? "--launcher" : "--no-launcher", "--game", game_config};
        if (!selected_disc.empty()) {
            args.push_back("--disc");
            args.push_back(selected_disc);
        }
        args.insert(args.end(), overrides.begin(), overrides.end());
        return args;
    }
};
} // namespace AcTitle
