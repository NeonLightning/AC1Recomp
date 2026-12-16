#pragma once

#include <SDL3/SDL.h>
#include <fstream>
#include <string>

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
