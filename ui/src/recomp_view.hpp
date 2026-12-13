#pragma once

// ps2ui's own drawing of recomp-ui's menus. recomp-ui keeps the model (sections, rows, values,
// navigation, the callbacks); this file only draws it, in a flatter style than recomp-ui's own ImGui
// presentation, and turns clicks into the model's calls. Like recomp_adapter.cpp it reads
// recomp-ui's internal state (common/recomp_runtime_ui_internal.h) and so belongs to the pinned
// commit named in third_party/recomp-ui/VENDORED.md.

struct RecompRuntimeUi;
struct ImFont;

namespace ps2ui::recomp {

struct ViewFonts {
    ImFont *body = nullptr, *strong = nullptr, *title = nullptr, *small = nullptr;
};
void set_view_fonts(const ViewFonts &fonts);

// The menus' size factor for a window of w x h points (1 up to 720 points tall, at most 3), in
// quarter steps so a resize rarely changes it.
float view_scale(float w, float h);

// Where the menu's panel sits in a window of w x h points.
struct ViewRect {
    float x, y, w, h;
};
ViewRect view_panel(float w, float h);

// Inside an active ImGui frame: the open menu (with Resume for the in-game menu), or its toast.
void draw_view(RecompRuntimeUi *ui, bool game_menu);

}
