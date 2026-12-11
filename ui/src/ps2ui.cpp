#include "ps2ui/ps2ui.hpp"

#include "recomp_adapter.hpp"

#include "ps2/system.hpp"

#include <SDL.h>
#include <imgui.h>
#include <imgui_impl_sdl2.h>
#include <imgui_impl_wgpu.h>
#include <webgpu/webgpu.h>
#include <webgpu/wgpu.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace ps2ui {
namespace {

struct State {
    bool active = false;
    bool panel = false;  // the M1 prototype panel
    bool load = false;   // a window with many widgets, as a heavier load
    SDL_Window *window = nullptr;
    ps2::GpuHandles gpu;
    // what the overlay costs on the presenting thread
    std::uint64_t overlay_ticks = 0, overlay_frames = 0, overlay_log_at = 0;
    double last_overlay_us = 0.0;
    float frame_ms[240] = {};
    int frame_index = 0;
    std::uint64_t last_frame = 0;
    // interaction checks
    int clicks = 0;
    bool check = false;
    float slider = 0.5f;
    char text[64] = "";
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
    if (ImGui::Begin("ps2ui - M1 prototype (F1)", &g.panel)) {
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
        if (ImGui::Button("Open recomp-ui menu (F2)")) recomp::open_menu();
        note_layout(5, "menu");
        ImGui::SameLine();
        if (ImGui::Button("wgpu object report")) report("now");
        note_layout(6, "report");
        ImGui::TextDisabled("The game keeps running; pausing comes with M2.");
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

void overlay(void *pass, std::uint32_t width, std::uint32_t height, void *) {
    const std::uint64_t start = SDL_GetPerformanceCounter();
    if (g.last_frame) {
        g.frame_ms[g.frame_index] = static_cast<float>(static_cast<double>(start - g.last_frame) * 1000.0 / static_cast<double>(SDL_GetPerformanceFrequency()));
        g.frame_index = (g.frame_index + 1) % IM_ARRAYSIZE(g.frame_ms);
    }
    g.last_frame = start;
    if (!g.panel && !recomp::menu_open()) return;
    ImGui_ImplWGPU_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGuiIO &io = ImGui::GetIO();
    // the surface decides: ImGui's viewport and scissors must never reach past the render target
    if (io.DisplaySize.x > 0.0f && io.DisplaySize.y > 0.0f)
        io.DisplayFramebufferScale = ImVec2(static_cast<float>(width) / io.DisplaySize.x, static_cast<float>(height) / io.DisplaySize.y);
    ImGui::NewFrame();
    if (g.panel) draw_panel(width, height);
    recomp::draw_menu();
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

bool menu_key(const SDL_Event &e) {
    using recomp::Input;
    const bool down = e.type == SDL_KEYDOWN;
    if (e.type != SDL_KEYDOWN && e.type != SDL_KEYUP) return false;
    Input in;
    switch (e.key.keysym.scancode) {
    case SDL_SCANCODE_UP: in = Input::up; break;
    case SDL_SCANCODE_DOWN: in = Input::down; break;
    case SDL_SCANCODE_LEFT: in = Input::left; break;
    case SDL_SCANCODE_RIGHT: in = Input::right; break;
    case SDL_SCANCODE_RETURN: in = Input::accept; break;
    case SDL_SCANCODE_ESCAPE:
    case SDL_SCANCODE_BACKSPACE: in = Input::back; break;
    case SDL_SCANCODE_F11: return false;  // the window's own key (fullscreen) works under the menu too
    default: return true;  // the open menu holds the keyboard
    }
    recomp::menu_input(in, down, e.key.repeat != 0);
    return true;
}

bool menu_button(const SDL_Event &e) {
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
    recomp::menu_input(in, e.type == SDL_CONTROLLERBUTTONDOWN, false);
    return true;
}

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
    io.IniFilename = nullptr;  // settings belong to the configuration milestone, not next to the exe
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
    // the open menu holds the game: it pauses the emulation and Resume (or closing it) goes on
    recomp::create_menu({"PS2 Recomp", "Paused - settings have no effect yet"}, [](bool open) {
        if (open) ps2::request_pause(ps2::pause_menu);
        else ps2::resume(ps2::pause_menu);
    });
    g.window = window;
    g.active = true;
    g.panel = options.start_visible;
    ps2::set_present_overlay(overlay, nullptr);
    std::fprintf(stderr, "[ui] ready: Dear ImGui %s over %s, %s; F1 panel, F2 recomp-ui menu\n", IMGUI_VERSION, backend_name(g.gpu.backend), format_name(g.gpu.surface_format));
    return true;
}

void shutdown() {
    if (!g.active) return;
    ps2::set_present_overlay(nullptr, nullptr);
    recomp::destroy_menu();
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
    static const bool trace = std::getenv("PS2_UI_TRACE") != nullptr;
    if (trace) {
        if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
            std::fprintf(stderr, "[ui] trace mouse button %d %s at %d,%d window %u\n", e.button.button, e.type == SDL_MOUSEBUTTONDOWN ? "down" : "up", e.button.x, e.button.y, e.button.windowID);
        else if (e.type == SDL_KEYDOWN || e.type == SDL_KEYUP)
            std::fprintf(stderr, "[ui] trace key %s %s\n", SDL_GetScancodeName(e.key.keysym.scancode), e.type == SDL_KEYDOWN ? "down" : "up");
        else if (e.type == SDL_TEXTINPUT)
            std::fprintf(stderr, "[ui] trace text \"%s\"\n", e.text.text);
    }
    if (e.type == SDL_KEYDOWN && !e.key.repeat) {
        if (e.key.keysym.scancode == SDL_SCANCODE_F1) {
            set_panel(!g.panel);
            return true;
        }
        if (e.key.keysym.scancode == SDL_SCANCODE_F2) {
            if (recomp::menu_open()) recomp::close_menu();
            else recomp::open_menu();
            return true;
        }
    }
    if (recomp::menu_open() && (menu_key(e) || menu_button(e))) return true;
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

bool captures_keyboard() { return g.active && (recomp::menu_open() || (g.panel && ImGui::GetIO().WantCaptureKeyboard)); }

bool captures_pads() { return g.active && recomp::menu_open(); }

}
