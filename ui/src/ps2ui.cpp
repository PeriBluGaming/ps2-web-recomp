#include "ps2ui/ps2ui.hpp"

#include "recomp_adapter.hpp"
#include "recomp_view.hpp"
#include "theme_file.hpp"

#include "ps2/files.hpp"
#include "file_browser.hpp"
#include "ps2/system.hpp"

#include <SDL.h>
#include <imgui.h>
#include <imgui_impl_sdl2.h>
#include <imgui_impl_wgpu.h>
#include <stb_image.h>
#include <webgpu/webgpu.h>
#include <webgpu/wgpu.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace ps2ui {
namespace fonts {
// Inter, built into the program (ui/cmake/embed_fonts.cmake)
extern const unsigned char regular[], semibold[];
extern const std::size_t regular_size, semibold_size;
}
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
constexpr const char *kVsync = "settings.vsync";
constexpr const char *kEffects = "settings.effects";
constexpr const char *kAudioDevice = "settings.audio_device";
constexpr const char *kMenuTheme = "settings.menu_theme";
constexpr const char *kDeadLeft = "settings.deadzone_left";
constexpr const char *kDeadRight = "settings.deadzone_right";
constexpr const char *kRumble = "settings.rumble";
constexpr const char *kKeyRow = "input.key.";
constexpr const char *kPadRow = "input.pad.";
constexpr const char *kResetKeys = "input.reset_keyboard";
constexpr const char *kResetPad = "input.reset_controller";
constexpr int kMaxKeyRows = 32, kMaxPadRows = 16;
constexpr std::uint64_t kBindWait = 8000;  // ms a Controls row waits for its key or button
constexpr const char *kMods = "main.mods";  // the Mods page without mods: what to do
constexpr const char *kModRow = "mods.mod.";
constexpr const char *kModsOpen = "mods.open";
constexpr const char *kModsLeftOut = "mods.left_out";
constexpr const char *kAboutGame = "main.about.game";
constexpr const char *kAboutId = "main.about.id";
constexpr const char *kAboutVersion = "main.about.version";
constexpr const char *kAboutStorage = "main.about.storage";
constexpr const char *kAboutLicenses = "main.about.licenses";
constexpr const char *kQuit = "main.quit";
constexpr const char *kReturnUnsaved = "system.return_unsaved";
constexpr const char *kSaveRow = "states.save.";
constexpr const char *kLoadRow = "states.load.";
constexpr int kMaxSlots = 10;
constexpr const char *kCheatRow = "cheats.cheat.";
constexpr const char *kCheatsNone = "cheats.none";
constexpr const char *kCheatsOpen = "cheats.open";

struct State {
    bool active = false;
    bool panel = false;  // the M1 debug panel (F1, only with Options::debug_panel)
    bool debug = false;
    bool load = false;   // a window with many widgets, as a heavier load
    SDL_Window *window = nullptr;
    float font_scale = 0.0f;  // the scale the fonts were built for; 0: not yet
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
    char scale_desc[384] = "", widescreen_desc[384] = "", effects_label[96] = "", effects_desc[384] = "";
    // the output device row's choices (the first is the default) and the names they stand for
    std::vector<std::string> device_labels{"System default"}, device_names{""};
    std::vector<const char *> device_choices;
    // the look: the game's theme files, its pictures, and the console theme the menus use now
    theme::Look look;
    std::string theme_name = "ps2";
    std::vector<std::string> theme_names, theme_labels;  // the theme row: "" (the game's) first
    std::vector<const char *> theme_choices;
    struct Image {
        WGPUTexture texture = nullptr;
        WGPUTextureView view = nullptr;
        int width = 0, height = 0;
        std::string path;
    } background, logo;
    // the Controls pages: their rows' keys and labels (label and current binding)
    InputHost input;
    char key_ids[kMaxKeyRows][24] = {}, pad_ids[kMaxPadRows][24] = {};
    char key_labels[kMaxKeyRows][160] = {}, pad_labels[kMaxPadRows][160] = {};
    int bind_kind = 0;  // 1: a keyboard row waits for a key, 2: a controller row for a button
    int bind_row = 0;
    std::uint64_t bind_since = 0;
    // the Mods page: the host, and its rows' keys and texts (kept while a menu points at them)
    ModsHost mods;
    std::vector<std::string> mod_ids, mod_descs;
    std::string mods_none_desc, mods_open_desc, mods_left_out_desc, mods_left_out_value;
    // the in-game menu's Cheats page, like the Mods page
    ModsHost cheats;
    std::vector<std::string> cheat_ids, cheat_descs;
    std::string cheats_none_desc, cheats_open_desc;
    // the in-game menu's Save states page: the host, and its rows' keys and labels (slot 0: quick)
    SaveStatesHost states;
    char save_ids[kMaxSlots + 1][24] = {}, load_ids[kMaxSlots + 1][24] = {};
    char save_labels[kMaxSlots + 1][96] = {}, load_labels[kMaxSlots + 1][96] = {};
    bool slot_used[kMaxSlots + 1] = {};
    std::string quick_save_desc, quick_load_desc;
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

// ---- the look: console theme, colours and pictures (theme.ini, ui/README.md)

void release(State::Image &image) {
    if (image.view) wgpuTextureViewRelease(image.view);
    if (image.texture) wgpuTextureRelease(image.texture);
    image = {};
}

// A PNG as a texture ImGui can draw. Pictures are the player's or the build's files: PNG only, at
// most 32 MB and 8192 pixels a side.
bool load_image(const std::string &path, State::Image &out, std::string &error) {
    std::vector<std::uint8_t> bytes;
    if (!ps2::files::read_all(path, bytes, 32u << 20, &error)) return false;
    int w = 0, h = 0, n = 0;
    if (!stbi_info_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &n)) {
        error = std::string("not a PNG picture (") + stbi_failure_reason() + ")";
        return false;
    }
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192) {
        error = "larger than 8192 pixels";
        return false;
    }
    unsigned char *pixels = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &n, 4);
    if (!pixels) {
        error = stbi_failure_reason();
        return false;
    }
    WGPUTextureDescriptor desc = {};
    desc.dimension = WGPUTextureDimension_2D;
    desc.size = {static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h), 1};
    desc.sampleCount = 1;
    desc.mipLevelCount = 1;
    desc.format = WGPUTextureFormat_RGBA8Unorm;
    desc.usage = WGPUTextureUsage_CopyDst | WGPUTextureUsage_TextureBinding;
    out.texture = wgpuDeviceCreateTexture(static_cast<WGPUDevice>(g.gpu.device), &desc);
    WGPUTexelCopyTextureInfo dst = {};
    dst.texture = out.texture;
    dst.aspect = WGPUTextureAspect_All;
    WGPUTexelCopyBufferLayout layout = {};
    layout.bytesPerRow = static_cast<std::uint32_t>(w) * 4;
    layout.rowsPerImage = static_cast<std::uint32_t>(h);
    wgpuQueueWriteTexture(static_cast<WGPUQueue>(g.gpu.queue), &dst, pixels, static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4, &layout, &desc.size);
    stbi_image_free(pixels);
    out.view = wgpuTextureCreateView(out.texture, nullptr);
    out.width = w;
    out.height = h;
    out.path = path;
    return true;
}

// Loads a picture once: ImGui keeps a binding per texture view, so a view is never replaced.
void use_image(const std::string &path, State::Image &image, const char *what) {
    if (path == image.path || !image.path.empty()) return;
    if (path.empty()) return;
    std::string error;
    if (load_image(path, image, error)) std::fprintf(stderr, "[ui] theme %s %dx%d: %s\n", what, image.width, image.height, path.c_str());
    else std::fprintf(stderr, "[ui] theme %s not used: %s: %s\n", what, path.c_str(), error.c_str());
}

// The main menu's backdrop over the background picture: the theme's, or a default.
void main_backdrop() {
    const int dim = g.look.background_dim >= 0 ? g.look.background_dim : (g.background.view ? 45 : 60);
    recomp::set_backdrop(g.main_menu, dim, g.look.menu_opacity >= 0 ? g.look.menu_opacity : 100);
}

// The console theme and the colours both menus use now: the game's own look, or the console
// theme the player chose (its plain colours; the pictures stay).
void apply_look() {
    const std::string choice = g.host.get ? g.host.get().menu_theme : std::string();
    const bool own = choice.empty();
    g.theme_name = own ? (g.look.base.empty() ? (g.app.theme.empty() ? "ps2" : g.app.theme) : g.look.base) : choice;
    recomp::set_theme(g.main_menu, g.theme_name.c_str());
    recomp::set_theme(g.game_menu, g.theme_name.c_str());
    const int colors = recomp::set_color_overrides(own ? g.look.colors.c_str() : "");
    std::fprintf(stderr, "[ui] menu theme %s%s, %d colours\n", g.theme_name.c_str(), own ? " (the game's)" : "", colors);
}

void load_look(const std::vector<std::string> &files) {
    g.look = theme::load(files);
    for (const std::string &f : g.look.files) std::fprintf(stderr, "[ui] theme file %s\n", f.c_str());
    for (const std::string &p : g.look.problems) std::fprintf(stderr, "[ui] theme: %s\n", p.c_str());
    use_image(g.look.background, g.background, "background");
    use_image(g.look.logo, g.logo, "logo");
    apply_look();
    main_backdrop();
}

ImTextureID texture_id(const State::Image &image) { return static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(image.view)); }

// Behind the main menu: the background picture, filling the window (cut to fit, never stretched).
void draw_background() {
    if (!g.background.view) return;
    const ImVec2 d = ImGui::GetIO().DisplaySize;
    const float scale = std::max(d.x / static_cast<float>(g.background.width), d.y / static_cast<float>(g.background.height));
    const float w = static_cast<float>(g.background.width) * scale, h = static_cast<float>(g.background.height) * scale;
    const ImVec2 p0((d.x - w) * 0.5f, (d.y - h) * 0.5f);
    ImGui::GetBackgroundDrawList()->AddImage(texture_id(g.background), p0, ImVec2(p0.x + w, p0.y + h));
}

// The logo beside the main menu, in the room left of its panel; without room there is none.
void draw_logo() {
    if (!g.logo.view) return;
    const ImVec2 d = ImGui::GetIO().DisplaySize;
    const float s = recomp::view_scale(d.x, d.y);
    const float margin = 24.0f * s;
    const float side = recomp::view_panel(d.x, d.y).x;
    if (side < 120.0f * s) return;
    const float box_w = side - margin * 1.5f, box_h = d.y * 0.4f;
    const float scale = std::min(box_w / static_cast<float>(g.logo.width), box_h / static_cast<float>(g.logo.height));
    const float w = static_cast<float>(g.logo.width) * scale, h = static_cast<float>(g.logo.height) * scale;
    const ImVec2 p0((side - w) * 0.5f, margin + 8.0f * s);
    ImGui::GetBackgroundDrawList()->AddImage(texture_id(g.logo), p0, ImVec2(p0.x + w, p0.y + h));
}

// The menus' fonts at the menu's scale. ImGui 1.91 bakes sizes into its atlas, so a new scale
// builds the atlas again and the WebGPU backend uploads it with the next frame.
void load_fonts(float s) {
    ImGuiIO &io = ImGui::GetIO();
    io.Fonts->Clear();
    static const ImWchar ranges[] = {0x0020, 0x00FF, 0x0100, 0x017F, 0x2000, 0x206F, 0x2190, 0x21FF, 0};
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;  // the bytes are the program's own
    config.OversampleH = 2;
    config.OversampleV = 1;
    const auto add = [&](const unsigned char *data, std::size_t size, float px) {
        return io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char *>(data), static_cast<int>(size), px, &config, ranges);
    };
    recomp::ViewFonts f;
    f.body = add(fonts::regular, fonts::regular_size, 17.0f * s);  // first: ImGui's default font
    f.strong = add(fonts::semibold, fonts::semibold_size, 17.0f * s);
    f.title = add(fonts::semibold, fonts::semibold_size, 22.0f * s);
    f.small = add(fonts::regular, fonts::regular_size, 14.0f * s);
    if (!f.body || !f.strong || !f.title || !f.small) {
        std::fprintf(stderr, "[ui] menu font not usable, ImGui's own font instead\n");
        io.Fonts->Clear();
        io.Fonts->AddFontDefault();
        f = {};
    }
    recomp::set_view_fonts(f);
    ImGui_ImplWGPU_InvalidateDeviceObjects();
    g.font_scale = s;
}

// ---- the settings, the same rows in both menus

bool is_setting(const char *key) {
    return !std::strcmp(key, kScale) || !std::strcmp(key, kWidescreen) || !std::strcmp(key, kFullscreen) || !std::strcmp(key, kVolume) ||
           !std::strcmp(key, kMute) || !std::strcmp(key, kVsync) || !std::strcmp(key, kEffects) || !std::strcmp(key, kAudioDevice) || !std::strcmp(key, kMenuTheme) || !std::strcmp(key, kDeadLeft) || !std::strcmp(key, kDeadRight) || !std::strcmp(key, kRumble);
}

bool setting_enabled(const char *key) {
    if (!g.host.get || !g.host.set) return false;
    if (!std::strcmp(key, kScale)) return g.host.scale_lock.empty();
    if (!std::strcmp(key, kWidescreen)) return g.host.widescreen_lock.empty();
    if (!std::strcmp(key, kEffects)) return !g.host.effects_name.empty();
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
    else if (!std::strcmp(key, kVsync)) *out = s.vsync;
    else if (!std::strcmp(key, kEffects)) *out = s.effects;
    else if (!std::strcmp(key, kMenuTheme)) {
        const auto it = std::find(g.theme_names.begin(), g.theme_names.end(), s.menu_theme);
        *out = it == g.theme_names.end() ? 0 : static_cast<int>(it - g.theme_names.begin());
    }
    else if (!std::strcmp(key, kAudioDevice)) {
        const auto it = std::find(g.device_names.begin(), g.device_names.end(), s.audio_device);
        *out = it == g.device_names.end() ? 0 : static_cast<int>(it - g.device_names.begin());
    }
    else if (!std::strcmp(key, kDeadLeft)) *out = s.deadzone_left;
    else if (!std::strcmp(key, kDeadRight)) *out = s.deadzone_right;
    else if (!std::strcmp(key, kRumble)) *out = s.rumble;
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
    else if (!std::strcmp(key, kVsync)) s.vsync = value != 0;
    else if (!std::strcmp(key, kEffects)) s.effects = std::clamp(value, 0, 2);
    else if (!std::strcmp(key, kMenuTheme)) s.menu_theme = g.theme_names[static_cast<std::size_t>(std::clamp(value, 0, static_cast<int>(g.theme_names.size()) - 1))];
    else if (!std::strcmp(key, kAudioDevice)) s.audio_device = g.device_names[static_cast<std::size_t>(std::clamp(value, 0, static_cast<int>(g.device_names.size()) - 1))];
    else if (!std::strcmp(key, kDeadLeft)) s.deadzone_left = std::clamp(value, 0, 50);
    else if (!std::strcmp(key, kDeadRight)) s.deadzone_right = std::clamp(value, 0, 50);
    else if (!std::strcmp(key, kRumble)) s.rumble = std::clamp(value, 0, 100);
    else if (!std::strcmp(key, recomp::key_menu_dim)) s.menu_dim = std::clamp(value, 0, 100);
    else s.menu_opacity = std::clamp(value, 0, 100);
    g.host.set(s);
    if (!std::strcmp(key, kMenuTheme)) apply_look();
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
    std::snprintf(g.effects_label, sizeof g.effects_label, "%s", g.host.effects_name.empty() ? "Picture effects" : g.host.effects_name.c_str());
    const std::string effects = g.host.effects_name.empty() ? std::string("This game has no effects to change.")
                                                            : g.host.effects_description + (g.host.effects_description.empty() ? "" : " ") + "Original is how the game looks; Reduced halves them.";
    std::snprintf(g.effects_desc, sizeof g.effects_desc, "%s", effects.c_str());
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
    rows[3] = {kVsync, "Graphics", "VSync", "Wait for the display's refresh: no tearing, a little more delay.", recomp::RowKind::toggle};
    static const char *const effects_choices[] = {"Original", "Reduced", "Off"};
    rows[4] = {kEffects, "Graphics", g.effects_label, g.effects_desc, recomp::RowKind::choice};
    rows[4].choices = effects_choices;
    rows[4].choice_count = 3;
    rows[5] = {kVolume, "Audio", "Volume", "How loud the game is.", recomp::RowKind::number};
    rows[5].maximum = 100;
    rows[5].step = 5;
    rows[6] = {kMute, "Audio", "Mute", "Silence the game.", recomp::RowKind::toggle};
    // made once per list: a menu made earlier still points at them
    if (g.device_choices.size() != g.device_labels.size())
        for (const std::string &label : g.device_labels) g.device_choices.push_back(label.c_str());
    rows[7] = {kAudioDevice, "Audio", "Output device", "Where the sound plays. Switches at once.", recomp::RowKind::choice};
    rows[7].choices = g.device_choices.data();
    rows[7].choice_count = g.device_choices.size();
    if (g.theme_choices.empty()) {
        g.theme_names = {""};
        g.theme_labels = {"Game"};
        for (const theme::Choice &c : theme::choices()) g.theme_names.push_back(c.name), g.theme_labels.push_back(c.label);
        for (const std::string &label : g.theme_labels) g.theme_choices.push_back(label.c_str());
    }
    rows[8] = {kMenuTheme, "Graphics", "Menu theme", "The menus' colours: the game's own, or a console's.", recomp::RowKind::choice};
    rows[8].choices = g.theme_choices.data();
    rows[8].choice_count = g.theme_choices.size();
}
constexpr std::size_t kSettingsRows = 9;

recomp::Menu *current_menu() { return g.main_visible ? g.main_menu : g.game_menu; }

// ---- the Controls pages, the same rows in both menus

bool is_pointer(const SDL_Event &e);

int key_rows() { return std::min(static_cast<int>(g.input.key_labels.size()), kMaxKeyRows); }
int pad_rows() { return std::min(static_cast<int>(g.input.pad_labels.size()), kMaxPadRows); }

// The row a Controls key names, or -1.
int input_row(const char *key, const char *prefix, int rows) {
    const std::size_t n = std::strlen(prefix);
    if (std::strncmp(key, prefix, n)) return -1;
    const int row = std::atoi(key + n);
    return row >= 0 && row < rows ? row : -1;
}

// the rows' labels: the controls' names (their keys are the rows' values, controls_value)
void refresh_input_text() {
    for (int i = 0; i < key_rows(); ++i) std::snprintf(g.key_labels[i], sizeof g.key_labels[i], "%s", g.input.key_labels[i].c_str());
    for (int i = 0; i < pad_rows(); ++i) std::snprintf(g.pad_labels[i], sizeof g.pad_labels[i], "%s", g.input.pad_labels[i].c_str());
}

// What a Controls row is bound to: "Y", "Left Shift", "A"; false: not a Controls row.
bool controls_value(const char *key, char *out, std::size_t size) {
    int row = input_row(key, kKeyRow, key_rows());
    if (row >= 0) {
        std::snprintf(out, size, "%s", g.input.key_text ? g.input.key_text(row).c_str() : "");
        return true;
    }
    if ((row = input_row(key, kPadRow, pad_rows())) >= 0) {
        std::snprintf(out, size, "%s", g.input.pad_text ? g.input.pad_text(row).c_str() : "");
        return true;
    }
    return false;
}

void controls_rows(std::vector<recomp::Row> &rows) {
    static const char *const key_desc = "Enter: press the new key. Delete: clear it.";
    static const char *const pad_desc = "Enter: press the new button or trigger. Delete: clear it.";
    refresh_input_text();
    for (int i = 0; i < key_rows(); ++i) {
        std::snprintf(g.key_ids[i], sizeof g.key_ids[i], "%s%d", kKeyRow, i);
        rows.push_back({g.key_ids[i], "Controls/Keyboard", g.key_labels[i], key_desc, recomp::RowKind::action});
    }
    if (key_rows())
        rows.push_back({kResetKeys, "Controls/Keyboard", "Reset keyboard", "Every key back to its default. Press twice.", recomp::RowKind::action});
    for (int i = 0; i < pad_rows(); ++i) {
        std::snprintf(g.pad_ids[i], sizeof g.pad_ids[i], "%s%d", kPadRow, i);
        rows.push_back({g.pad_ids[i], "Controls/Controller", g.pad_labels[i], pad_desc, recomp::RowKind::action});
    }
    if (pad_rows())
        rows.push_back({kResetPad, "Controls/Controller", "Reset controller", "Every button back to its default. Press twice.", recomp::RowKind::action});
    recomp::Row dead_left{kDeadLeft, "Controls", "Left stick deadzone", "Stick travel the game ignores, in percent.", recomp::RowKind::number};
    dead_left.maximum = 50;
    dead_left.step = 5;
    recomp::Row dead_right = dead_left;
    dead_right.key = kDeadRight;
    dead_right.label = "Right stick deadzone";
    recomp::Row rumble{kRumble, "Controls", "Vibration", "How strongly the controller vibrates, in percent.", recomp::RowKind::number};
    rumble.maximum = 100;
    rumble.step = 10;
    rows.push_back(dead_left);
    rows.push_back(dead_right);
    rows.push_back(rumble);
}

bool controls_enabled(const char *key, bool &enabled) {
    if (!std::strcmp(key, kResetKeys) || input_row(key, kKeyRow, key_rows()) >= 0) return enabled = g.input.bind_key != nullptr, true;
    if (!std::strcmp(key, kResetPad) || input_row(key, kPadRow, pad_rows()) >= 0) return enabled = g.input.bind_pad != nullptr, true;
    return false;
}

void start_binding(int kind, int row) {
    g.bind_kind = kind;
    g.bind_row = row;
    g.bind_since = SDL_GetTicks64();
    const std::string &label = kind == 1 ? g.input.key_labels[row] : g.input.pad_labels[row];
    const std::string title = (kind == 1 ? "Press a key for " : "Press a controller button for ") + label;
    recomp::set_toast(current_menu(), title.c_str(), "Esc keeps the current one, Delete clears it.");
    g.toast_until = g.bind_since + kBindWait + 1000;
    std::fprintf(stderr, "[ui] binding %s row %d\n", kind == 1 ? "key" : "controller", row);
}

void end_binding(const std::string &title, const std::string &body) {
    g.bind_kind = 0;
    std::fprintf(stderr, "[ui] binding done: %s%s%s\n", title.c_str(), body.empty() ? "" : " - ", body.c_str());
    notify(title, body, 4000);
}

std::string bind_label(int kind, int row) { return kind == 1 ? g.input.key_labels[row] : g.input.pad_labels[row]; }
std::string bind_text(int kind, int row) {
    const auto &text = kind == 1 ? g.input.key_text : g.input.pad_text;
    return bind_label(kind, row) + ": " + (text ? text(row) : std::string());
}

void clear_binding(int kind, int row) {
    if (kind == 1 && g.input.clear_key) g.input.clear_key(row);
    if (kind == 2 && g.input.clear_pad) g.input.clear_pad(row);
}

// While a row waits for its input, every key, button and click belongs to it.
bool binding_event(const SDL_Event &e) {
    const int kind = g.bind_kind, row = g.bind_row;
    if (e.type == SDL_KEYDOWN) {
        if (e.key.repeat) return true;
        const SDL_Scancode sc = e.key.keysym.scancode;
        if (sc == SDL_SCANCODE_ESCAPE) {
            end_binding("Nothing changed", bind_text(kind, row));
            return true;
        }
        if (sc == SDL_SCANCODE_DELETE) {
            clear_binding(kind, row);
            end_binding(bind_text(kind, row), "");
            return true;
        }
        if (kind != 1) return true;  // a controller row waits for the controller
        if (sc == SDL_SCANCODE_F1 || sc == SDL_SCANCODE_F2 || sc == SDL_SCANCODE_F11 || (g.input.key_reserved && g.input.key_reserved(sc))) {
            const std::string title = std::string(SDL_GetKeyName(SDL_GetKeyFromScancode(sc))) + " is kept for the program";
            recomp::set_toast(current_menu(), title.c_str(), "Press another key. Esc keeps the current one.");
            g.bind_since = SDL_GetTicks64();
            g.toast_until = g.bind_since + kBindWait + 1000;
            return true;
        }
        const std::string note = g.input.bind_key(row, sc);
        end_binding(bind_text(kind, row), note);
        return true;
    }
    if (e.type == SDL_CONTROLLERBUTTONDOWN) {
        if (kind == 1) {
            if (e.cbutton.button == SDL_CONTROLLER_BUTTON_B) end_binding("Nothing changed", bind_text(kind, row));
            return true;
        }
        const std::string note = g.input.bind_pad(row, e.cbutton.button);
        end_binding(bind_text(kind, row), note);
        return true;
    }
    if (e.type == SDL_CONTROLLERAXISMOTION) {
        const bool trigger = e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT || e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
        if (kind == 2 && trigger && e.caxis.value > 16000) {
            const std::string note = g.input.bind_pad(row, InputHost::kTriggerInput + e.caxis.axis);
            end_binding(bind_text(kind, row), note);
        }
        return true;
    }
    return e.type == SDL_KEYUP || e.type == SDL_TEXTINPUT || e.type == SDL_TEXTEDITING || e.type == SDL_CONTROLLERBUTTONUP || is_pointer(e);
}

// Actions of the Controls rows, in either menu. True: the key was one of them.
bool controls_action(recomp::Menu *menu, const char *key, bool &done) {
    int row = input_row(key, kKeyRow, key_rows());
    if (row >= 0) {
        if ((done = g.input.bind_key != nullptr)) start_binding(1, row);
        return true;
    }
    row = input_row(key, kPadRow, pad_rows());
    if (row >= 0) {
        if ((done = g.input.bind_pad != nullptr)) start_binding(2, row);
        return true;
    }
    const bool keys = !std::strcmp(key, kResetKeys), pad = !std::strcmp(key, kResetPad);
    if (!keys && !pad) return false;
    done = false;
    if (!recomp::confirm(menu, key, "Press again to reset")) return true;
    if (keys && g.input.reset_keyboard) g.input.reset_keyboard();
    if (pad && g.input.reset_controller) g.input.reset_controller();
    notify(keys ? "Keyboard reset" : "Controller reset", "Every control is back to its default.", 4000);
    done = true;
    return true;
}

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
    if (!g.panel && !menu && !g.path_open && !browser::is_open() && !toast_visible()) return;
    int window_w = 0, window_h = 0;
    SDL_GetWindowSize(g.window, &window_w, &window_h);
    if (window_w > 0 && window_h > 0) {
        const float s = recomp::view_scale(static_cast<float>(window_w), static_cast<float>(window_h));
        if (s != g.font_scale) load_fonts(s);
    }
    ImGui_ImplWGPU_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGuiIO &io = ImGui::GetIO();
    // the surface decides: ImGui's viewport and scissors must never reach past the render target
    if (io.DisplaySize.x > 0.0f && io.DisplaySize.y > 0.0f)
        io.DisplayFramebufferScale = ImVec2(static_cast<float>(width) / io.DisplaySize.x, static_cast<float>(height) / io.DisplaySize.y);
    ImGui::NewFrame();
    refresh_settings_text();
    refresh_input_text();
    if (g.bind_kind && SDL_GetTicks64() - g.bind_since > kBindWait) end_binding("Nothing changed", bind_text(g.bind_kind, g.bind_row));
    if (g.panel) draw_panel(width, height);
    // the menu (or its toast) of the current screen; on the main menu the theme's pictures: the
    // background under recomp-ui's backdrop, the logo over it (both behind the menu's panel)
    if (g.main_visible && recomp::is_open(g.main_menu)) draw_background();
    recomp::draw(current_menu());
    if (g.main_visible && recomp::is_open(g.main_menu)) draw_logo();
    if (g.path_open) draw_path_entry(width);
    if (browser::is_open()) {
        if (std::string chosen; browser::draw(chosen)) {
            g.entered_path = chosen;
            g.action = Action::enter_path;
        }
    }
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

// ---- the Mods page

// The mod a row's key names, or -1.
int mod_row(const char *key) {
    const std::size_t n = std::strlen(kModRow);
    if (std::strncmp(key, kModRow, n)) return -1;
    const int row = std::atoi(key + n);
    return row >= 0 && row < static_cast<int>(g.mods.mods.size()) ? row : -1;
}

void mods_rows(std::vector<recomp::Row> &rows) {
    g.mod_ids.clear();
    g.mod_descs.clear();
    g.mod_ids.reserve(g.mods.mods.size());
    g.mod_descs.reserve(g.mods.mods.size());
    for (std::size_t i = 0; i < g.mods.mods.size(); ++i) {
        g.mod_ids.push_back(kModRow + std::to_string(i));
        g.mod_descs.push_back(g.mods.mods[i].description);
    }
    for (std::size_t i = 0; i < g.mods.mods.size(); ++i)
        rows.push_back({g.mod_ids[i].c_str(), "Mods", g.mods.mods[i].name.c_str(), g.mod_descs[i].c_str(),
                        g.mods.mods[i].usable ? recomp::RowKind::toggle : recomp::RowKind::info});
    if (g.mods.mods.empty()) {
        g.mods_none_desc = "Put PCSX2 patch files (.pnach) for this game into the mods folder" +
                           (g.mods.folder.empty() ? std::string(".") : ": " + g.mods.folder) +
                           ". Each [section] of a file becomes a switch here.";
        rows.push_back({kMods, "Mods", "No mods found", g.mods_none_desc.c_str(), recomp::RowKind::info});
    }
    if (!g.mods.problems.empty()) {
        g.mods_left_out_desc.clear();
        for (const std::string &p : g.mods.problems) g.mods_left_out_desc += (g.mods_left_out_desc.empty() ? "" : " ") + p + ".";
        g.mods_left_out_value = std::to_string(g.mods.problems.size()) + (g.mods.problems.size() == 1 ? " file" : " files");
        rows.push_back({kModsLeftOut, "Mods", "Left out", g.mods_left_out_desc.c_str(), recomp::RowKind::info});
    }
    if (g.mods.open_folder) {
        g.mods_open_desc = "Opens " + (g.mods.folder.empty() ? std::string("the mods folder") : g.mods.folder) +
                           ". Mods there are read when the program starts; a change takes effect when the game starts.";
        rows.push_back({kModsOpen, "Mods", "Open mods folder", g.mods_open_desc.c_str(), recomp::RowKind::action});
    }
}

bool mods_get(const char *key, int *out) {
    const int row = mod_row(key);
    if (row < 0) return false;
    *out = g.mods.enabled && g.mods.enabled(g.mods.mods[static_cast<std::size_t>(row)].id) ? 1 : 0;
    return true;
}

bool mods_set(const char *key, int value) {
    const int row = mod_row(key);
    if (row < 0) return false;
    const ModInfo &m = g.mods.mods[static_cast<std::size_t>(row)];
    if (m.usable && g.mods.set) g.mods.set(m.id, value != 0);
    return true;
}

bool mods_enabled(const char *key, bool &enabled) {
    // a mod that cannot be switched is an info row, kept selectable so its description can be read
    if (const int row = mod_row(key); row >= 0) return enabled = !g.mods.mods[static_cast<std::size_t>(row)].usable || g.mods.set != nullptr, true;
    if (!std::strcmp(key, kModsOpen)) return enabled = g.mods.open_folder != nullptr, true;
    if (!std::strcmp(key, kMods) || !std::strcmp(key, kModsLeftOut)) return enabled = true, true;
    return false;
}

bool main_get(void *context, const char *key, int *out) { return mods_get(key, out) || settings_get(context, key, out); }
bool main_set(void *context, const char *key, int value) { return mods_set(key, value) || settings_set(context, key, value); }

// ---- the main menu

bool main_enabled(void *, const char *key) {
    if (bool enabled; mods_enabled(key, enabled)) return enabled;
    if (!std::strcmp(key, kStart)) return g.main.can_play;
    if (!std::strcmp(key, kBrowse)) return true;  // the system's dialog, or the UI's own browser
    if (is_setting(key)) return setting_enabled(key);
    if (bool enabled; controls_enabled(key, enabled)) return enabled;
    return !std::strcmp(key, kPath) || !std::strcmp(key, kQuit);
}

bool main_value(void *, const char *key, char *out, std::size_t size) {
    if (controls_value(key, out, size)) return true;
    const char *v = nullptr;
    if (!std::strcmp(key, kDisc)) v = g.main.disc_name.c_str();
    else if (!std::strcmp(key, kModsLeftOut)) v = g.mods_left_out_value.c_str();
    else if (const int row = mod_row(key); row >= 0 && !g.mods.mods[static_cast<std::size_t>(row)].usable) v = "Needs rebuild";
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
    if (bool done; controls_action(g.main_menu, key, done)) return done;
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
    if (!std::strcmp(key, kModsOpen)) {
        if (g.mods.open_folder) g.mods.open_folder();
        return g.mods.open_folder != nullptr;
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
                                       : "Pick the disc image in a list of folders, with the keyboard, mouse or controller. You can also drop the file onto this window.");
    std::snprintf(g.storage_desc, sizeof g.storage_desc, "%s", g.app.storage.c_str());
    g.id_value = g.app.game_id + (g.app.region.empty() ? "" : " (" + g.app.region + ")");
}

void create_main_menu() {
    refresh_main_text();
    static const char *const licenses_desc = "Dear ImGui (MIT), recomp-ui (MIT), SDL2 (zlib), wgpu-native (MIT / Apache-2.0), nlohmann/json (MIT), "
                                             "Native File Dialog Extended (zlib), stb_image (public domain / MIT), Inter (SIL OFL 1.1). No game data is part of this program.";
    static const char *const play_path_desc = "Type or paste the path of the disc image.";
    static const char *const quit_desc = "Close the program. Press twice.";
    // the descriptions that change point at strings kept in g; the menu copies the rows
    std::vector<recomp::Row> rows;
    rows.push_back({kStart, "Play", "Start game", g.start_desc, recomp::RowKind::action});
    rows.push_back({kDisc, "Play", "Disc image", g.disc_desc, recomp::RowKind::info});
    rows.push_back({kBrowse, "Play", "Choose disc image...", g.browse_desc, recomp::RowKind::action});
    rows.push_back({kPath, "Play", "Enter path...", play_path_desc, recomp::RowKind::action});
    rows.resize(rows.size() + kSettingsRows);
    settings_rows(rows.data() + rows.size() - kSettingsRows);
    controls_rows(rows);
    mods_rows(rows);
    rows.push_back({kAboutGame, "About", "Game", nullptr, recomp::RowKind::info});
    rows.push_back({kAboutId, "About", "Game ID", nullptr, recomp::RowKind::info});
    rows.push_back({kAboutVersion, "About", "Version", nullptr, recomp::RowKind::info});
    rows.push_back({kAboutStorage, "About", "Saved in", g.storage_desc, recomp::RowKind::info});
    rows.push_back({kAboutLicenses, "About", "Licenses", licenses_desc, recomp::RowKind::info});
    rows.push_back({kQuit, "Exit", "Quit", quit_desc, recomp::RowKind::action});
    recomp::Hooks hooks;
    hooks.enabled = main_enabled;
    hooks.value = main_value;
    hooks.get_int = main_get;
    hooks.set_int = main_set;
    hooks.action = main_action;
    hooks.visibility = main_visibility;
    const std::string subtitle = g.app.subtitle.empty() ? g.app.game_id : g.app.subtitle;
    refresh_settings_text();
    g.main_menu = recomp::create_menu({g.app.title.c_str(), subtitle.c_str(), g.theme_name.c_str()}, rows.data(), rows.size(), hooks);
    main_backdrop();
}

// ---- the in-game menu

int slot_rows() { return g.states.save ? std::min(g.states.slots, kMaxSlots) + 1 : 0; }

// The slot a Save states key names, or -1.
int state_row(const char *key, const char *prefix) {
    const std::size_t n = std::strlen(prefix);
    if (std::strncmp(key, prefix, n)) return -1;
    const int slot = std::atoi(key + n);
    return slot >= 0 && slot < slot_rows() ? slot : -1;
}

// The rows' labels: the slot and when it was saved. Asks the host (the disk), so only when the
// menu opens and after a save.
void refresh_state_text() {
    for (int i = 0; i < slot_rows(); ++i) {
        const std::string when = g.states.when ? g.states.when(i) : std::string();
        g.slot_used[i] = !when.empty();
        char name[32];
        if (i == 0) std::snprintf(name, sizeof name, "Quick slot");
        else std::snprintf(name, sizeof name, "Slot %d", i);
        std::snprintf(g.save_labels[i], sizeof g.save_labels[i], "%s  \xC2\xB7  %s", name, when.empty() ? "empty" : when.c_str());
        std::snprintf(g.load_labels[i], sizeof g.load_labels[i], "%s", g.save_labels[i]);
    }
}

void state_rows(std::vector<recomp::Row> &rows) {
    static const char *const save_desc = "Keep this moment of the game in this slot. Press twice to overwrite a saved one.";
    static const char *const load_desc = "Go back to the moment kept in this slot. Press twice: progress since then is lost.";
    if (!slot_rows()) return;
    const std::string keys = g.states.quick_keys.empty() ? std::string() : " (" + g.states.quick_keys + " in the game)";
    g.quick_save_desc = "The slot the quick keys use" + keys + ". Press twice to overwrite.";
    g.quick_load_desc = "Go back to the quick slot's moment" + keys + ". Press twice: progress since then is lost.";
    refresh_state_text();
    for (int i = 0; i < slot_rows(); ++i) {
        std::snprintf(g.save_ids[i], sizeof g.save_ids[i], "%s%d", kSaveRow, i);
        rows.push_back({g.save_ids[i], "Save states/Save", g.save_labels[i], i == 0 ? g.quick_save_desc.c_str() : save_desc, recomp::RowKind::action});
    }
    for (int i = 0; i < slot_rows(); ++i) {
        std::snprintf(g.load_ids[i], sizeof g.load_ids[i], "%s%d", kLoadRow, i);
        rows.push_back({g.load_ids[i], "Save states/Load", g.load_labels[i], i == 0 ? g.quick_load_desc.c_str() : load_desc, recomp::RowKind::action});
    }
}

// ---- the Cheats page

int cheat_row(const char *key) {
    const std::size_t n = std::strlen(kCheatRow);
    if (std::strncmp(key, kCheatRow, n)) return -1;
    const int row = std::atoi(key + n);
    return row >= 0 && row < static_cast<int>(g.cheats.mods.size()) ? row : -1;
}

void cheat_rows(std::vector<recomp::Row> &rows) {
    if (!g.cheats.set) return;
    g.cheat_ids.clear();
    g.cheat_descs.clear();
    for (std::size_t i = 0; i < g.cheats.mods.size(); ++i) {
        g.cheat_ids.push_back(kCheatRow + std::to_string(i));
        g.cheat_descs.push_back(g.cheats.mods[i].description);
    }
    for (std::size_t i = 0; i < g.cheats.mods.size(); ++i)
        rows.push_back({g.cheat_ids[i].c_str(), "Cheats", g.cheats.mods[i].name.c_str(), g.cheat_descs[i].c_str(),
                        g.cheats.mods[i].usable ? recomp::RowKind::toggle : recomp::RowKind::info});
    if (g.cheats.mods.empty()) {
        g.cheats_none_desc = "Put PCSX2 cheat files (.pnach) for this game into the cheats folder" +
                             (g.cheats.folder.empty() ? std::string(".") : ": " + g.cheats.folder) +
                             ". Each [section] of a file becomes a switch here.";
        rows.push_back({kCheatsNone, "Cheats", "No cheats found", g.cheats_none_desc.c_str(), recomp::RowKind::info});
    }
    if (g.cheats.open_folder) {
        g.cheats_open_desc = "Opens " + (g.cheats.folder.empty() ? std::string("the cheats folder") : g.cheats.folder) +
                             ". Cheats there are read when the game starts.";
        rows.push_back({kCheatsOpen, "Cheats", "Open cheats folder", g.cheats_open_desc.c_str(), recomp::RowKind::action});
    }
}

// true: a Cheats row
bool cheats_get(const char *key, int *out) {
    const int row = cheat_row(key);
    if (row < 0) return false;
    *out = g.cheats.enabled && g.cheats.enabled(g.cheats.mods[static_cast<std::size_t>(row)].id) ? 1 : 0;
    return true;
}

bool cheats_set(const char *key, int value) {
    const int row = cheat_row(key);
    if (row < 0) return false;
    const ModInfo &m = g.cheats.mods[static_cast<std::size_t>(row)];
    if (m.usable && g.cheats.set) g.cheats.set(m.id, value != 0);
    return true;
}

bool cheats_value(const char *key, char *out, std::size_t size) {
    const int row = cheat_row(key);
    if (row < 0 || g.cheats.mods[static_cast<std::size_t>(row)].usable) return false;
    std::snprintf(out, size, "%s", "Needs rebuild");
    return true;
}

bool game_get(void *context, const char *key, int *out) { return cheats_get(key, out) || settings_get(context, key, out); }
bool game_set(void *context, const char *key, int value) { return cheats_set(key, value) || settings_set(context, key, value); }

// true: a Save states row (done: what to tell the menu)
bool state_action(const char *key, bool &done) {
    if (const int slot = state_row(key, kSaveRow); slot >= 0) {
        done = false;
        if (g.slot_used[slot] && !recomp::confirm(g.game_menu, key, "Press again to overwrite")) return true;
        std::fprintf(stderr, "[ui] save state slot %d\n", slot);
        g.states.save(slot);
        recomp::close(g.game_menu);
        done = true;
        return true;
    }
    if (const int slot = state_row(key, kLoadRow); slot >= 0) {
        done = false;
        if (!g.slot_used[slot] || !recomp::confirm(g.game_menu, key, "Press again: progress since then is lost")) return true;
        std::fprintf(stderr, "[ui] load state slot %d\n", slot);
        g.states.load(slot);
        recomp::close(g.game_menu);
        done = true;
        return true;
    }
    return false;
}

bool game_enabled(void *, const char *key) {
    if (const int slot = state_row(key, kLoadRow); slot >= 0) return g.slot_used[slot];
    if (is_setting(key)) return setting_enabled(key);
    if (bool enabled; controls_enabled(key, enabled)) return enabled;
    return std::strcmp(key, kReturnUnsaved) != 0 || g.return_failed;
}

bool game_action(void *, const char *key) {
    if (bool done; controls_action(g.game_menu, key, done)) return done;
    if (bool done; state_action(key, done)) return done;
    if (!std::strcmp(key, kCheatsOpen)) {
        if (g.cheats.open_folder) g.cheats.open_folder();
        return g.cheats.open_folder != nullptr;
    }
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

bool game_value(void *, const char *key, char *out, std::size_t size) { return cheats_value(key, out, size) || controls_value(key, out, size); }

// the open in-game menu holds the game: it pauses the emulation and Resume (or closing it) goes on
void game_visibility(void *, bool open) {
    if (open) refresh_state_text();
    if (open) ps2::request_pause(ps2::pause_menu);
    else ps2::resume(ps2::pause_menu);
}

void create_game_menu() {
    std::vector<recomp::Row> extra;
    state_rows(extra);
    cheat_rows(extra);
    extra.resize(extra.size() + kSettingsRows);
    settings_rows(extra.data() + extra.size() - kSettingsRows);
    controls_rows(extra);
    extra.push_back({kReturnUnsaved, "System", "Return without saving",
                     "Only after a failed save: go back to the main menu without the latest memory card changes.", recomp::RowKind::action});
    recomp::Hooks hooks;
    hooks.enabled = game_enabled;
    hooks.value = game_value;
    hooks.action = game_action;
    hooks.visibility = game_visibility;
    hooks.get_int = game_get;
    hooks.set_int = game_set;
    refresh_settings_text();
    g.game_menu = recomp::create_game_menu({g.app.title.c_str(), "Paused", g.theme_name.c_str()}, extra.data(), extra.size(), hooks);
}

// The menus again, with the rows they show now: the in-game menu at once (unless it is open),
// the main menu when it is next shown.
void rebuild_menus() {
    if (g.game_menu && !recomp::is_open(g.game_menu)) {
        recomp::destroy(g.game_menu);
        g.game_menu = nullptr;
        create_game_menu();
        if (g.host.get) {
            const Settings s = g.host.get();
            recomp::set_backdrop(g.game_menu, s.menu_dim, s.menu_opacity);
        }
    }
    if (g.main_menu && !g.main_visible) {
        recomp::destroy(g.main_menu);
        g.main_menu = nullptr;
    }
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
    release(g.background);
    release(g.logo);
    ImGui_ImplSDL2_Shutdown();
    recomp::set_view_fonts({});
    ImGui::DestroyContext();
    g.font_scale = 0.0f;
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
    if (g.bind_kind) return binding_event(e);
    // the file browser takes everything that is input, F11 aside; the mouse works it through ImGui
    if (browser::is_open()) {
        if (is_pointer(e)) {
            ImGui_ImplSDL2_ProcessEvent(&e);
            return true;
        }
        return browser::handle_event(e);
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
    // Select and Start together open or close the in-game menu, for a controller without a keyboard
    // (Steam Deck): whichever comes second toggles it
    if (e.type == SDL_CONTROLLERBUTTONDOWN && !g.main_visible &&
        (e.cbutton.button == SDL_CONTROLLER_BUTTON_BACK || e.cbutton.button == SDL_CONTROLLER_BUTTON_START)) {
        const auto other = e.cbutton.button == SDL_CONTROLLER_BUTTON_BACK ? SDL_CONTROLLER_BUTTON_START : SDL_CONTROLLER_BUTTON_BACK;
        if (SDL_GameController *pad = SDL_GameControllerFromInstanceID(e.cbutton.which); pad && SDL_GameControllerGetButton(pad, other)) {
            if (recomp::is_open(g.game_menu)) recomp::close(g.game_menu);
            else recomp::open(g.game_menu);
            return true;
        }
    }
    recomp::Menu *menu = g.main_visible ? g.main_menu : (recomp::is_open(g.game_menu) ? g.game_menu : nullptr);
    if (menu) {
        // Delete clears the binding of the Controls row the selection is on
        if (e.type == SDL_KEYDOWN && e.key.keysym.scancode == SDL_SCANCODE_DELETE && !e.key.repeat) {
            if (const char *key = recomp::selected_key(menu)) {
                const int k = input_row(key, kKeyRow, key_rows()), p = input_row(key, kPadRow, pad_rows());
                if (k >= 0 || p >= 0) {
                    clear_binding(k >= 0 ? 1 : 2, k >= 0 ? k : p);
                    notify(bind_text(k >= 0 ? 1 : 2, k >= 0 ? k : p), "", 3000);
                    return true;
                }
            }
        }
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
    return g.active && (g.main_visible || g.path_open || browser::is_open() || recomp::is_open(g.game_menu) || (g.panel && ImGui::GetIO().WantCaptureKeyboard));
}

bool captures_pads() { return g.active && (g.main_visible || g.path_open || browser::is_open() || recomp::is_open(g.game_menu)); }

void set_app_info(const AppInfo &info) {
    g.app = info;
    refresh_main_text();
    load_look(info.theme_files);
    // the in-game menu was made at init with the default title: make it again with the game's
    rebuild_menus();
}

void set_input_host(InputHost host) {
    g.input = std::move(host);
    g.bind_kind = 0;
    rebuild_menus();
}

bool binding() { return g.bind_kind != 0; }

void set_mods_host(ModsHost host) {
    if (g.main_visible) {
        std::fprintf(stderr, "[ui] mods: the list cannot change while the main menu is shown\n");
        return;
    }
    g.mods = std::move(host);
    rebuild_menus();
}

void set_cheats_host(ModsHost host) {
    g.cheats = std::move(host);
    rebuild_menus();
}

void set_save_states_host(SaveStatesHost host) {
    g.states = std::move(host);
    rebuild_menus();
}

void set_settings_host(SettingsHost host) {
    g.host = std::move(host);
    // the output devices offered: the default, those connected now, and the saved one if it is not
    std::vector<std::string> labels{"System default"}, names{""};
    for (const std::string &d : g.host.audio_devices) labels.push_back(d), names.push_back(d);
    const std::string saved = g.host.get ? g.host.get().audio_device : std::string();
    if (!saved.empty() && std::find(names.begin(), names.end(), saved) == names.end()) {
        labels.push_back(saved + " (not connected)");
        names.push_back(saved);
    }
    // the menus point at the choices: change them only while both can be made again
    const bool busy = (g.main_menu && g.main_visible) || recomp::is_open(g.game_menu);
    if (names != g.device_names && !busy) {
        recomp::destroy(g.main_menu);
        g.main_menu = nullptr;
        const bool had_game = g.game_menu != nullptr;
        recomp::destroy(g.game_menu);
        g.game_menu = nullptr;
        g.device_labels = std::move(labels);
        g.device_names = std::move(names);
        g.device_choices.clear();
        if (had_game) create_game_menu();
    }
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

void open_file_browser(const std::string &folder) {
    if (!g.active) return;
    browser::open(folder);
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
