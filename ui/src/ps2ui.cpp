#include "ps2ui/ps2ui.hpp"

#include "recomp_adapter.hpp"

#include "ps2/system.hpp"

#include <SDL.h>
#include <imgui.h>
#include <imgui_impl_sdl2.h>
#include <imgui_impl_wgpu.h>
#include <webgpu/webgpu.h>
#include <webgpu/wgpu.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace ps2ui {
namespace {

constexpr const char *kStart = "main.start";
constexpr const char *kDisc = "main.disc";
constexpr const char *kBrowse = "main.browse";
constexpr const char *kPath = "main.path";
constexpr const char *kScale = "settings.render_scale";
constexpr const char *kWidescreen = "settings.widescreen";
constexpr const char *kFullscreen = "settings.fullscreen";
constexpr const char *kVolume = "settings.volume";
constexpr const char *kMute = "settings.mute";
constexpr const char *kMods = "main.mods";
constexpr const char *kAboutGame = "main.about.game";
constexpr const char *kAboutId = "main.about.id";
constexpr const char *kAboutVersion = "main.about.version";
constexpr const char *kAboutStorage = "main.about.storage";
constexpr const char *kAboutLicenses = "main.about.licenses";
constexpr const char *kQuit = "main.quit";
constexpr const char *kReturnUnsaved = "system.return_unsaved";

struct State {
    bool active = false;
    bool panel = false;  // the M1 debug panel (F1, only with Options::debug_panel)
    bool debug = false;
    bool load = false;   // a window with many widgets, as a heavier load
    SDL_Window *window = nullptr;
    ps2::GpuHandles gpu;
    // what the overlay costs on the presenting thread
    std::uint64_t overlay_ticks = 0, overlay_frames = 0, overlay_log_at = 0;
    double last_overlay_us = 0.0;
    float frame_ms[240] = {};
    int frame_index = 0;
    std::uint64_t last_frame = 0;
    // interaction checks of the debug panel
    int clicks = 0;
    bool check = false;
    float slider = 0.5f;
    char text[64] = "";

    AppInfo app;
    MainMenuState main;
    recomp::Menu *main_menu = nullptr;
    recomp::Menu *game_menu = nullptr;
    bool main_visible = false;
    std::uint64_t quit_armed = 0;  // Esc on the main menu's top level, waiting for a second press
    // the strings the menus show; they must stay put while the menus live
    // (fixed buffers: the menu keeps pointers to them, and their contents change)
    char start_desc[512] = "", disc_desc[2048] = "", browse_desc[256] = "", storage_desc[2048] = "";
    std::string id_value;
    bool return_failed = false;
    Action action = Action::none;
    std::string entered_path;
    // the settings rows of both menus
    SettingsHost host;
    char scale_desc[384] = "", widescreen_desc[384] = "";
    // the dialog for typing a path
    bool path_open = false, path_focus = false;
    std::string path_buffer;
    // a notice over everything
    std::uint64_t toast_until = 0;
} g;

const char *backend_name(std::uint32_t type) {
    switch (static_cast<WGPUBackendType>(type)) {
    case WGPUBackendType_Vulkan: return "Vulkan";
    case WGPUBackendType_D3D12: return "Direct3D 12";
    case WGPUBackendType_D3D11: return "Direct3D 11";
    case WGPUBackendType_Metal: return "Metal";
    case WGPUBackendType_OpenGL: return "OpenGL";
    case WGPUBackendType_OpenGLES: return "OpenGL ES";
    default: return "?";
    }
}

const char *format_name(std::uint32_t format) {
    switch (static_cast<WGPUTextureFormat>(format)) {
    case WGPUTextureFormat_BGRA8Unorm: return "BGRA8Unorm";
    case WGPUTextureFormat_RGBA8Unorm: return "RGBA8Unorm";
    case WGPUTextureFormat_BGRA8UnormSrgb: return "BGRA8UnormSrgb";
    case WGPUTextureFormat_RGBA8UnormSrgb: return "RGBA8UnormSrgb";
    default: return "other";
    }
}

void report(const char *when) {
    if (!g.gpu.instance) return;
    WGPUGlobalReport r{};
    wgpuGenerateReport(static_cast<WGPUInstance>(g.gpu.instance), &r);
    const WGPUHubReport &h = r.hub;
    std::fprintf(stderr, "[ui] wgpu objects %s: buffers %zu textures %zu views %zu samplers %zu bind groups %zu layouts %zu render pipelines %zu shaders %zu\n", when,
                 h.buffers.numAllocated, h.textures.numAllocated, h.textureViews.numAllocated, h.samplers.numAllocated, h.bindGroups.numAllocated,
                 h.bindGroupLayouts.numAllocated, h.renderPipelines.numAllocated, h.shaderModules.numAllocated);
}

// Writes where a control sits (window points) whenever it moves, so a test can click it.
void note_layout(int id, const char *name) {
    static int last[8][4];
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const int r[4] = {static_cast<int>(a.x), static_cast<int>(a.y), static_cast<int>(b.x), static_cast<int>(b.y)};
    if (!std::memcmp(r, last[id], sizeof r)) return;
    std::memcpy(last[id], r, sizeof r);
    std::fprintf(stderr, "[ui] layout %s %d %d %d %d\n", name, r[0], r[1], r[2], r[3]);
}

void draw_panel(std::uint32_t width, std::uint32_t height) {
    ImGui::SetNextWindowPos(ImVec2(16, 16), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(380, 0), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.85f);
    if (ImGui::Begin("ps2ui - debug panel (F1)", &g.panel)) {
        ImGui::Text("Dear ImGui %s, recomp-ui %.7s", IMGUI_VERSION, recomp::pinned_commit());
        ImGui::Text("Backend %s, surface %ux%u %s", backend_name(g.gpu.backend), width, height, format_name(g.gpu.surface_format));
        const ImGuiIO &io = ImGui::GetIO();
        ImGui::Text("Window %.0fx%.0f points, framebuffer scale %.2f", io.DisplaySize.x, io.DisplaySize.y, io.DisplayFramebufferScale.x);
        ImGui::Text("Overlay CPU %.0f us/frame", g.last_overlay_us);
        ImGui::PlotLines("##frames", g.frame_ms, IM_ARRAYSIZE(g.frame_ms), g.frame_index, "present interval (ms)", 0.0f, 50.0f, ImVec2(-1, 60));
        ImGui::Separator();
        if (ImGui::Button("Click test")) {
            ++g.clicks;
            std::fprintf(stderr, "[ui] button clicked %d\n", g.clicks);
        }
        note_layout(0, "click");
        ImGui::SameLine();
        ImGui::Text("clicks: %d", g.clicks);
        if (ImGui::Checkbox("Checkbox", &g.check)) std::fprintf(stderr, "[ui] checkbox %s\n", g.check ? "on" : "off");
        note_layout(1, "checkbox");
        if (ImGui::SliderFloat("Slider", &g.slider, 0.0f, 1.0f)) std::fprintf(stderr, "[ui] slider %.2f\n", g.slider);
        note_layout(2, "slider");
        if (ImGui::InputText("Text", g.text, sizeof g.text)) std::fprintf(stderr, "[ui] text \"%s\"\n", g.text);
        note_layout(3, "text");
        ImGui::Checkbox("Load test window (2000 widgets)", &g.load);
        note_layout(4, "load");
        if (ImGui::Button("Open in-game menu (F2)") && !g.main_visible) recomp::open(g.game_menu);
        note_layout(5, "menu");
        ImGui::SameLine();
        if (ImGui::Button("wgpu object report")) report("now");
        note_layout(6, "report");
    }
    ImGui::End();
    if (g.load) {
        ImGui::SetNextWindowPos(ImVec2(static_cast<float>(width) * 0.5f, 16), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(420, static_cast<float>(height) * 0.8f), ImGuiCond_FirstUseEver);
        if (ImGui::Begin("Load test", &g.load)) {
            ImDrawList *dl = ImGui::GetWindowDrawList();
            for (int i = 0; i < 1000; ++i) {
                ImGui::Text("Row %04d  value %.3f", i, g.slider * static_cast<float>(i));
                const ImVec2 p = ImGui::GetItemRectMax();
                dl->AddRectFilled(ImVec2(p.x + 8, p.y - 10), ImVec2(p.x + 8 + g.slider * 120.0f, p.y - 2), IM_COL32(255, 120, 40, 200));
            }
        }
        ImGui::End();
    }
}

int resize_string(ImGuiInputTextCallbackData *data) {
    if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        std::string *s = static_cast<std::string *>(data->UserData);
        s->resize(static_cast<std::size_t>(data->BufTextLen));
        data->Buf = s->data();
    }
    return 0;
}

void close_path_entry() {
    g.path_open = false;
    ImGui::GetIO().ClearInputKeys();
}

// A path of any length: recomp-ui's own text rows hold 127 bytes, too few for real paths.
void draw_path_entry(std::uint32_t width) {
    const ImGuiIO &io = ImGui::GetIO();
    const float w = std::min(io.DisplaySize.x - 40.0f, 900.0f);
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(w, 0), ImGuiCond_Always);
    ImGui::SetNextWindowFocus();
    (void)width;
    if (ImGui::Begin("Disc image path", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize)) {
        ImGui::TextWrapped("Type or paste the full path of the PS2 disc image (.iso). You can also drop the file onto the window.");
        ImGui::SetNextItemWidth(-1.0f);
        if (g.path_focus) {
            ImGui::SetKeyboardFocusHere();
            g.path_focus = false;
        }
        if (g.path_buffer.capacity() < 260) g.path_buffer.reserve(260);
        const bool submitted = ImGui::InputText("##path", g.path_buffer.data(), g.path_buffer.capacity() + 1,
                                                ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackResize, resize_string, &g.path_buffer);
        bool use = submitted;
        if (ImGui::Button("Use this path")) use = true;
        ImGui::SameLine();
        const bool cancel = ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape);
        ImGui::SameLine();
        ImGui::TextDisabled("Enter to confirm, Esc to cancel");
        if (use) {
            std::string path = g.path_buffer.c_str();
            // pasted paths often come in quotes
            if (path.size() >= 2 && path.front() == '"' && path.back() == '"') path = path.substr(1, path.size() - 2);
            g.entered_path = path;
            g.action = Action::enter_path;
            close_path_entry();
        } else if (cancel) {
            std::fprintf(stderr, "[ui] path entry cancelled\n");
            close_path_entry();
        }
    }
    ImGui::End();
}

bool toast_visible() { return g.toast_until && SDL_GetTicks64() < g.toast_until; }

// ---- the settings, the same rows in both menus

bool is_setting(const char *key) {
    return !std::strcmp(key, kScale) || !std::strcmp(key, kWidescreen) || !std::strcmp(key, kFullscreen) || !std::strcmp(key, kVolume) ||
           !std::strcmp(key, kMute);
}

bool setting_enabled(const char *key) {
    if (!g.host.get || !g.host.set) return false;
    if (!std::strcmp(key, kScale)) return g.host.scale_lock.empty();
    if (!std::strcmp(key, kWidescreen)) return g.host.widescreen_lock.empty();
    return true;
}

bool settings_get(void *, const char *key, int *out) {
    const bool backdrop = !std::strcmp(key, recomp::key_menu_dim) || !std::strcmp(key, recomp::key_menu_opacity);
    if (!g.host.get || (!is_setting(key) && !backdrop)) return false;
    const Settings s = g.host.get();
    if (!std::strcmp(key, kScale)) *out = s.render_scale;
    else if (!std::strcmp(key, kWidescreen)) *out = s.widescreen;
    else if (!std::strcmp(key, kFullscreen)) *out = s.fullscreen;
    else if (!std::strcmp(key, kVolume)) *out = s.volume;
    else if (!std::strcmp(key, kMute)) *out = s.mute;
    else if (!std::strcmp(key, recomp::key_menu_dim)) *out = s.menu_dim;
    else *out = s.menu_opacity;
    return true;
}

bool settings_set(void *, const char *key, int value) {
    const bool backdrop = !std::strcmp(key, recomp::key_menu_dim) || !std::strcmp(key, recomp::key_menu_opacity);
    if (!g.host.get || !g.host.set || (!is_setting(key) && !backdrop)) return false;
    if (is_setting(key) && !setting_enabled(key)) return true;  // locked: the value stays
    Settings s = g.host.get();
    if (!std::strcmp(key, kScale)) s.render_scale = std::clamp(value, 1, 3);
    else if (!std::strcmp(key, kWidescreen)) s.widescreen = value != 0;
    else if (!std::strcmp(key, kFullscreen)) s.fullscreen = value != 0;
    else if (!std::strcmp(key, kVolume)) s.volume = std::clamp(value, 0, 100);
    else if (!std::strcmp(key, kMute)) s.mute = value != 0;
    else if (!std::strcmp(key, recomp::key_menu_dim)) s.menu_dim = std::clamp(value, 0, 100);
    else s.menu_opacity = std::clamp(value, 0, 100);
    g.host.set(s);
    return true;
}

// What the rows whose effect waits for a restart say now.
void refresh_settings_text() {
    const Settings s = g.host.get ? g.host.get() : Settings{};
    const char *scale = "Sharper 3D picture at a higher cost. 2x suits most graphics cards; 3x needs a fast one.";
    if (!g.host.scale_lock.empty()) scale = g.host.scale_lock.c_str();
    else if (s.render_scale != g.host.running_scale)
        scale = g.main_visible ? "Takes effect when the game starts: the program restarts once to apply it." : "Takes effect after you return to the main menu.";
    std::snprintf(g.scale_desc, sizeof g.scale_desc, "%s", scale);
    const char *wide = "A 16:9 picture, for games that offer it. The game reads it when it starts.";
    if (!g.host.widescreen_lock.empty()) wide = g.host.widescreen_lock.c_str();
    else if (!g.main_visible && s.widescreen != ps2::g_options.widescreen) wide = "Takes effect after you return to the main menu.";
    std::snprintf(g.widescreen_desc, sizeof g.widescreen_desc, "%s", wide);
}

// The settings rows, for either menu.
void settings_rows(recomp::Row *rows) {
    static const char *const scale_choices[] = {"1x (native)", "2x", "3x"};
    static const int scale_values[] = {1, 2, 3};
    rows[0] = {kScale, "Graphics", "Internal resolution", g.scale_desc, recomp::RowKind::choice};
    rows[0].minimum = 1;
    rows[0].choices = scale_choices;
    rows[0].choice_count = 3;
    rows[0].choice_values = scale_values;
    rows[1] = {kWidescreen, "Graphics", "Widescreen (16:9)", g.widescreen_desc, recomp::RowKind::toggle};
    rows[2] = {kFullscreen, "Graphics", "Fullscreen", "Fill the screen. F11 switches it too.", recomp::RowKind::toggle};
    rows[3] = {kVolume, "Audio", "Volume", "How loud the game is.", recomp::RowKind::number};
    rows[3].maximum = 100;
    rows[3].step = 5;
    rows[4] = {kMute, "Audio", "Mute", "Silence the game.", recomp::RowKind::toggle};
}
constexpr std::size_t kSettingsRows = 5;

recomp::Menu *current_menu() { return g.main_visible ? g.main_menu : g.game_menu; }

void overlay(void *pass, std::uint32_t width, std::uint32_t height, void *) {
    const std::uint64_t start = SDL_GetPerformanceCounter();
    if (g.last_frame) {
        g.frame_ms[g.frame_index] = static_cast<float>(static_cast<double>(start - g.last_frame) * 1000.0 / static_cast<double>(SDL_GetPerformanceFrequency()));
        g.frame_index = (g.frame_index + 1) % IM_ARRAYSIZE(g.frame_ms);
    }
    g.last_frame = start;
    if (g.toast_until && !toast_visible()) {
        g.toast_until = 0;
        recomp::set_toast(g.main_menu, nullptr, nullptr);
        recomp::set_toast(g.game_menu, nullptr, nullptr);
    }
    const bool menu = recomp::is_open(g.game_menu) || (g.main_visible && recomp::is_open(g.main_menu));
    if (!g.panel && !menu && !g.path_open && !toast_visible()) return;
    ImGui_ImplWGPU_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGuiIO &io = ImGui::GetIO();
    // the surface decides: ImGui's viewport and scissors must never reach past the render target
    if (io.DisplaySize.x > 0.0f && io.DisplaySize.y > 0.0f)
        io.DisplayFramebufferScale = ImVec2(static_cast<float>(width) / io.DisplaySize.x, static_cast<float>(height) / io.DisplaySize.y);
    ImGui::NewFrame();
    refresh_settings_text();
    if (g.panel) draw_panel(width, height);
    // the menu (or its toast) of the current screen
    recomp::draw(current_menu());
    if (g.path_open) draw_path_entry(width);
    ImGui::Render();
    ImGui_ImplWGPU_RenderDrawData(ImGui::GetDrawData(), static_cast<WGPURenderPassEncoder>(pass));
    const std::uint64_t ticks = SDL_GetPerformanceCounter() - start;
    g.overlay_ticks += ticks;
    ++g.overlay_frames;
    g.last_overlay_us = static_cast<double>(ticks) * 1e6 / static_cast<double>(SDL_GetPerformanceFrequency());
    if (start - g.overlay_log_at > 10 * SDL_GetPerformanceFrequency()) {
        if (g.overlay_log_at)
            std::fprintf(stderr, "[ui] overlay %.0f us/frame over %llu frames\n",
                         static_cast<double>(g.overlay_ticks) * 1e6 / static_cast<double>(SDL_GetPerformanceFrequency()) / static_cast<double>(g.overlay_frames),
                         static_cast<unsigned long long>(g.overlay_frames));
        g.overlay_log_at = start;
        g.overlay_ticks = g.overlay_frames = 0;
    }
}

void set_panel(bool visible) {
    if (visible == g.panel) return;
    g.panel = visible;
    // keys pressed while ImGui did not listen must not look held
    if (visible) ImGui::GetIO().ClearInputKeys();
    std::fprintf(stderr, "[ui] panel %s\n", visible ? "shown" : "hidden");
}

bool menu_key(recomp::Menu *menu, const SDL_Event &e) {
    using recomp::Input;
    const bool down = e.type == SDL_KEYDOWN;
    if (e.type != SDL_KEYDOWN && e.type != SDL_KEYUP) return false;
    Input in;
    switch (e.key.keysym.scancode) {
    case SDL_SCANCODE_UP: in = Input::up; break;
    case SDL_SCANCODE_DOWN: in = Input::down; break;
    case SDL_SCANCODE_LEFT: in = Input::left; break;
    case SDL_SCANCODE_RIGHT: in = Input::right; break;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER: in = Input::accept; break;
    case SDL_SCANCODE_ESCAPE:
    case SDL_SCANCODE_BACKSPACE: in = Input::back; break;
    case SDL_SCANCODE_F11: return false;  // the window's own key (fullscreen) works under the menu too
    default: return true;  // the open menu holds the keyboard
    }
    recomp::input(menu, in, down, e.key.repeat != 0);
    return true;
}

bool menu_button(recomp::Menu *menu, const SDL_Event &e) {
    using recomp::Input;
    if (e.type != SDL_CONTROLLERBUTTONDOWN && e.type != SDL_CONTROLLERBUTTONUP) return false;
    Input in;
    switch (e.cbutton.button) {
    case SDL_CONTROLLER_BUTTON_DPAD_UP: in = Input::up; break;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: in = Input::down; break;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: in = Input::left; break;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: in = Input::right; break;
    case SDL_CONTROLLER_BUTTON_A: in = Input::accept; break;
    case SDL_CONTROLLER_BUTTON_B: in = Input::back; break;
    default: return true;
    }
    recomp::input(menu, in, e.type == SDL_CONTROLLERBUTTONDOWN, false);
    return true;
}

bool is_pointer(const SDL_Event &e) {
    return e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP || e.type == SDL_MOUSEWHEEL;
}

// ---- the main menu

bool main_enabled(void *, const char *key) {
    if (!std::strcmp(key, kStart)) return g.main.can_play;
    if (!std::strcmp(key, kBrowse)) return g.main.native_dialog;
    if (is_setting(key)) return setting_enabled(key);
    return !std::strcmp(key, kPath) || !std::strcmp(key, kQuit);
}

bool main_value(void *, const char *key, char *out, std::size_t size) {
    const char *v = nullptr;
    if (!std::strcmp(key, kDisc)) v = g.main.disc_name.c_str();
    else if (!std::strcmp(key, kMods)) v = "Later milestone";
    else if (!std::strcmp(key, kAboutGame)) v = g.app.title.c_str();
    else if (!std::strcmp(key, kAboutId)) v = g.id_value.c_str();
    else if (!std::strcmp(key, kAboutVersion)) v = g.app.version.c_str();
    else if (!std::strcmp(key, kAboutStorage)) v = g.app.storage.rfind("Portable", 0) == 0 ? "Portable" : "User folder";
    else if (!std::strcmp(key, kAboutLicenses)) v = "Open source";
    if (!v) return false;
    std::snprintf(out, size, "%s", v);
    return true;
}

bool main_action(void *, const char *key) {
    if (!std::strcmp(key, kStart)) {
        if (!g.main.can_play) return false;
        g.action = Action::play;
        return true;
    }
    if (!std::strcmp(key, kBrowse)) {
        g.action = Action::browse;
        return true;
    }
    if (!std::strcmp(key, kPath)) {
        open_path_entry(g.path_buffer);
        return true;
    }
    if (!std::strcmp(key, kQuit)) {
        if (!recomp::confirm(g.main_menu, kQuit, "Press again to quit")) return false;
        g.action = Action::quit;
        return true;
    }
    return false;
}

// The main menu never closes while it is the screen: Esc on its top level asks to quit instead.
void main_visibility(void *, bool open) {
    if (open || !g.main_visible) return;
    const std::uint64_t now = SDL_GetTicks64();
    if (g.quit_armed && now - g.quit_armed < 3000) {
        g.quit_armed = 0;
        g.action = Action::quit;
        recomp::open(g.main_menu);
        return;
    }
    g.quit_armed = now;
    recomp::open(g.main_menu);
    recomp::set_status(g.main_menu, "Press Esc again to quit");
}

void refresh_main_text() {
    std::snprintf(g.start_desc, sizeof g.start_desc, "%s", g.main.can_play ? "Start the game with the disc image below." : g.main.start_hint.c_str());
    std::snprintf(g.disc_desc, sizeof g.disc_desc, "%s", g.main.disc_message.c_str());
    std::snprintf(g.browse_desc, sizeof g.browse_desc, "%s",
                  g.main.native_dialog ? "Pick the disc image in your system's file dialog. You can also drop the file onto this window."
                                       : "No file dialog in this build: enter the path or drop the file onto this window.");
    std::snprintf(g.storage_desc, sizeof g.storage_desc, "%s", g.app.storage.c_str());
    g.id_value = g.app.game_id + (g.app.region.empty() ? "" : " (" + g.app.region + ")");
}

void create_main_menu() {
    refresh_main_text();
    static const char *const licenses_desc = "Dear ImGui (MIT), recomp-ui (MIT), SDL2 (zlib), wgpu-native (MIT / Apache-2.0), nlohmann/json (MIT), "
                                             "Native File Dialog Extended (zlib). No game data is part of this program.";
    static const char *const play_path_desc = "Type or paste the path of the disc image.";
    static const char *const mods_desc = "Placeholder. Mod support arrives in a later milestone.";
    static const char *const quit_desc = "Close the program. Press twice.";
    // the descriptions that change point at strings kept in g
    static recomp::Row rows[6 + kSettingsRows + 6];
    std::size_t n = 0;
    rows[n++] = {kStart, "Play", "Start game", g.start_desc, recomp::RowKind::action};
    rows[n++] = {kDisc, "Play", "Disc image", g.disc_desc, recomp::RowKind::info};
    rows[n++] = {kBrowse, "Play", "Choose disc image...", g.browse_desc, recomp::RowKind::action};
    rows[n++] = {kPath, "Play", "Enter path...", play_path_desc, recomp::RowKind::action};
    settings_rows(rows + n);
    n += kSettingsRows;
    rows[n++] = {kMods, "Mods", "Mods", mods_desc, recomp::RowKind::info};
    rows[n++] = {kAboutGame, "About", "Game", nullptr, recomp::RowKind::info};
    rows[n++] = {kAboutId, "About", "Game ID", nullptr, recomp::RowKind::info};
    rows[n++] = {kAboutVersion, "About", "Version", nullptr, recomp::RowKind::info};
    rows[n++] = {kAboutStorage, "About", "Saved in", g.storage_desc, recomp::RowKind::info};
    rows[n++] = {kAboutLicenses, "About", "Licenses", licenses_desc, recomp::RowKind::info};
    rows[n++] = {kQuit, "Exit", "Quit", quit_desc, recomp::RowKind::action};
    recomp::Hooks hooks;
    hooks.enabled = main_enabled;
    hooks.value = main_value;
    hooks.get_int = settings_get;
    hooks.set_int = settings_set;
    hooks.action = main_action;
    hooks.visibility = main_visibility;
    const std::string subtitle = g.app.subtitle.empty() ? g.app.game_id : g.app.subtitle;
    refresh_settings_text();
    g.main_menu = recomp::create_menu({g.app.title.c_str(), subtitle.c_str(), g.app.theme.c_str()}, rows, n, hooks);
}

// ---- the in-game menu

bool game_enabled(void *, const char *key) {
    if (is_setting(key)) return setting_enabled(key);
    return std::strcmp(key, kReturnUnsaved) != 0 || g.return_failed;
}

bool game_action(void *, const char *key) {
    if (!std::strcmp(key, recomp::key_return_to_menu)) {
        g.action = Action::return_to_menu;
        return true;
    }
    if (!std::strcmp(key, recomp::key_quit)) {
        g.action = Action::quit;
        return true;
    }
    if (!std::strcmp(key, kReturnUnsaved)) {
        if (!recomp::confirm(g.game_menu, kReturnUnsaved, "Press again: unsaved progress is lost")) return false;
        g.action = Action::return_without_saving;
        return true;
    }
    return false;
}

// the open in-game menu holds the game: it pauses the emulation and Resume (or closing it) goes on
void game_visibility(void *, bool open) {
    if (open) ps2::request_pause(ps2::pause_menu);
    else ps2::resume(ps2::pause_menu);
}

void create_game_menu() {
    static recomp::Row extra[kSettingsRows + 1];
    settings_rows(extra);
    extra[kSettingsRows] = {kReturnUnsaved, "System", "Return without saving",
                            "Only after a failed save: go back to the main menu without the latest memory card changes.", recomp::RowKind::action};
    recomp::Hooks hooks;
    hooks.enabled = game_enabled;
    hooks.action = game_action;
    hooks.visibility = game_visibility;
    hooks.get_int = settings_get;
    hooks.set_int = settings_set;
    refresh_settings_text();
    g.game_menu = recomp::create_game_menu({g.app.title.c_str(), "Paused", g.app.theme.c_str()}, extra, kSettingsRows + 1, hooks);
}

}

namespace detail {
SDL_Window *window() { return g.window; }
}

bool init(SDL_Window *window, const Options &options) {
    if (g.active) return true;
    if (!ps2::gpu_handles(g.gpu)) {
        std::fprintf(stderr, "[ui] no WebGPU surface, running without UI\n");
        return false;
    }
    report("before UI");
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;  // the program keeps its own configuration, nothing next to the exe
    io.LogFilename = nullptr;
    ImGui::StyleColorsDark();
    if (!ImGui_ImplSDL2_InitForOther(window)) {
        ImGui::DestroyContext();
        return false;
    }
    ImGui_ImplWGPU_InitInfo info;
    info.Device = static_cast<WGPUDevice>(g.gpu.device);
    info.NumFramesInFlight = 3;
    info.RenderTargetFormat = static_cast<WGPUTextureFormat>(g.gpu.surface_format);
    if (!ImGui_ImplWGPU_Init(&info)) {
        ImGui_ImplSDL2_Shutdown();
        ImGui::DestroyContext();
        return false;
    }
    g.window = window;
    g.debug = options.debug_panel;
    create_game_menu();
    g.active = true;
    g.panel = options.debug_panel && options.start_visible;
    ps2::set_present_overlay(overlay, nullptr);
    std::fprintf(stderr, "[ui] ready: Dear ImGui %s over %s, %s; F2 in-game menu%s\n", IMGUI_VERSION, backend_name(g.gpu.backend), format_name(g.gpu.surface_format),
                 g.debug ? ", F1 debug panel" : "");
    return true;
}

void shutdown() {
    if (!g.active) return;
    ps2::set_present_overlay(nullptr, nullptr);
    g.main_visible = false;
    recomp::destroy(g.main_menu);
    recomp::destroy(g.game_menu);
    g.main_menu = g.game_menu = nullptr;
    ImGui_ImplWGPU_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    g.active = false;
    report("after UI shutdown");
}

bool active() { return g.active; }

bool handle_event(const SDL_Event &e) {
    if (!g.active) return false;
    // PS2_UI_TRACE=1 prints the input events the UI sees (input tests)
#ifdef PS2_TEST_HOOKS
    static const bool trace = std::getenv("PS2_UI_TRACE") != nullptr;
#else
    static const bool trace = false;
#endif
    if (trace) {
        if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
            std::fprintf(stderr, "[ui] trace mouse button %d %s at %d,%d window %u\n", e.button.button, e.type == SDL_MOUSEBUTTONDOWN ? "down" : "up", e.button.x, e.button.y, e.button.windowID);
        else if (e.type == SDL_KEYDOWN || e.type == SDL_KEYUP)
            std::fprintf(stderr, "[ui] trace key %s %s\n", SDL_GetScancodeName(e.key.keysym.scancode), e.type == SDL_KEYDOWN ? "down" : "up");
        else if (e.type == SDL_TEXTINPUT)
            std::fprintf(stderr, "[ui] trace text \"%s\"\n", e.text.text);
    }
    // the path dialog takes everything that is input, F11 aside
    if (g.path_open) {
        if (e.type == SDL_KEYDOWN && e.key.keysym.scancode == SDL_SCANCODE_F11) return false;
        ImGui_ImplSDL2_ProcessEvent(&e);
        return e.type == SDL_KEYDOWN || e.type == SDL_KEYUP || e.type == SDL_TEXTINPUT || e.type == SDL_TEXTEDITING || is_pointer(e) ||
               e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP;
    }
    if (e.type == SDL_KEYDOWN && !e.key.repeat) {
        if (e.key.keysym.scancode == SDL_SCANCODE_F1 && g.debug) {
            set_panel(!g.panel);
            return true;
        }
        if (e.key.keysym.scancode == SDL_SCANCODE_F2 && !g.main_visible) {
            if (recomp::is_open(g.game_menu)) recomp::close(g.game_menu);
            else recomp::open(g.game_menu);
            return true;
        }
    }
    recomp::Menu *menu = g.main_visible ? g.main_menu : (recomp::is_open(g.game_menu) ? g.game_menu : nullptr);
    if (menu) {
        if (menu_key(menu, e) || menu_button(menu, e)) return true;
        // the mouse works the open menu through ImGui (its rows are ImGui selectables)
        if (is_pointer(e)) {
            ImGui_ImplSDL2_ProcessEvent(&e);
            return true;
        }
        if (e.type == SDL_TEXTINPUT) return true;
    }
    if (!g.panel) return false;
    ImGui_ImplSDL2_ProcessEvent(&e);
    const ImGuiIO &io = ImGui::GetIO();
    switch (e.type) {
    case SDL_KEYDOWN:
    case SDL_KEYUP:
    case SDL_TEXTINPUT: return io.WantCaptureKeyboard;
    case SDL_MOUSEMOTION:
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
    case SDL_MOUSEWHEEL: return io.WantCaptureMouse;
    default: return false;
    }
}

bool captures_keyboard() {
    return g.active && (g.main_visible || g.path_open || recomp::is_open(g.game_menu) || (g.panel && ImGui::GetIO().WantCaptureKeyboard));
}

bool captures_pads() { return g.active && (g.main_visible || g.path_open || recomp::is_open(g.game_menu)); }

void set_app_info(const AppInfo &info) {
    g.app = info;
    refresh_main_text();
    // the in-game menu was made at init with the default title: make it again with the game's
    if (g.game_menu && !recomp::is_open(g.game_menu)) {
        recomp::destroy(g.game_menu);
        g.game_menu = nullptr;
        create_game_menu();
        if (g.host.get) {
            const Settings s = g.host.get();
            recomp::set_backdrop(g.game_menu, s.menu_dim, s.menu_opacity);
        }
    }
}

void set_settings_host(SettingsHost host) {
    g.host = std::move(host);
    if (g.host.get) {
        const Settings s = g.host.get();
        recomp::set_backdrop(g.game_menu, s.menu_dim, s.menu_opacity);
    }
}

void show_main_menu() {
    if (!g.active) return;
    if (!g.main_menu) create_main_menu();
    if (!g.main_menu) return;
    g.main_visible = true;
    recomp::open(g.main_menu);
    // the menu is the whole screen: no dimming of a game picture behind it is needed
    std::fprintf(stderr, "[ui] main menu shown\n");
}

void hide_main_menu() {
    if (!g.main_visible) return;
    g.main_visible = false;
    recomp::close(g.main_menu);
    close_path_entry();
    std::fprintf(stderr, "[ui] main menu hidden\n");
}

bool main_menu_visible() { return g.main_visible; }

void update_main_menu(const MainMenuState &state) {
    g.main = state;
    refresh_main_text();
}

Action take_action() {
    const Action a = g.action;
    g.action = Action::none;
    return a;
}

std::string take_path() { return std::move(g.entered_path); }

void open_path_entry(const std::string &initial) {
    if (!g.active) return;
    g.path_buffer = initial;
    g.path_open = true;
    g.path_focus = true;
    ImGui::GetIO().ClearInputKeys();
}

void notify(const std::string &title, const std::string &body, int ms) {
    recomp::Menu *menu = current_menu();
    if (!menu) return;
    recomp::set_toast(menu, title.c_str(), body.c_str());
    g.toast_until = SDL_GetTicks64() + static_cast<std::uint64_t>(std::max(ms, 500));
}

void report_return_failed(const std::string &message) {
    g.return_failed = true;
    recomp::set_status(g.game_menu, "Memory card not saved");
    notify("The memory card could not be saved", message + "\nTry again, or choose \"Return without saving\".", 10000);
}

void close_game_menu() { recomp::close(g.game_menu); }

}
