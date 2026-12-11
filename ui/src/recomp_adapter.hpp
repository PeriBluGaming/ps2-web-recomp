#pragma once

// The only place that calls recomp-ui. Its C API has no version of its own and changes between
// commits (third_party/recomp-ui/VENDORED.md names the pinned one), so the rest of ps2ui talks to
// this small interface instead.

namespace ps2ui::recomp {

enum class Input { toggle, back, up, down, left, right, accept };

struct MenuText {
    const char *title;
    const char *subtitle;
};

// on_visibility runs whenever the menu opens (true) or closes (false), on the thread that drives it.
bool create_menu(const MenuText &text, void (*on_visibility)(bool open));
void destroy_menu();
bool menu_open();
void open_menu();
void close_menu();
// True when the menu took the input.
bool menu_input(Input input, bool pressed, bool repeat);
// Inside an active ImGui frame.
void draw_menu();
const char *pinned_commit();

}
