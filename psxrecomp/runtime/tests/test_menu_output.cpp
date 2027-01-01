/* Drive the real PSX menu model without a window, network or game. */
#include "psx_menu_host.h"
#include "ac_menu_options.hpp"
#include "ac_vs.hpp"
#include "sio.h"
#include "recomp_ui_psx_menu.h"
#include "consoles/psx/psx_menu_provider_internal.h"
#include "common/recomp_runtime_ui_internal.h"
#include <cassert>
#include <cstdio>
#include <cstring>

// Only the presentation and link layer are outside this test.
namespace rui_psx {
int sdl_event(const void *) { return 0; }
void draw(int, int) {}
void release_gl() {}
}
extern "C" {
int sio1_link_active;
void sio1_local_address(char *, int) { assert(false); }
void sio1_net_cancel() { assert(false); }
int sio1_net_start_game(const char *, unsigned, uint64_t, char) { assert(false); return 0; }
int sio1_net_step(uint64_t) { assert(false); return 0; }
}

static int aspect = 1, width_step = 4, render_index = 3;
static int session_get(int setting, int *out) {
    switch (setting) {
        case AcMenu::Aspect: *out = aspect; return 1;
        case PSX_MENU_SESSION_WINDOW_SCALE: *out = width_step; return 1;
        case PSX_MENU_SESSION_INTERNAL_RESOLUTION: *out = render_index; return 1;
        default: return 0;
    }
}
static int session_set(int setting, int value) {
    switch (setting) {
        case AcMenu::Aspect: aspect = value; return 1;
        case PSX_MENU_SESSION_WINDOW_SCALE: width_step = value; return 1;
        case PSX_MENU_SESSION_INTERNAL_RESOLUTION: render_index = value; return 1;
        default: return 0;
    }
}
static const RecompRuntimeUiItem *row(RecompRuntimeUi *ui, const char *key) {
    for (size_t i = 0; i < ui->config.item_count; ++i) {
        auto *item = &ui->config.items[i];
        if (!std::strcmp(item->key, key)) return item;
    }
    return nullptr;
}
static void expect(RecompRuntimeUi *ui, const RecompRuntimeUiItem *item, int value, const char *text) {
    assert(ui->config.callbacks.set_value(nullptr, item, value));
    int current = -1;
    assert(recomp_runtime_ui_current_value(ui, item, &current) && current == value);
    const size_t index = current - item->minimum;
    assert(index < item->choice_count);
    if (item->choice_values) assert(item->choice_values[index] == value);
    assert(!std::strcmp(item->choices[index], text));
}

int main() {
    PsxMenuHost host{};
    host.abi_version = PSX_MENU_ABI_VERSION;
    host.session_get = session_get;
    host.session_set = session_set;
    host.session_enabled = [](int) { return 1; };
    const auto *provider = recomp_ui_psx_menu_provider();
    assert(provider->attach(nullptr, nullptr, nullptr, &host));
    provider->set_open(nullptr, 1);
    auto *ui = rui_psx::model();
    assert(ui && recomp_runtime_ui_is_open(ui));
    auto *output = row(ui, RECOMP_RUNTIME_UI_KEY_WINDOW_SCALE);
    auto *internal = row(ui, "graphics.internal_resolution");
    assert(output && !std::strcmp(output->label, "Window/Output"));
    assert(output->minimum == 1 && output->maximum == 8 && output->choice_count == 8);
    assert(internal && internal->minimum == 0 && internal->maximum == 11 && internal->choice_count == 12);
    // Change aspect with the menu still open. A stale list or a bare "4x" must fail.
    struct Ratio { int id, num, den; };
    const Ratio cases[] = {{1, 16, 9}, {2, 21, 9}, {0, 4, 3}, {1, 16, 9}};
    char label[32];
    for (const auto &r : cases) {
        aspect = r.id;
        for (int step = 1; step <= 8; ++step) {
            const int w = step * 320;
            std::snprintf(label, sizeof label, "%d x %d", w, w * r.den / r.num);
            expect(ui, output, step, label);
            assert(width_step == step && render_index == 3);
        }
    }
    expect(ui, internal, 0, "Native (240p)");
    for (int scale = 2; scale <= 12; ++scale) {
        std::snprintf(label, sizeof label, "%dx (%dp)", scale, scale * 240);
        expect(ui, internal, scale - 1, label);
        assert(render_index == scale - 1 && width_step == 8);
    }
    provider->detach(nullptr);
    assert(!rui_psx::model());
    std::puts("PSX menu output and internal resolutions passed");
}
