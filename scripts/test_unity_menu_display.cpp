// Standalone C++17 test of the Unity menu sidecar and mode acknowledgements.
// No game files, display server or controller input required.
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#ifdef _WIN32
#include <windows.h>
#endif
#include "../psxrecomp/runtime/include/psx_menu_host.h"
#include "../psxrecomp/runtime/include/ac_menu_options.hpp"

// Only the camera-independent menu channel and viewport callback are used.
static bool ac_io = true;
struct Channel { unsigned presentation = 0; };
static Channel* ac_window = nullptr;
extern "C" void ac_menu_viewport(int* w, int* h) {
    *w = 1111;
    *h = 627;
}
#include "../unity/Bridge/menu-display.inc"

int main() {
    namespace fs = std::filesystem;
    const auto name = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    auto root = fs::temp_directory_path() / ("ac-menu-" + name);
    if (!fs::create_directory(root)) return 1;
    auto token = (root / "return").string();
#ifdef _WIN32
    if (_putenv_s("AC1_RETURN_FILE", token.c_str())) return 1;
#else
    if (setenv("AC1_RETURN_FILE", token.c_str(), 1)) return 1;
#endif
    auto sidecar = token + ".video";
    auto label = [](int mode, int width = 0, int height = 0) {
        int w = 0, h = 0;
        assert(ac_menu_display(&w, &h) == mode);
        assert(w == width && h == height);
        assert(ac_menu_display(nullptr, nullptr) == mode);
    };

    label(-1); // Older player with no viewport.
    Channel channel;
    ac_window = &channel;
    label(-1);
    channel.presentation = 1;
    label(0, 1111, 627);
    channel.presentation = 2; // Shortcut to borderless, saved preset still windowed.
    unity_display_change(PSX_MENU_SESSION_WINDOW_SCALE, 5);
    label(1);
    unity_display_change(AcMenu::Aspect, 2);
    label(1);
    ac_menu_fullscreen(0);
    label(-1); // Wait for the explicit mode edit.
    channel.presentation = (2u << 2) | 2;
    label(-1);
    unity_display_change(PSX_MENU_SESSION_WINDOW_SCALE, 4);
    channel.presentation = (3u << 2) | 1;
    label(0); // Mode confirmed, dimensions still pending.
    channel.presentation = (4u << 2) | 1;
    label(0, 1111, 627);
    channel.presentation = (4u << 2) | 3;
    label(2);
    unity_display_change(AcMenu::Lock30, 1);
    label(2);
    {
        std::ifstream file(sidecar);
        std::string line;
        for (auto expected : {"width=1280", "aspect=2", "cap=1", "mouse=-1",
                              "mode=0", "revision=4", "mode_revision=3"}) {
            assert(std::getline(file, line) && line == expected);
        }
        assert(!std::getline(file, line));
    }
    assert(!fs::exists(sidecar + ".tmp"));
    fs::remove(sidecar);
    fs::remove(root);
    std::puts("Window/Output, shortcut mode and explicit mode acknowledgements passed");
}
