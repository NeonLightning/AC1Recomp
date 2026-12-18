// psx_menu_provider_imgui.cpp -- SDL input and Dear ImGui presentation for
// recomp-ui's psxrecomp menu provider (recomp_ui_psx_menu.h). The model and
// its wiring to the runtime live in psx_menu_provider.cpp.
#if defined(__has_include)
#if __has_include("psx_menu_host.h")
#define RUI_PSX_HAS_MENU_HOST 1
#endif
#endif

#if defined(RUI_PSX_HAS_MENU_HOST)
#include "psx_menu_provider_internal.h"

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#ifdef PSX_HAVE_VULKAN
#include "psx_vk_menu.h"
#include "imgui_impl_vulkan.h"
#endif

#if defined(LNG_SDL3)
#include <SDL3/SDL.h>
#else
#include <SDL.h>
#endif

#include <algorithm>
#include <fstream>
#include <string>
#include <cfloat>
#include <cstdint>

namespace rui_psx {
namespace {

ImGuiContext *g_ctx = nullptr;   // GL thread
bool g_gl_ready = false;
#ifdef PSX_HAVE_VULKAN
bool vk_ready = false;
VkFormat menu_format;
uint32_t menu_images;
void release_vk() {
    if (!vk_ready) return;
    psx_vk_menu_wait();
    ImGui_ImplVulkan_Shutdown();
    vk_ready = false;
}
bool init_vk(const PsxVkMenuFrame& f) {
    if (vk_ready && menu_format == f.format && menu_images == f.images) return true;
    release_vk();
    auto load = [](const char* name, void* data) {
        auto& frame = *static_cast<PsxVkMenuFrame*>(data);
        return frame.load(frame.instance, name);
    };
    auto copy = f;
    if (!ImGui_ImplVulkan_LoadFunctions(VK_API_VERSION_1_1, load, &copy)) return false;
    ImGui_ImplVulkan_InitInfo info{};
    info.ApiVersion = VK_API_VERSION_1_1;
    info.Instance = f.instance;
    info.PhysicalDevice = f.physical;
    info.Device = f.device;
    info.QueueFamily = f.family;
    info.Queue = f.queue;
    info.RenderPass = f.pass;
    info.DescriptorPoolSize = 16;
    info.MinImageCount = 2;
    info.ImageCount = f.images;
    info.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    menu_format = f.format;
    menu_images = f.images;
    vk_ready = ImGui_ImplVulkan_Init(&info);
    return vk_ready;
}
#endif
uint64_t g_last_ns = 0;
unsigned g_pad_held = 0;         // main thread

#if defined(LNG_SDL3)
// The model owns the cursor. SDL only sends edges for digital controls,
// so repeat vertical navigation here while a direction remains held.
struct MenuNav {
    int dpad = 0, stick = 0, right_y = 0;
    int x = 0, y = 0, direction = 0;
    Uint64 repeat_at = 0;

    void update(RecompRuntimeUi* ui) {
        const int next = dpad ? dpad : right_y ? right_y : stick;
        if (direction == next) return;
        direction = next;
        repeat_at = SDL_GetTicks() + 350;
        if (next) recomp_runtime_ui_handle_input(ui, (RecompRuntimeUiInput)next, 1, 0);
    }
    void repeat(RecompRuntimeUi* ui) {
        if (direction != RECOMP_RUNTIME_UI_INPUT_UP && direction != RECOMP_RUNTIME_UI_INPUT_DOWN) return;
        const auto now = SDL_GetTicks();
        if (now < repeat_at) return;
        repeat_at = now + 95;
        recomp_runtime_ui_handle_input(ui, (RecompRuntimeUiInput)direction, 1, 1);
    }
    void axis(RecompRuntimeUi* ui, const SDL_GamepadAxisEvent& event) {
        const int value = event.value;
        auto sign = [](int v, int held) {
            const int threshold = held ? 10000 : 18000;
            return v > threshold ? 1 : v < -threshold ? -1 : 0;
        };
        auto vertical = [](int v) {
            return v < 0 ? RECOMP_RUNTIME_UI_INPUT_UP : v > 0 ? RECOMP_RUNTIME_UI_INPUT_DOWN : 0;
        };
        switch (event.axis) {
        case SDL_GAMEPAD_AXIS_LEFTX: x = sign(value, x); break;
        case SDL_GAMEPAD_AXIS_LEFTY: y = sign(value, y); break;
        case SDL_GAMEPAD_AXIS_RIGHTY: right_y = vertical(sign(value, right_y)); break;
        default: return;
        }
        stick = y ? vertical(y) : x < 0 ? RECOMP_RUNTIME_UI_INPUT_LEFT :
                x > 0 ? RECOMP_RUNTIME_UI_INPUT_RIGHT : 0;
        update(ui);
    }
};
MenuNav nav;

constexpr unsigned kBack = 1u << SDL_GAMEPAD_BUTTON_BACK;
constexpr unsigned kL3 = 1u << SDL_GAMEPAD_BUTTON_LEFT_STICK;
constexpr unsigned kGuide = 1u << SDL_GAMEPAD_BUTTON_GUIDE;
#endif

int key_input(int key) {
    switch (key) {
    case SDLK_UP: return RECOMP_RUNTIME_UI_INPUT_UP;
    case SDLK_DOWN: return RECOMP_RUNTIME_UI_INPUT_DOWN;
    case SDLK_LEFT: return RECOMP_RUNTIME_UI_INPUT_LEFT;
    case SDLK_RIGHT: return RECOMP_RUNTIME_UI_INPUT_RIGHT;
    case SDLK_RETURN: case SDLK_SPACE: case SDLK_KP_ENTER: return RECOMP_RUNTIME_UI_INPUT_ACCEPT;
    case SDLK_ESCAPE: case SDLK_BACKSPACE: return RECOMP_RUNTIME_UI_INPUT_BACK;
    default: return -1;
    }
}

}  // namespace

int sdl_event(const void *p) {
    if (!p) return 0;
    const SDL_Event &e = *static_cast<const SDL_Event *>(p);
    std::lock_guard<std::mutex> lk(lock());
    RecompRuntimeUi *ui = model();
    if (!ui) return 0;
    const bool open = recomp_runtime_ui_is_open(ui) != 0;
#if defined(LNG_SDL3)
    if (!open) nav = {};
    if (e.type == SDL_EVENT_GAMEPAD_REMOVED || e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        nav = {};
        g_pad_held = 0;
    }
    if (open && e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
        nav.axis(ui, e.gaxis);
        return 1;
    }
    if (e.type == SDL_EVENT_KEY_DOWN) {
        const SDL_Keycode k = e.key.key;
        const bool ctrl = (e.key.mod & SDL_KMOD_CTRL) != 0;
        if (!e.key.repeat && (k == SDLK_ESCAPE || k == SDLK_F10 || (ctrl && k == SDLK_L))) {
            input(RECOMP_RUNTIME_UI_INPUT_TOGGLE);
            return 1;
        }
        if (!open) return 0;
        const int in = key_input((int)k);
        if (in >= 0) recomp_runtime_ui_handle_input(ui, (RecompRuntimeUiInput)in, 1, e.key.repeat ? 1 : 0);
        return 1;
    }
    if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
        const unsigned bit = 1u << e.gbutton.button;
        const bool down = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        const unsigned before = g_pad_held;
        g_pad_held = down ? (g_pad_held | bit) : (g_pad_held & ~bit);
        const bool guide_edge = down && (g_pad_held & kGuide) == kGuide &&
                                (before & kGuide) != kGuide;
        const bool chord_edge = down && (g_pad_held & (kBack | kL3)) == (kBack | kL3) &&
                                (before & (kBack | kL3)) != (kBack | kL3);
        if (guide_edge || chord_edge) {
            input(RECOMP_RUNTIME_UI_INPUT_TOGGLE);
            return 1;
        }
        if (!open) return 0;
        int in = 0;
        switch (e.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: in = RECOMP_RUNTIME_UI_INPUT_UP; break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: in = RECOMP_RUNTIME_UI_INPUT_DOWN; break;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: in = RECOMP_RUNTIME_UI_INPUT_LEFT; break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: in = RECOMP_RUNTIME_UI_INPUT_RIGHT; break;
        case SDL_GAMEPAD_BUTTON_SOUTH: if (down) input(RECOMP_RUNTIME_UI_INPUT_ACCEPT); break;
        case SDL_GAMEPAD_BUTTON_EAST: if (down) input(RECOMP_RUNTIME_UI_INPUT_BACK); break;
        default: break;
        }
        if (in) {
            if (down) nav.dpad = in;
            else if (nav.dpad == in) nav.dpad = 0;
            nav.update(ui);
        }
        return 1;
    }
    if (!open) return 0;
    switch (e.type) {  // the game sees no input while the menu is open
    case SDL_EVENT_KEY_UP: case SDL_EVENT_TEXT_INPUT: case SDL_EVENT_GAMEPAD_AXIS_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP: case SDL_EVENT_MOUSE_WHEEL:
        return 1;
    default:
        return 0;
    }
#else
    (void)e; (void)open;
    return 0;  // SDL2 hosts: drive it with recomp_ui_psx_menu_input()
#endif
}

void draw(int w, int h) {
    std::lock_guard<std::mutex> lk(lock());
    RecompRuntimeUi *ui = model();
    if (!ui || !recomp_runtime_ui_is_open(ui) || w <= 0 || h <= 0) return;
#if defined(LNG_SDL3)
    nav.repeat(ui);
#endif
    ImGuiContext *prev = ImGui::GetCurrentContext();
    if (!g_ctx) {
        g_ctx = ImGui::CreateContext();
        ImGui::SetCurrentContext(g_ctx);
        ImGui::GetIO().IniFilename = nullptr;
#if defined(LNG_SDL3)
        if (const char* base = SDL_GetBasePath()) {
            const auto path = std::string(base) + "assets/fonts/LatoLatin-Regular.ttf";
            if (std::ifstream(path).good()) {
                // Rasterize at high resolution so larger windows retain sharp text.
                if (auto* font = ImGui::GetIO().Fonts->AddFontFromFileTTF(path.c_str(), 32.0f))
                    font->Scale = 0.5f;
            }
        }
#endif
    }
    ImGui::SetCurrentContext(g_ctx);
#ifdef PSX_HAVE_VULKAN
    const PsxVkMenuFrame* vk = nullptr;
    if (psx_vk_menu_drawing()) {
        vk = psx_vk_menu_begin();
        if (!vk || !init_vk(*vk)) {
            if (vk) psx_vk_menu_end();
            recomp_runtime_ui_close(ui);
            ImGui::SetCurrentContext(prev);
            return;
        }
        ImGui_ImplVulkan_NewFrame();
    } else
#endif
    {
        if (!g_gl_ready) g_gl_ready = ImGui_ImplOpenGL3_Init(nullptr);
        if (!g_gl_ready) { ImGui::SetCurrentContext(prev); return; }
        ImGui_ImplOpenGL3_NewFrame();
    }
    ImGuiIO &io = ImGui::GetIO();
    // Keep layout in logical pixels. Scale the entire menu, including its
    // clipping rectangles, when the host framebuffer changes size.
    const float scale = std::clamp(std::min(w / 960.0f, h / 720.0f), 0.85f, 4.0f);
    io.DisplaySize = ImVec2(w / scale, h / scale);
    io.DisplayFramebufferScale = ImVec2(scale, scale);
    // Keyboard/controller driven: no mouse position, so hover never moves the
    // model's selection under the player.
    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    const uint64_t now = SDL_GetPerformanceCounter();
    const uint64_t frequency = SDL_GetPerformanceFrequency();
    io.DeltaTime = g_last_ns && now > g_last_ns && frequency
        ? (float)((double)(now - g_last_ns) / (double)frequency) : 1.0f / 60.0f;
    g_last_ns = now;
    ImGui::NewFrame();
    recomp_runtime_ui_render_imgui(ui);
    ImGui::Render();
#ifdef PSX_HAVE_VULKAN
    if (vk) {
        ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), vk->cmd);
        psx_vk_menu_end();
    } else
#endif
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    ImGui::SetCurrentContext(prev);
}

void release_gl() {
    std::lock_guard<std::mutex> lk(lock());
    if (!g_ctx) return;
    ImGuiContext *prev = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(g_ctx);
#ifdef PSX_HAVE_VULKAN
    release_vk();
#endif
    if (g_gl_ready) ImGui_ImplOpenGL3_Shutdown();
    ImGui::DestroyContext(g_ctx);
    ImGui::SetCurrentContext(prev == g_ctx ? nullptr : prev);
    g_ctx = nullptr;
    g_gl_ready = false;
    g_last_ns = 0;
}

}  // namespace rui_psx

#endif  // RUI_PSX_HAS_MENU_HOST
