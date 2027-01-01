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
#include "ac_vs.hpp"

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

#if defined(LNG_SDL3)
static bool vs_event(const SDL_Event& e) {
    using namespace AcVs;
    if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
        if (e.gaxis.axis > SDL_GAMEPAD_AXIS_LEFTY) return true;
        if (std::abs(int(e.gaxis.value)) < 10000) {
            if (axis == e.gaxis.axis + 1) axis = 0;
        } else if (!axis && std::abs(int(e.gaxis.value)) > 18000) {
            axis = e.gaxis.axis + 1;
            int dir = e.gaxis.value < 0 ? -1 : 1;
            move(axis == 1 ? dir : 0, axis == 2 ? dir : 0);
        }
        return true;
    }
    if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        switch (e.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: move(0,-1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: move(0,1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: move(-1,0); break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: move(1,0); break;
        case SDL_GAMEPAD_BUTTON_SOUTH: accept(); break;
        case SDL_GAMEPAD_BUTTON_EAST: case SDL_GAMEPAD_BUTTON_GUIDE: back(); break;
        case SDL_GAMEPAD_BUTTON_WEST: if (page == Address || page == Port) type('\b'); break;
        case SDL_GAMEPAD_BUTTON_START: if (page == Address || page == Port) finish(); break;
        }
        return true;
    }
    if (e.type == SDL_EVENT_KEY_DOWN) {
        SDL_Keycode k = e.key.key;
        // Unity sends the shared Escape / F10 menu bit as F10.
        if (k == SDLK_ESCAPE || k == SDLK_F10) { if (!e.key.repeat) back(); }
        else if (k == SDLK_UP) move(0,-1);
        else if (k == SDLK_DOWN) move(0,1);
        else if (k == SDLK_LEFT) move(-1,0);
        else if (k == SDLK_RIGHT) move(1,0);
        else if (k == SDLK_SPACE && !e.key.repeat) accept();
        else if (page == Address || page == Port) {
            if (k == SDLK_RETURN || k == SDLK_KP_ENTER) { if (!e.key.repeat) finish(); }
            else if (k == SDLK_BACKSPACE) type('\b');
            else if (k == SDLK_DELETE) draft.clear();
            else if (k == SDLK_PERIOD || k == SDLK_KP_PERIOD) type('.');
            else if (k >= SDLK_0 && k <= SDLK_9) type(char(k));
            else if (k >= SDLK_KP_1 && k <= SDLK_KP_9) type(char('1'+k-SDLK_KP_1));
            else if (k == SDLK_KP_0) type('0');
        } else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && !e.key.repeat) accept();
        return true;
    }
    return e.type == SDL_EVENT_KEY_UP || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP ||
           e.type == SDL_EVENT_TEXT_INPUT || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
           e.type == SDL_EVENT_MOUSE_BUTTON_UP || e.type == SDL_EVENT_MOUSE_WHEEL;
}
#endif

static void vs_draw() {
    using namespace AcVs;
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    ImGui::GetBackgroundDrawList()->AddRectFilled({0,0},screen,IM_COL32(0,0,0,145));
    const bool keyboard = page == Address || page == Port;
    const float width = std::min(480.f, screen.x - 16);
    const float height = std::min(keyboard ? 400.f : page == Waiting ? 215.f :
                                  page == Form || page == Role ? 276.f : 246.f, screen.y - 16);
    ImGui::SetNextWindowSize({width,height});
    ImGui::SetNextWindowPos({screen.x/2,screen.y/2},0,{.5f,.5f});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(10,15,20,252));
    ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(66,91,104,255));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {17,14});
    ImGui::Begin("##link_vs",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoInputs);
    ImGui::TextColored({.12f,.86f,1.f,1.f}, "LINK VS    //    %s",
        page == Role ? "CONNECTION" : page == Address ? "HOST IPv4 ADDRESS" :
        page == Port ? "TCP PORT" : client ? "CLIENT" : "HOST");
    ImGui::Separator();
    ImGui::Spacing();
    const float row = std::min(39.f, (height-145.f)/(keyboard ? 5.f : page == Form || page == Role ? 3.f : 2.f));
    const float avail = ImGui::GetContentRegionAvail().x;
    auto button = [&](const char* label, bool selected, float w) {
        ImGui::PushStyleColor(ImGuiCol_Button, selected ? IM_COL32(130,77,7,255) : IM_COL32(28,40,50,255));
        ImGui::Button(label,{w,row});
        ImGui::PopStyleColor();
    };
    if (keyboard) {
        ImGui::Text("  %s_",draft.c_str());
        ImGui::Spacing();
        for (int i = 0; i < 15; ++i) {
            if (i%3) ImGui::SameLine();
            button(i == 9 && page == Port ? "##empty" : keys[i], i==key, (avail-2*ImGui::GetStyle().ItemSpacing.x)/3);
        }
        ImGui::TextDisabled("X / Backspace   Delete      Start / Enter   Done");
    } else if (page == Role) {
        ImGui::TextWrapped("Connect two games on a trusted network.");
        ImGui::Spacing();
        button("Host",focus==0,avail);
        button("Client",focus==1,avail);
        button("Cancel",focus==2,avail);
    } else if (page == Form) {
        if (client) button(("Host IP     "+ip).c_str(), focus==0,avail);
        else ImGui::Text("LAN IP     %s",lan);
        button(("TCP port     "+port).c_str(),focus==1,avail);
        button(client ? "Connect" : "Serve",focus==2,avail);
    } else if (page == Waiting) {
        ImGui::Text("%s    %s : %s",client ? "Host" : "LAN",client ? ip.c_str() : lan,port.c_str());
        ImGui::Spacing();
        ImGui::TextWrapped("Waiting for a connection. The match starts once both players connect.");
        ImGui::Spacing();
        button("Cancel",true,avail);
    } else {
        ImGui::Text("Port %s   /   Match continues while open",port.c_str());
        button("Resume",!focus,avail);
        button("Disconnect",focus,avail);
    }
    if (!message.empty()) ImGui::TextColored({1,.68f,.2f,1},"%s",message.c_str());
    ImGui::SetCursorPosY(height - 38);
    ImGui::Separator();
    ImGui::TextDisabled("%s",page == Waiting ? "A / Enter or B / Esc   Cancel" :
        keyboard ? "A / Space   Select key      B / Esc   Back" : "A / Enter   Select      B / Esc   Back");
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
}

int sdl_event(const void *p) {
    if (!p) return 0;
    const SDL_Event &e = *static_cast<const SDL_Event *>(p);
    std::lock_guard<std::mutex> lk(lock());
    RecompRuntimeUi *ui = model();
    if (!ui) return 0;
    const bool open = recomp_runtime_ui_is_open(ui) != 0;
#if defined(LNG_SDL3)
    if (open && AcVs::page != AcVs::Closed) { nav = {}; return vs_event(e); }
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
    if (AcVs::page == AcVs::Closed) nav.repeat(ui);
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
    if (AcVs::page != AcVs::Closed) vs_draw();
    else recomp_runtime_ui_render_imgui(ui);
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
