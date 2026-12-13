#pragma once

// The only place that calls recomp-ui. Its C API has no version of its own and changes between
// commits (third_party/recomp-ui/VENDORED.md names the pinned one), so the rest of ps2ui talks to
// this small interface instead.
//
// Two kinds of menu come from the same recomp-ui components, so they look and behave alike: the
// in-game menu (recomp-ui's standard catalogue plus a few rows of our own) and menus built only
// from our own rows, such as the main menu shown before a game starts.

#include <cstddef>

namespace ps2ui::recomp {

enum class Input { toggle, back, up, down, left, right, accept };

enum class RowKind {
    action,  // runs when accepted
    info,    // a label with a value (read-only text)
    toggle,  // on or off (Hooks::get_int / set_int with 0 or 1)
    number,  // minimum to maximum in steps
    choice,  // one of `choices`; the value is choice_values[i], or minimum + i without them
};

// Strings must outlive the menu; they may change between frames (the menu reads them each frame).
struct Row {
    const char *key;
    const char *section;
    const char *label;
    const char *description;
    RowKind kind;
    int minimum = 0, maximum = 0, step = 1;
    const char *const *choices = nullptr;
    std::size_t choice_count = 0;
    const int *choice_values = nullptr;
};

struct Hooks {
    void *context = nullptr;
    bool (*enabled)(void *context, const char *key) = nullptr;            // default: enabled
    bool (*value)(void *context, const char *key, char *out, std::size_t size) = nullptr;  // info rows
    // toggle, number and choice rows, and the in-game menu's backdrop rows; false: not ours
    bool (*get_int)(void *context, const char *key, int *out) = nullptr;
    bool (*set_int)(void *context, const char *key, int value) = nullptr;
    bool (*action)(void *context, const char *key) = nullptr;              // true: done
    void (*visibility)(void *context, bool open) = nullptr;                // opened / closed
};

struct Menu;

struct MenuText {
    const char *title;
    const char *subtitle;
    const char *theme;  // recomp-ui theme name; nullptr: ps2
};

// A menu of our own rows only. Sections appear in the order of their first row.
Menu *create_menu(const MenuText &text, const Row *rows, std::size_t count, const Hooks &hooks);
// The in-game menu: recomp-ui's standard rows (resume, backdrop, return to the main menu, quit)
// plus `extra` rows. Actions other than resume go to hooks.action with the standard keys
// (key_return_to_menu, key_quit) or the extra rows' keys.
Menu *create_game_menu(const MenuText &text, const Row *extra, std::size_t count, const Hooks &hooks);
void destroy(Menu *menu);

bool is_open(const Menu *menu);
void open(Menu *menu);
void close(Menu *menu);
// True when the menu took the input.
bool input(Menu *menu, Input input, bool pressed, bool repeat);
// Inside an active ImGui frame.
void draw(Menu *menu);
void set_status(Menu *menu, const char *text);
// A second press of the same row within a few seconds returns true (recomp-ui's confirmation).
bool confirm(Menu *menu, const char *key, const char *prompt);
void set_toast(Menu *menu, const char *title, const char *body);
// The key of the row the selection is on; nullptr for a section or folder row.
const char *selected_key(Menu *menu);
// The console theme a menu is drawn in (recomp-ui's names: ps2, psx, xbox, ...), from the next frame.
void set_theme(Menu *menu, const char *theme);
// Colours over every menu's console theme: recomp-ui's [colors] entries ("accent = #RRGGBB" lines
// under a [colors] header); empty text removes them. Returns how many entries were usable.
int set_color_overrides(const char *ini_text);
// The in-game menu's backdrop: how dark the game gets behind it and how opaque the menu is, percent.
void set_backdrop(Menu *menu, int dim, int opacity);

extern const char *const key_menu_dim;
extern const char *const key_menu_opacity;

extern const char *const key_return_to_menu;
extern const char *const key_quit;

const char *pinned_commit();

}
