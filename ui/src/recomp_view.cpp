#include "recomp_view.hpp"

#include "recomp_runtime_ui_internal.h"
#include "launcher_theme.h"
#include "launcher_theme_overrides.h"

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace ps2ui::recomp {
namespace {

ViewFonts g_fonts;

ImVec4 col(const LngColor &c, float alpha = 1.0f) { return ImVec4(c.r, c.g, c.b, c.a * alpha); }
ImU32 u32(const LngColor &c, float alpha = 1.0f) { return ImGui::ColorConvertFloat4ToU32(col(c, alpha)); }

ImFont *font(ImFont *f) { return f ? f : ImGui::GetFont(); }

// Sizes of one frame, in points: logical sizes times the menu's scale.
struct Metrics {
    float s;
    float pad;       // the panel's inner margin
    float header_h, footer_h;
    float sidebar_w, section_h;
    float row_h, help_h;
    float radius;
};

Metrics metrics(float s, bool wide) {
    Metrics m;
    m.s = s;
    m.pad = 24.0f * s;
    m.header_h = 64.0f * s;
    m.footer_h = 52.0f * s;
    m.sidebar_w = wide ? 200.0f * s : 0.0f;
    m.section_h = 40.0f * s;
    m.row_h = 48.0f * s;
    m.help_h = 58.0f * s;
    m.radius = 8.0f * s;
    return m;
}

void text_at(ImDrawList *dl, ImFont *f, ImVec2 p, ImU32 c, const char *text, float wrap = 0.0f) {
    f = font(f);
    dl->AddText(f, f->FontSize, p, c, text, nullptr, wrap);
}

ImVec2 text_size(ImFont *f, const char *text, float wrap = -1.0f) {
    f = font(f);
    return f->CalcTextSizeA(f->FontSize, wrap > 0.0f ? wrap : FLT_MAX, wrap > 0.0f ? wrap : 0.0f, text);
}

// A key as a small cap: "Enter", "Esc".
float keycap(ImDrawList *dl, ImVec2 p, float h, const char *key, const LauncherTheme &t, float s) {
    ImFont *f = font(g_fonts.small);
    const ImVec2 size = text_size(f, key);
    const float w = size.x + 12.0f * s;
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), u32(t.text_muted, 0.55f), 5.0f * s, 0, std::max(1.0f, s));
    text_at(dl, f, ImVec2(p.x + 6.0f * s, p.y + (h - size.y) * 0.5f), u32(t.text, 0.85f), key);
    return w;
}

// The model's selection changed: bring the row into view once (an unchanged one must not fight
// the mouse wheel).
void reveal(bool changed) {
    if (!changed) return;
    const float top = ImGui::GetWindowPos().y, bottom = top + ImGui::GetWindowHeight();
    if (ImGui::GetItemRectMin().y < top) ImGui::SetScrollHereY(0.0f);
    else if (ImGui::GetItemRectMax().y > bottom) ImGui::SetScrollHereY(1.0f);
}

void draw_sections(RecompRuntimeUi *ui, const LauncherTheme &t, const Metrics &m, bool enter_on_click) {
    ImGuiStorage *storage = ImGui::GetStateStorage();
    const ImGuiID key = ImGui::GetID("last-section");
    const bool changed = storage->GetInt(key, -1) != static_cast<int>(ui->section_index);
    storage->SetInt(key, static_cast<int>(ui->section_index));
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImFont *f = font(g_fonts.body);
    const float w = ImGui::GetContentRegionAvail().x;
    for (std::size_t i = 0; i < ui->section_count; ++i) {
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const bool clicked = ImGui::InvisibleButton("##section", ImVec2(w, m.section_h));
        const bool hovered = ImGui::IsItemHovered();
        const bool selected = i == ui->section_index;
        reveal(changed && selected);
        const bool focus = selected && !ui->in_section;
        const ImVec2 q(p.x + w, p.y + m.section_h);
        if (selected) dl->AddRectFilled(p, q, u32(t.accent, focus ? 0.22f : 0.12f), m.radius);
        else if (hovered) dl->AddRectFilled(p, q, u32(t.panel_hovered, 0.7f), m.radius);
        if (selected)
            dl->AddRectFilled(ImVec2(p.x, p.y + m.section_h * 0.25f), ImVec2(p.x + 3.0f * m.s, p.y + m.section_h * 0.75f), u32(t.accent, focus ? 1.0f : 0.6f),
                              1.5f * m.s);
        const float th = f->FontSize;
        text_at(dl, selected ? font(g_fonts.strong) : f, ImVec2(p.x + 16.0f * m.s, p.y + (m.section_h - th) * 0.5f),
                u32(selected ? t.text : t.text_muted, selected ? 1.0f : 0.95f), ui->sections[i]);
        if (clicked) {
            recomp_runtime_ui_enter_section(ui, i);
            if (!enter_on_click) ui->in_section = 0;
        }
        ImGui::Dummy(ImVec2(0.0f, 2.0f * m.s));
        ImGui::PopID();
    }
}

// What the right side of a row says, for rows that show text.
void value_text(RecompRuntimeUi *ui, const RecompRuntimeUiItem *item, char *out, std::size_t size) {
    out[0] = '\0';
    if (item->type == RECOMP_RUNTIME_UI_ACTION || item->type == RECOMP_RUNTIME_UI_TEXT) {
        recomp_runtime_ui_current_text(ui, item, out, size);
        return;
    }
    int value = 0;
    if (!recomp_runtime_ui_current_value(ui, item, &value)) {
        std::snprintf(out, size, "Unavailable");
    } else if (item->type == RECOMP_RUNTIME_UI_CHOICE && item->choices) {
        std::size_t index = item->choice_count;
        if (item->choice_values) {
            for (std::size_t i = 0; i < item->choice_count; ++i)
                if (item->choice_values[i] == value) index = i;
        } else if (value >= item->minimum && static_cast<std::size_t>(value - item->minimum) < item->choice_count) {
            index = static_cast<std::size_t>(value - item->minimum);
        }
        std::snprintf(out, size, "%s", index < item->choice_count ? item->choices[index] : "Unavailable");
    } else {
        std::snprintf(out, size, "%d", value);
    }
}

// An on/off switch, its right edge at `right`.
void draw_switch(ImDrawList *dl, float right, float cy, bool on, const LauncherTheme &t, float s, float alpha) {
    const float w = 40.0f * s, h = 22.0f * s;
    const ImVec2 p(right - w, cy - h * 0.5f);
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), on ? u32(t.accent, alpha) : u32(t.control, alpha), h * 0.5f);
    if (!on) dl->AddRect(p, ImVec2(p.x + w, p.y + h), u32(t.border, alpha), h * 0.5f, 0, std::max(1.0f, s));
    const float r = h * 0.5f - 3.0f * s;
    const float x = on ? p.x + w - h * 0.5f : p.x + h * 0.5f;
    dl->AddCircleFilled(ImVec2(x, cy), r, on ? u32(t.accent_text, alpha) : u32(t.text_muted, alpha));
}

// Which part of a row a click hit: the left or right arrow of a value that steps, or the row.
enum class Hit { row, less, more };

void draw_items(RecompRuntimeUi *ui, const LauncherTheme &t, const Metrics &m, const RecompRuntimeUiItem *&selected_item) {
    ImGuiStorage *storage = ImGui::GetStateStorage();
    const ImGuiID row_key = ImGui::GetID("last-row"), page_key = ImGui::GetID("last-page");
    const int page = static_cast<int>(ImGui::GetID(ui->page) ^ static_cast<ImGuiID>(ui->section_index));
    const int row = ui->in_section ? static_cast<int>(ui->row_index) : -1;
    const bool changed = storage->GetInt(row_key, -2) != row || storage->GetInt(page_key, ~page) != page;
    storage->SetInt(row_key, row);
    storage->SetInt(page_key, page);

    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImFont *body = font(g_fonts.body), *strong = font(g_fonts.strong);
    const float w = ImGui::GetContentRegionAvail().x;
    const std::size_t count = recomp_runtime_ui_page_entry_count(ui);
    for (std::size_t index = 0; index < count; ++index) {
        char folder[96];
        const RecompRuntimeUiItem *item = recomp_runtime_ui_page_entry(ui, index, folder, sizeof folder);
        if (!item && !folder[0]) continue;
        ImGui::PushID(static_cast<int>(index));
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 q(p.x + w, p.y + m.row_h);
        const bool clicked = ImGui::InvisibleButton("##row", ImVec2(w, m.row_h));
        const bool hovered = ImGui::IsItemHovered();
        reveal(changed && static_cast<int>(index) == row);
        if (hovered && !(ui->in_section && ui->row_index == index)) {
            ui->row_index = index;
            ui->in_section = 1;
        }
        const bool selected = ui->in_section && index == ui->row_index;
        // a text row only shows a value: never greyed
        const bool enabled = !item || item->type == RECOMP_RUNTIME_UI_TEXT || recomp_runtime_ui_item_enabled(ui, item) != 0;
        if (selected && item) selected_item = item;
        const float alpha = enabled ? 1.0f : 0.45f;
        const float cy = p.y + m.row_h * 0.5f;
        const float right = q.x - 16.0f * m.s;

        if (selected) {
            dl->AddRectFilled(p, q, u32(t.control_hovered, 0.85f), m.radius);
            dl->AddRectFilled(ImVec2(p.x, p.y + m.row_h * 0.25f), ImVec2(p.x + 3.0f * m.s, p.y + m.row_h * 0.75f), u32(t.accent), 1.5f * m.s);
        } else if (hovered) {
            dl->AddRectFilled(p, q, u32(t.panel_hovered, 0.6f), m.radius);
        }
        if (!selected && index + 1 < count && !(ui->in_section && ui->row_index == index + 1))
            dl->AddLine(ImVec2(p.x + 16.0f * m.s, q.y - 0.5f), ImVec2(q.x - 16.0f * m.s, q.y - 0.5f), u32(t.border, 0.35f), std::max(1.0f, m.s * 0.75f));

        const char *label = item ? (item->label ? item->label : "") : folder;
        text_at(dl, body, ImVec2(p.x + 16.0f * m.s, cy - body->FontSize * 0.5f), u32(t.text, alpha), label);

        const ImU32 muted = u32(t.text_muted, alpha);
        const ImU32 accent = u32(t.accent2, alpha);
        Hit hit = Hit::row;
        const float mouse_x = ImGui::GetIO().MousePos.x;
        if (!item) {
            text_at(dl, strong, ImVec2(right - text_size(strong, "\xE2\x80\xBA").x, cy - strong->FontSize * 0.5f), selected ? accent : muted, "\xE2\x80\xBA");
        } else if (item->type == RECOMP_RUNTIME_UI_BOOL) {
            int value = 0;
            recomp_runtime_ui_current_value(ui, item, &value);
            draw_switch(dl, right, cy, value != 0, t, m.s, alpha);
        } else if (item->type == RECOMP_RUNTIME_UI_CHOICE || item->type == RECOMP_RUNTIME_UI_INT) {
            char value[128];
            value_text(ui, item, value, sizeof value);
            if (item->type == RECOMP_RUNTIME_UI_INT && item->maximum <= 100 && item->minimum >= 0 && item->maximum > item->minimum) {
                std::snprintf(value + std::strlen(value), sizeof value - std::strlen(value), " %%");
            }
            const float arrow_w = text_size(strong, "\xE2\x80\xBA").x;
            const float gap = 10.0f * m.s;
            float x = right;
            // the arrows' click areas: a square of the row's height around each
            const float more_x = x - arrow_w;
            if (selected && enabled) text_at(dl, strong, ImVec2(more_x, cy - strong->FontSize * 0.5f), accent, "\xE2\x80\xBA");
            x = more_x - gap;
            const ImVec2 vs = text_size(body, value);
            text_at(dl, body, ImVec2(x - vs.x, cy - body->FontSize * 0.5f), selected ? u32(t.text, alpha) : muted, value);
            x -= vs.x;
            if (item->type == RECOMP_RUNTIME_UI_INT && item->maximum > item->minimum) {
                // a level bar for ranges
                int v = 0;
                recomp_runtime_ui_current_value(ui, item, &v);
                const float bar_w = 110.0f * m.s, bar_h = 4.0f * m.s;
                const float bx1 = x - gap, bx0 = bx1 - bar_w;
                const float frac = std::clamp(static_cast<float>(v - item->minimum) / static_cast<float>(item->maximum - item->minimum), 0.0f, 1.0f);
                dl->AddRectFilled(ImVec2(bx0, cy - bar_h * 0.5f), ImVec2(bx1, cy + bar_h * 0.5f), u32(t.control, alpha), bar_h);
                if (frac > 0.0f)  // rounded ends need some width: a sliver would show for nothing
                    dl->AddRectFilled(ImVec2(bx0, cy - bar_h * 0.5f), ImVec2(bx0 + std::max(bar_w * frac, bar_h), cy + bar_h * 0.5f), u32(t.accent, alpha), bar_h);
                x = bx0;
            }
            const float less_x = x - gap - arrow_w;
            if (selected && enabled) text_at(dl, strong, ImVec2(less_x, cy - strong->FontSize * 0.5f), accent, "\xE2\x80\xB9");
            if (mouse_x >= more_x - gap && mouse_x <= q.x) hit = Hit::more;
            else if (mouse_x >= less_x - gap && mouse_x <= less_x + arrow_w + gap) hit = Hit::less;
        } else {
            char value[256];
            value_text(ui, item, value, sizeof value);
            float x = right;
            if (item->type == RECOMP_RUNTIME_UI_ACTION) {
                x -= text_size(strong, "\xE2\x80\xBA").x;
                text_at(dl, strong, ImVec2(x, cy - strong->FontSize * 0.5f), selected && enabled ? accent : muted, "\xE2\x80\xBA");
                x -= 12.0f * m.s;
            }
            if (value[0]) {
                // a long value is cut at the label's end
                const float room = x - (p.x + 32.0f * m.s + text_size(body, label).x);
                std::string shown = value;
                while (!shown.empty() && text_size(body, shown.c_str()).x > room) shown.pop_back();
                if (shown.size() < std::strlen(value) && shown.size() > 3) shown.replace(shown.size() - 3, 3, "...");
                if (shown.size() == std::strlen(value) || shown.size() > 3)
                    text_at(dl, body, ImVec2(x - text_size(body, shown.c_str()).x, cy - body->FontSize * 0.5f), selected ? u32(t.text, alpha) : muted,
                            shown.c_str());
            }
        }

        if (clicked) {
            ui->row_index = index;
            ui->in_section = 1;
            if (!item) {
                if (recomp_runtime_ui_enter_folder(ui, index)) {
                    ImGui::PopID();
                    return;  // the rest belongs to the page just left; the new one draws next frame
                }
            } else if (item->type == RECOMP_RUNTIME_UI_INT) {
                if (hit != Hit::row) recomp_runtime_ui_adjust_current(ui, hit == Hit::less ? -1 : 1, 1, 0);
            } else if (item->type == RECOMP_RUNTIME_UI_CHOICE) {
                recomp_runtime_ui_adjust_current(ui, hit == Hit::less ? -1 : 1, 1, 0);
            } else {
                recomp_runtime_ui_adjust_current(ui, 1, 1, 0);
            }
        }
        ImGui::PopID();
    }
}

void draw_toast(RecompRuntimeUi *ui, const LauncherTheme &t, float s) {
    const ImVec2 d = ImGui::GetIO().DisplaySize;
    if (d.x <= 0.0f || d.y <= 0.0f || (!ui->toast_title[0] && !ui->toast_body[0])) return;
    ImFont *strong = font(g_fonts.strong), *body = font(g_fonts.body);
    const float pad = 18.0f * s, wrap = std::min(d.x - 80.0f * s, 560.0f * s);
    const ImVec2 ts = ui->toast_title[0] ? text_size(strong, ui->toast_title, wrap) : ImVec2(0, 0);
    const ImVec2 bs = ui->toast_body[0] ? text_size(body, ui->toast_body, wrap) : ImVec2(0, 0);
    const float gap = ui->toast_title[0] && ui->toast_body[0] ? 6.0f * s : 0.0f;
    const float w = std::max(ts.x, bs.x) + pad * 2.0f + 4.0f * s, h = ts.y + gap + bs.y + pad * 1.4f;
    const ImVec2 p((d.x - w) * 0.5f, 20.0f * s);
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    dl->AddRectFilled(ImVec2(p.x, p.y + 3.0f * s), ImVec2(p.x + w, p.y + h + 3.0f * s), IM_COL32(0, 0, 0, 70), 12.0f * s);
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), u32(t.panel, std::max(0.92f, ui->opacity)), 12.0f * s);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), u32(t.border, 0.7f), 12.0f * s, 0, std::max(1.0f, s));
    dl->AddRectFilled(ImVec2(p.x + 10.0f * s, p.y + h * 0.25f), ImVec2(p.x + 13.0f * s, p.y + h * 0.75f), u32(t.accent), 1.5f * s);
    float y = p.y + pad * 0.7f;
    if (ui->toast_title[0]) {
        text_at(dl, strong, ImVec2(p.x + pad + 4.0f * s, y), u32(t.text), ui->toast_title, wrap);
        y += ts.y + gap;
    }
    if (ui->toast_body[0]) text_at(dl, body, ImVec2(p.x + pad + 4.0f * s, y), u32(t.text_muted), ui->toast_body, wrap);
}

}

void set_view_fonts(const ViewFonts &fonts) { g_fonts = fonts; }

float view_scale(float w, float h) {
    const float s = std::clamp(std::min(w, h) / 720.0f, 1.0f, 3.0f);
    return std::round(s * 4.0f) / 4.0f;
}

ViewRect view_panel(float w, float h) {
    const float s = view_scale(w, h);
    const float margin = 32.0f * s;
    const float pw = std::min(w - margin * 2.0f, 980.0f * s), ph = std::min(h - margin * 2.0f, 620.0f * s);
    return {(w - pw) * 0.5f, (h - ph) * 0.5f, pw, ph};
}

void draw_view(RecompRuntimeUi *ui, bool game_menu) {
    if (!ui || !ImGui::GetCurrentContext()) return;
    const ImVec2 d = ImGui::GetIO().DisplaySize;
    if (d.x <= 0.0f || d.y <= 0.0f) return;
    const LauncherTheme t = launcher_theme_for_game(ui->config.theme);
    const float s = view_scale(d.x, d.y);
    if (!ui->open) {
        if (recomp_runtime_ui_toast_visible(ui)) draw_toast(ui, t, s);
        return;
    }
    // ps2ui's menus edit no text in place (their text rows only show values)
    ui->editing_text = 0;

    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), d, IM_COL32(0, 0, 0, static_cast<int>(255.0f * ui->dim + 0.5f)));

    const ViewRect r = view_panel(d.x, d.y);
    const bool wide = r.w >= 620.0f * s;
    const Metrics m = metrics(s, wide);
    ImGui::SetNextWindowPos(ImVec2(r.x, r.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(r.w, r.h), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 14.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, std::max(1.0f, s * 0.75f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 6.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, 3.0f * s);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, col(t.panel, ui->opacity));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Border, col(t.border, 0.6f));
    ImGui::PushStyleColor(ImGuiCol_Text, col(t.text));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, col(t.border, 0.8f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, col(t.text_muted, 0.8f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, col(t.accent));
    const ImGuiWindowFlags fixed = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNavInputs |
                                   ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    if (ImGui::Begin("##ps2ui-menu", nullptr, fixed)) {
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const ImVec2 o = ImGui::GetWindowPos();
        ImFont *title = font(g_fonts.title), *small = font(g_fonts.small), *strong = font(g_fonts.strong), *body = font(g_fonts.body);

        // header: the game's name, and a quiet subtitle (game id, "Paused")
        const char *name = ui->config.title ? ui->config.title : "Settings";
        text_at(dl, title, ImVec2(o.x + m.pad, o.y + (m.header_h - title->FontSize) * 0.5f + 4.0f * s), u32(t.text), name);
        if (ui->config.subtitle && ui->config.subtitle[0]) {
            const ImVec2 ss = text_size(small, ui->config.subtitle);
            const ImVec2 sp(o.x + r.w - m.pad - ss.x - 10.0f * s, o.y + (m.header_h - ss.y) * 0.5f + 4.0f * s);
            dl->AddRectFilled(ImVec2(sp.x - 10.0f * s, sp.y - 4.0f * s), ImVec2(sp.x + ss.x + 10.0f * s, sp.y + ss.y + 4.0f * s), u32(t.control, 0.9f), 20.0f * s);
            text_at(dl, small, sp, u32(t.text_muted), ui->config.subtitle);
        }
        dl->AddLine(ImVec2(o.x, o.y + m.header_h), ImVec2(o.x + r.w, o.y + m.header_h), u32(t.border, 0.45f), std::max(1.0f, s * 0.75f));

        const float body_top = m.header_h + 1.0f;
        const float body_h = r.h - body_top - m.footer_h;
        const RecompRuntimeUiItem *selected_item = nullptr;
        if (wide) {
            // the sections, on a slightly darker strip
            dl->AddRectFilled(ImVec2(o.x, o.y + body_top), ImVec2(o.x + m.sidebar_w, o.y + body_top + body_h), u32(t.background, 0.35f));
            ImGui::SetCursorPos(ImVec2(12.0f * s, body_top + 14.0f * s));
            ImGui::BeginChild("##sections", ImVec2(m.sidebar_w - 24.0f * s, body_h - 28.0f * s), false, ImGuiWindowFlags_NoNavInputs);
            draw_sections(ui, t, m, false);
            ImGui::EndChild();
        }
        const float cx = m.sidebar_w + m.pad * 0.75f, cw = r.w - cx - m.pad * 0.75f;
        float y = body_top + 16.0f * s;
        const bool show_page = wide || ui->in_section;
        if (show_page) {
            // the page's title, with a way back out of a folder
            char page_title[256];
            recomp_runtime_ui_page_title(ui, page_title, sizeof page_title);
            std::string shown_title = page_title;  // "Controls > Keyboard" as "Controls › Keyboard"
            for (std::size_t at; (at = shown_title.find(" > ")) != std::string::npos;) shown_title.replace(at, 3, " \xE2\x80\xBA ");
            float tx = o.x + cx + 16.0f * s;
            if (ui->page[0] || !wide) {
                ImGui::SetCursorPos(ImVec2(cx + 8.0f * s, y));
                const ImVec2 bs(28.0f * s, strong->FontSize + 8.0f * s);
                const ImVec2 bp = ImGui::GetCursorScreenPos();
                if (ImGui::InvisibleButton("##back", bs)) {
                    if (!recomp_runtime_ui_leave_folder(ui)) recomp_runtime_ui_leave_section(ui);
                }
                if (ImGui::IsItemHovered()) dl->AddRectFilled(bp, ImVec2(bp.x + bs.x, bp.y + bs.y), u32(t.panel_hovered), 6.0f * s);
                text_at(dl, strong, ImVec2(bp.x + 9.0f * s, bp.y + 4.0f * s), u32(t.text_muted), "\xE2\x80\xB9");
                tx = bp.x + bs.x + 8.0f * s;
            }
            text_at(dl, strong, ImVec2(tx, o.y + y + 4.0f * s), u32(t.accent2), shown_title.c_str());
            y += strong->FontSize + 22.0f * s;
            ImGui::SetCursorPos(ImVec2(cx, y));
            ImGui::BeginChild("##rows", ImVec2(cw, body_h - (y - body_top) - m.help_h), false, ImGuiWindowFlags_NoNavInputs);
            draw_items(ui, t, m, selected_item);
            ImGui::EndChild();
            // what the selected row does, below the list
            if (selected_item && selected_item->description && selected_item->description[0]) {
                const float hy = o.y + body_top + body_h - m.help_h + 10.0f * s;
                dl->PushClipRect(ImVec2(o.x + cx, hy), ImVec2(o.x + cx + cw, o.y + body_top + body_h), true);
                text_at(dl, small, ImVec2(o.x + cx + 16.0f * s, hy), u32(t.text_muted), selected_item->description, cw - 32.0f * s);
                dl->PopClipRect();
            }
        } else {
            ImGui::SetCursorPos(ImVec2(cx, y));
            ImGui::BeginChild("##sections", ImVec2(cw, body_h - 32.0f * s), false, ImGuiWindowFlags_NoNavInputs);
            draw_sections(ui, t, m, true);
            ImGui::EndChild();
        }

        // footer: the keys, or what just happened; Resume in the in-game menu
        const float fy = o.y + r.h - m.footer_h;
        dl->AddLine(ImVec2(o.x, fy), ImVec2(o.x + r.w, fy), u32(t.border, 0.45f), std::max(1.0f, s * 0.75f));
        const float cap_h = small->FontSize + 8.0f * s;
        const float ky = fy + (m.footer_h - cap_h) * 0.5f;
        if (ui->status_frames) {
            text_at(dl, strong, ImVec2(o.x + m.pad, fy + (m.footer_h - strong->FontSize) * 0.5f), u32(t.accent2), ui->status);
            recomp_runtime_ui_advance_status(ui, ImGui::GetIO().DeltaTime * 60.0f);
        } else {
            float x = o.x + m.pad;
            const struct {
                const char *key, *what;
            } hints[] = {{ui->config.accept_label ? ui->config.accept_label : "Enter", "Select"},
                         {ui->config.back_label ? ui->config.back_label : "Esc", "Back"},
                         {"\xE2\x86\x91\xE2\x86\x93", "Move"}};
            for (const auto &h : hints) {
                x += keycap(dl, ImVec2(x, ky), cap_h, h.key, t, s) + 8.0f * s;
                text_at(dl, small, ImVec2(x, ky + (cap_h - small->FontSize) * 0.5f), u32(t.text_muted), h.what);
                x += text_size(small, h.what).x + 22.0f * s;
            }
        }
        if (game_menu) {
            const char *resume = "Resume";
            const ImVec2 ts = text_size(strong, resume);
            const ImVec2 bs(ts.x + 36.0f * s, 34.0f * s);
            ImGui::SetCursorPos(ImVec2(r.w - m.pad - bs.x, r.h - m.footer_h + (m.footer_h - bs.y) * 0.5f));
            const ImVec2 bp = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("##resume", bs)) recomp_runtime_ui_close(ui);
            const bool hov = ImGui::IsItemHovered();
            dl->AddRectFilled(bp, ImVec2(bp.x + bs.x, bp.y + bs.y), u32(hov ? t.accent : t.accent_dim), bs.y * 0.5f);
            text_at(dl, strong, ImVec2(bp.x + (bs.x - ts.x) * 0.5f, bp.y + (bs.y - ts.y) * 0.5f), u32(t.accent_text), resume);
        }
        (void)body;
    }
    ImGui::End();
    ImGui::PopStyleColor(8);
    ImGui::PopStyleVar(7);
    if (recomp_runtime_ui_toast_visible(ui)) draw_toast(ui, t, s);
}

}
