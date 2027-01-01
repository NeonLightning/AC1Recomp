#pragma once

#include <SDL3/SDL.h>
#include <fstream>
#include <string>

// Device keys include the SDL path. Both selectors and the game must
// enumerate the same driver, particularly for Xbox pads on Windows.
inline void link_pad_drivers() {
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_RAWINPUT, "0");
    SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_ENHANCED_REPORTS, "1", SDL_HINT_OVERRIDE);
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_XBOX, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_STEAM, "1");
}

// SDL instance IDs only have meaning inside one process. On Linux the input
// device usually exposes the original product name and a unique Bluetooth ID
// even when SDL normalizes several models to the same Xbox controller.
struct LinkPad {
    std::string name;
    std::string key;
    std::string path_key;
};

inline LinkPad link_pad_info(SDL_JoystickID id, int ordinal) {
    const char* raw = SDL_GetGamepadPathForID(id);
    std::string path = raw ? raw : "";
    std::string name, unique;
    if (path.rfind("/dev/input/event", 0) == 0 && path.find('/', 11) == std::string::npos) {
        const std::string base = "/sys/class/input/" + path.substr(11) + "/device/";
        std::getline(std::ifstream(base + "name"), name);
        std::getline(std::ifstream(base + "uniq"), unique);
    }
    const char* fallback = SDL_GetGamepadNameForID(id);
    if (name.empty()) name = fallback ? fallback : "Controller";
    // Keep hardware addresses out of preferences, command lines and logs.
    auto token = [](const std::string& text) {
        Uint64 hash = 14695981039346656037ULL;
        for (unsigned char c : text) hash = (hash ^ c) * 1099511628211ULL;
        return std::to_string(hash);
    };
    std::string by_path = path.empty() ? "index-" + std::to_string(ordinal)
                                       : "path-" + token(path);
    return {name, unique.empty() ? by_path : "pad-" + token(name + "/" + unique), by_path};
}
