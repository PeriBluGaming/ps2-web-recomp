#include "recomp_adapter.hpp"

#include "recomp_runtime_ui.h"

#include <cstdio>
#include <cstring>

namespace ps2ui::recomp {
namespace {

RecompRuntimeUi *g_menu = nullptr;
void (*g_on_visibility)(bool) = nullptr;
// The values live in memory only; nothing reaches the emulation yet (M2 wires up pause and resume)
int g_volume = 100, g_dim = RECOMP_RUNTIME_UI_DEFAULT_DIM_PERCENT, g_opacity = 100;

int get_value(void *, const RecompRuntimeUiItem *item, int *out) {
    if (!item->key) return 0;
    if (!std::strcmp(item->key, RECOMP_RUNTIME_UI_KEY_VOLUME)) return *out = g_volume, 1;
    if (!std::strcmp(item->key, RECOMP_RUNTIME_UI_KEY_MENU_DIM)) return *out = g_dim, 1;
    if (!std::strcmp(item->key, RECOMP_RUNTIME_UI_KEY_MENU_OPACITY)) return *out = g_opacity, 1;
    return 0;
}

int set_value(void *, const RecompRuntimeUiItem *item, int value) {
    if (!item->key) return 0;
    std::fprintf(stderr, "[ui] menu value %s = %d (prototype, no effect)\n", item->key, value);
    if (!std::strcmp(item->key, RECOMP_RUNTIME_UI_KEY_VOLUME)) return g_volume = value, 1;
    if (!std::strcmp(item->key, RECOMP_RUNTIME_UI_KEY_MENU_DIM)) g_dim = value;
    else if (!std::strcmp(item->key, RECOMP_RUNTIME_UI_KEY_MENU_OPACITY)) g_opacity = value;
    else return 0;
    recomp_runtime_ui_set_backdrop(g_menu, static_cast<float>(g_dim) / 100.0f, static_cast<float>(g_opacity) / 100.0f);
    return 1;
}

int run_action(void *, const RecompRuntimeUiItem *item) {
    std::fprintf(stderr, "[ui] menu action %s\n", item->key ? item->key : "?");
    if (item->key && !std::strcmp(item->key, RECOMP_RUNTIME_UI_KEY_RESUME)) {
        recomp_runtime_ui_close(g_menu);
        return 1;
    }
    recomp_runtime_ui_set_status(g_menu, "Prototype: no effect yet");
    return 0;
}

void visibility_changed(void *, int open) {
    std::fprintf(stderr, "[ui] menu %s\n", open ? "opened" : "closed");
    if (g_on_visibility) g_on_visibility(open != 0);
}

RecompRuntimeUiInput to_recomp(Input input) {
    switch (input) {
    case Input::toggle: return RECOMP_RUNTIME_UI_INPUT_TOGGLE;
    case Input::back: return RECOMP_RUNTIME_UI_INPUT_BACK;
    case Input::up: return RECOMP_RUNTIME_UI_INPUT_UP;
    case Input::down: return RECOMP_RUNTIME_UI_INPUT_DOWN;
    case Input::left: return RECOMP_RUNTIME_UI_INPUT_LEFT;
    case Input::right: return RECOMP_RUNTIME_UI_INPUT_RIGHT;
    case Input::accept: return RECOMP_RUNTIME_UI_INPUT_ACCEPT;
    }
    return RECOMP_RUNTIME_UI_INPUT_BACK;
}

}

bool create_menu(const MenuText &text, void (*on_visibility)(bool open)) {
    g_on_visibility = on_visibility;
    // the descriptor and its strings must outlive the menu
    static RecompRuntimeUiStandardConfig config{};
    config.menu.title = text.title;
    config.menu.subtitle = text.subtitle;
    config.menu.theme = "ps2";
    config.menu.accept_label = "Enter";
    config.menu.back_label = "Esc";
    config.menu.callbacks.get_value = get_value;
    config.menu.callbacks.set_value = set_value;
    config.menu.callbacks.run_action = run_action;
    config.menu.callbacks.visibility_changed = visibility_changed;
    config.features = RECOMP_RUNTIME_UI_STANDARD_RESUME | RECOMP_RUNTIME_UI_STANDARD_VOLUME | RECOMP_RUNTIME_UI_STANDARD_MENU_BACKDROP;
    g_menu = recomp_runtime_ui_create_standard(&config);
    return g_menu != nullptr;
}

void destroy_menu() {
    if (g_menu) recomp_runtime_ui_destroy(g_menu);
    g_menu = nullptr;
    g_on_visibility = nullptr;
}

bool menu_open() { return g_menu && recomp_runtime_ui_is_open(g_menu); }

void open_menu() {
    if (g_menu) recomp_runtime_ui_open(g_menu);
}

void close_menu() {
    if (g_menu) recomp_runtime_ui_close(g_menu);
}

bool menu_input(Input input, bool pressed, bool repeat) {
    return g_menu && recomp_runtime_ui_handle_input(g_menu, to_recomp(input), pressed ? 1 : 0, repeat ? 1 : 0);
}

void draw_menu() {
    if (g_menu) recomp_runtime_ui_render_imgui(g_menu);
}

const char *pinned_commit() { return "0e41fc28e67185e6f64613ae037d09b76c1f7ac4"; }

}
