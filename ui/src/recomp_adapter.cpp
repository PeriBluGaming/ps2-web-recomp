#include "recomp_adapter.hpp"
#include "recomp_view.hpp"

#include "recomp_runtime_ui.h"
#include "common/launcher_theme_overrides.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace ps2ui::recomp {

const char *const key_return_to_menu = RECOMP_RUNTIME_UI_KEY_RETURN_TO_LAUNCHER;
const char *const key_quit = RECOMP_RUNTIME_UI_KEY_QUIT;
const char *const key_menu_dim = RECOMP_RUNTIME_UI_KEY_MENU_DIM;
const char *const key_menu_opacity = RECOMP_RUNTIME_UI_KEY_MENU_OPACITY;

struct Menu {
    RecompRuntimeUi *ui = nullptr;
    Hooks hooks;
    std::string title, subtitle;
    char theme[32] = "ps2";  // the menu reads it each frame, so it can change in place
    std::vector<RecompRuntimeUiItem> items;  // our own rows (the whole menu, or the extra rows)
    RecompRuntimeUiConfig config{};
    RecompRuntimeUiStandardConfig standard{};
    bool game = false;
    // the backdrop's values when no hook keeps them
    int dim = RECOMP_RUNTIME_UI_DEFAULT_DIM_PERCENT, opacity = 100;
};

namespace {

bool is(const RecompRuntimeUiItem *item, const char *key) { return item->key && !std::strcmp(item->key, key); }

int get_value(void *context, const RecompRuntimeUiItem *item, int *out) {
    Menu *m = static_cast<Menu *>(context);
    if (!item->key) return 0;
    if (m->hooks.get_int && m->hooks.get_int(m->hooks.context, item->key, out)) return 1;
    if (is(item, RECOMP_RUNTIME_UI_KEY_MENU_DIM)) return *out = m->dim, 1;
    if (is(item, RECOMP_RUNTIME_UI_KEY_MENU_OPACITY)) return *out = m->opacity, 1;
    return 0;
}

int set_value(void *context, const RecompRuntimeUiItem *item, int value) {
    Menu *m = static_cast<Menu *>(context);
    if (!item->key) return 0;
    std::fprintf(stderr, "[ui] menu value %s = %d\n", item->key, value);
    const bool backdrop = is(item, RECOMP_RUNTIME_UI_KEY_MENU_DIM) || is(item, RECOMP_RUNTIME_UI_KEY_MENU_OPACITY);
    if (backdrop) (is(item, RECOMP_RUNTIME_UI_KEY_MENU_DIM) ? m->dim : m->opacity) = value;
    if (m->hooks.set_int && m->hooks.set_int(m->hooks.context, item->key, value)) {
        if (backdrop) set_backdrop(m, m->dim, m->opacity);
        return 1;
    }
    if (!backdrop) return 0;
    set_backdrop(m, m->dim, m->opacity);
    return 1;
}

int get_text(void *context, const RecompRuntimeUiItem *item, char *buf, size_t size) {
    Menu *m = static_cast<Menu *>(context);
    if (!item->key || !m->hooks.value || !size) return 0;
    buf[0] = '\0';
    return m->hooks.value(m->hooks.context, item->key, buf, size) ? 1 : 0;
}

// info rows are shown, never edited
int set_text(void *, const RecompRuntimeUiItem *, const char *) { return 0; }

int is_enabled(void *context, const RecompRuntimeUiItem *item) {
    Menu *m = static_cast<Menu *>(context);
    if (!item->key || !m->hooks.enabled) return 1;
    return m->hooks.enabled(m->hooks.context, item->key) ? 1 : 0;
}

int run_action(void *context, const RecompRuntimeUiItem *item) {
    Menu *m = static_cast<Menu *>(context);
    std::fprintf(stderr, "[ui] menu action %s\n", item->key ? item->key : "?");
    if (m->game && is(item, RECOMP_RUNTIME_UI_KEY_RESUME)) {
        recomp_runtime_ui_close(m->ui);
        return 1;
    }
    if (!item->key || !m->hooks.action) return 0;
    return m->hooks.action(m->hooks.context, item->key) ? 1 : 0;
}

void visibility_changed(void *context, int open) {
    Menu *m = static_cast<Menu *>(context);
    std::fprintf(stderr, "[ui] %s %s\n", m->game ? "game menu" : "menu", open ? "opened" : "closed");
    if (m->hooks.visibility) m->hooks.visibility(m->hooks.context, open != 0);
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

RecompRuntimeUiItem to_item(const Row &row) {
    RecompRuntimeUiItem item{};
    item.key = row.key;
    item.section = row.section;
    item.label = row.label;
    item.description = row.description;
    switch (row.kind) {
    case RowKind::action: item.type = RECOMP_RUNTIME_UI_ACTION; break;
    case RowKind::info: item.type = RECOMP_RUNTIME_UI_TEXT; break;
    case RowKind::toggle:
        item.type = RECOMP_RUNTIME_UI_BOOL;
        item.maximum = 1;
        item.step = 1;
        break;
    case RowKind::number:
        item.type = RECOMP_RUNTIME_UI_INT;
        item.minimum = row.minimum;
        item.maximum = row.maximum;
        item.step = row.step;
        break;
    case RowKind::choice:
        item.type = RECOMP_RUNTIME_UI_CHOICE;
        item.minimum = row.minimum;
        item.maximum = row.choice_values ? row.choice_values[row.choice_count - 1] : row.minimum + static_cast<int>(row.choice_count) - 1;
        item.step = 1;
        item.choices = row.choices;
        item.choice_count = row.choice_count;
        item.choice_values = row.choice_values;
        break;
    }
    return item;
}

void fill_config(Menu *m, RecompRuntimeUiConfig &c, const MenuText &text) {
    m->title = text.title ? text.title : "";
    m->subtitle = text.subtitle ? text.subtitle : "";
    std::snprintf(m->theme, sizeof m->theme, "%s", text.theme && *text.theme ? text.theme : "ps2");
    c.title = m->title.c_str();
    c.subtitle = m->subtitle.c_str();
    c.theme = m->theme;
    c.accept_label = "Enter";
    c.back_label = "Esc";
    c.callbacks.context = m;
    c.callbacks.get_value = get_value;
    c.callbacks.set_value = set_value;
    c.callbacks.run_action = run_action;
    c.callbacks.is_enabled = is_enabled;
    c.callbacks.visibility_changed = visibility_changed;
    c.callbacks.get_text = get_text;
    c.callbacks.set_text = set_text;
    // a row that cannot be used now is shown, but the selection passes over it
    c.navigation_flags = RECOMP_RUNTIME_UI_NAVIGATION_SKIP_DISABLED;
}

}

Menu *create_menu(const MenuText &text, const Row *rows, std::size_t count, const Hooks &hooks) {
    Menu *m = new Menu;
    m->hooks = hooks;
    for (std::size_t i = 0; i < count; ++i) m->items.push_back(to_item(rows[i]));
    fill_config(m, m->config, text);
    m->config.items = m->items.data();
    m->config.item_count = m->items.size();
    m->ui = recomp_runtime_ui_create(&m->config);
    if (!m->ui) {
        delete m;
        return nullptr;
    }
    return m;
}

Menu *create_game_menu(const MenuText &text, const Row *extra, std::size_t count, const Hooks &hooks) {
    Menu *m = new Menu;
    m->hooks = hooks;
    m->game = true;
    for (std::size_t i = 0; i < count; ++i) m->items.push_back(to_item(extra[i]));
    fill_config(m, m->standard.menu, text);
    m->standard.features = RECOMP_RUNTIME_UI_STANDARD_RESUME | RECOMP_RUNTIME_UI_STANDARD_MENU_BACKDROP |
                           RECOMP_RUNTIME_UI_STANDARD_RETURN_TO_LAUNCHER | RECOMP_RUNTIME_UI_STANDARD_QUIT;
    m->standard.extra_items = m->items.empty() ? nullptr : m->items.data();
    m->standard.extra_item_count = m->items.size();
    m->ui = recomp_runtime_ui_create_standard(&m->standard);
    if (!m->ui) {
        delete m;
        return nullptr;
    }
    return m;
}

void destroy(Menu *m) {
    if (!m) return;
    if (m->ui) recomp_runtime_ui_destroy(m->ui);
    delete m;
}

bool is_open(const Menu *m) { return m && recomp_runtime_ui_is_open(m->ui); }

void open(Menu *m) {
    if (m) recomp_runtime_ui_open(m->ui);
}

void close(Menu *m) {
    if (m) recomp_runtime_ui_close(m->ui);
}

bool input(Menu *m, Input in, bool pressed, bool repeat) {
    return m && recomp_runtime_ui_handle_input(m->ui, to_recomp(in), pressed ? 1 : 0, repeat ? 1 : 0);
}

void draw(Menu *m) {
    if (m) draw_view(m->ui, m->game);
}

void set_status(Menu *m, const char *text) {
    if (m) recomp_runtime_ui_set_status(m->ui, text);
}

bool confirm(Menu *m, const char *key, const char *prompt) {
    if (!m) return false;
    for (const RecompRuntimeUiItem &item : m->items)
        if (is(&item, key)) return recomp_runtime_ui_confirm(m->ui, &item, prompt) != 0;
    return false;
}

void set_toast(Menu *m, const char *title, const char *body) {
    if (m) recomp_runtime_ui_set_toast(m->ui, title, body);
}

const char *selected_key(Menu *m) {
    if (!m || !recomp_runtime_ui_is_open(m->ui)) return nullptr;
    RecompRuntimeUiRowView view{};
    if (!recomp_runtime_ui_view_row(m->ui, recomp_runtime_ui_view_selected_row(m->ui), &view) || !view.item) return nullptr;
    return view.item->key;
}

void set_theme(Menu *m, const char *theme) {
    if (m) std::snprintf(m->theme, sizeof m->theme, "%s", theme && *theme ? theme : "ps2");
}

int set_color_overrides(const char *ini_text) {
    LauncherThemeOverrides parsed;
    const int count = launcher_theme_overrides_parse(ini_text ? ini_text : "", &parsed);
    // recomp-ui keeps one set for the process, filled from a file only; the object is its own
    // (non-const) static, so writing through the pointer it hands out is sound
    *const_cast<LauncherThemeOverrides *>(launcher_theme_game_overrides()) = parsed;
    return count;
}

void set_backdrop(Menu *m, int dim, int opacity) {
    if (!m) return;
    m->dim = dim;
    m->opacity = opacity;
    recomp_runtime_ui_set_backdrop(m->ui, static_cast<float>(dim) / 100.0f, static_cast<float>(opacity) / 100.0f);
}

const char *pinned_commit() { return "0e41fc28e67185e6f64613ae037d09b76c1f7ac4"; }

}
