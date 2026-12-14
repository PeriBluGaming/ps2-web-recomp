#include "window.hpp"

#include "ps2/diag.hpp"
#include "ps2/system.hpp"

#ifdef _WIN32
// main() is the runner's own, SDL2main is not linked
#define SDL_MAIN_HANDLED
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#include <unistd.h>
#endif
#include <SDL.h>
#include <SDL_syswm.h>
#ifdef PS2_UI
#include "ps2ui/ps2ui.hpp"
#endif
#ifdef __APPLE__
#include <SDL_metal.h>
#include <mach/mach.h>
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

enum Button : std::uint16_t {
    kSelect = 1u << 0, kL3 = 1u << 1, kR3 = 1u << 2, kStart = 1u << 3,
    kUp = 1u << 4, kRight = 1u << 5, kDown = 1u << 6, kLeft = 1u << 7,
    kL2 = 1u << 8, kR2 = 1u << 9, kL1 = 1u << 10, kR1 = 1u << 11,
    kTriangle = 1u << 12, kCircle = 1u << 13, kCross = 1u << 14, kSquare = 1u << 15,
};

// What keys and controller inputs do on the pad (input_map.hpp); control c is button bit c.
input::Map g_input = input::defaults();

SDL_Window *g_window = nullptr;
SDL_Renderer *g_renderer = nullptr;
SDL_Texture *g_texture = nullptr;
std::atomic<SDL_AudioDeviceID> g_audio{0};
// guards the sound ring between the emulation and the audio device's thread (the device can change)
std::mutex g_ring_lock;
std::string g_audio_device;  // the player's output device by name, "" for the system's default
// the keyboard drives the first controller port along with the first game controller, a second one is player 2
SDL_GameController *g_pads[2] = {};
std::uint32_t g_tex_w = 0, g_tex_h = 0;
std::uint64_t g_last = 0;
std::vector<std::uint32_t> g_pixels;
bool g_gpu_present = false;
// lifecycle: the main menu (UI builds) runs before the game in the same window
bool g_in_menu = false;
bool g_close_requested = false;
bool g_to_menu = false;  // the game ended because the player asked for the main menu
int g_windowed_w = 0, g_windowed_h = 0;
std::string g_dropped;
std::function<void(bool)> g_before_quit, g_after_quit;

bool create_renderer() {
    g_renderer = SDL_CreateRenderer(g_window, -1, SDL_RENDERER_ACCELERATED);
    if (!g_renderer) g_renderer = SDL_CreateRenderer(g_window, -1, SDL_RENDERER_SOFTWARE);
    if (!g_renderer) {
        std::fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return false;
    }
    return true;
}

bool attach_gpu() {
    if (std::getenv("PS2_SDL_RENDERER")) return false;
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(g_window, &info)) return false;
    ps2::WindowTarget target;
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(g_window, &w, &h);
    target.width = static_cast<std::uint32_t>(w);
    target.height = static_cast<std::uint32_t>(h);
#ifdef __APPLE__
    if (info.subsystem == SDL_SYSWM_COCOA) {
        SDL_MetalView view = SDL_Metal_CreateView(g_window);
        if (!view) return false;
        target.kind = ps2::WindowTarget::Metal;
        target.surface = SDL_Metal_GetLayer(view);
        SDL_Metal_GetDrawableSize(g_window, &w, &h);
        target.width = static_cast<std::uint32_t>(w);
        target.height = static_cast<std::uint32_t>(h);
        return target.surface && ps2::attach_window(target);
    }
#endif
    switch (info.subsystem) {
#if defined(SDL_VIDEO_DRIVER_WINDOWS)
    case SDL_SYSWM_WINDOWS:
        target.kind = ps2::WindowTarget::Windows;
        target.display = info.info.win.hinstance;
        target.surface = info.info.win.window;
        break;
#endif
#if defined(SDL_VIDEO_DRIVER_X11)
    case SDL_SYSWM_X11:
        target.kind = ps2::WindowTarget::X11;
        target.display = info.info.x11.display;
        target.window = static_cast<std::uint64_t>(info.info.x11.window);
        break;
#endif
#if defined(SDL_VIDEO_DRIVER_WAYLAND)
    case SDL_SYSWM_WAYLAND:
        target.kind = ps2::WindowTarget::Wayland;
        target.display = info.info.wl.display;
        target.surface = info.info.wl.surface;
        break;
#endif
    default: return false;
    }
    return ps2::attach_window(target);
}

std::uint8_t axis_byte(int v) { return static_cast<std::uint8_t>(std::clamp((v + 32768) >> 8, 0, 255)); }

// A stick's two axes with the player's deadzone: inside it the stick rests, outside it the rest of
// the way is stretched over the full range, the same in every direction.
void stick(SDL_GameController *pad, SDL_GameControllerAxis ax, SDL_GameControllerAxis ay, int deadzone, std::uint8_t &x, std::uint8_t &y) {
    int vx = SDL_GameControllerGetAxis(pad, ax), vy = SDL_GameControllerGetAxis(pad, ay);
    if (deadzone > 0) {
        const double length = std::sqrt(static_cast<double>(vx) * vx + static_cast<double>(vy) * vy);
        const double dead = 32767.0 * std::min(deadzone, 90) / 100.0;
        if (length <= dead) {
            vx = vy = 0;
        } else {
            const double scale = std::min(32767.0, (length - dead) * 32767.0 / (32767.0 - dead)) / length;
            vx = static_cast<int>(std::lround(vx * scale));
            vy = static_cast<int>(std::lround(vy * scale));
        }
    }
    if (x == 0x80) x = axis_byte(vx);
    if (y == 0x80) y = axis_byte(vy);
}

void rumble(int port) {
    static double last_strong[2] = {};
    static bool last_weak[2] = {};
    static Uint32 sent[2] = {};
    SDL_GameController *pad = g_pads[port];
    if (!pad) return;
    const std::uint16_t motors = ps2::pad_rumble(port);
    const double level = std::clamp(g_input.rumble, 0, 100) / 100.0;
    const double strong = (motors >> 8) < 16 ? 0.0 : std::sqrt((motors >> 8) / 255.0) * level;
    const bool weak = (motors & 1u) && level > 0.0;
    const Uint32 now = SDL_GetTicks();
    if (std::fabs(strong - last_strong[port]) <= 0.08 && weak == last_weak[port] && (!(strong > 0.0 || weak) || now - sent[port] < 100)) return;
    last_strong[port] = strong;
    last_weak[port] = weak;
    sent[port] = now;
    SDL_GameControllerRumble(pad, static_cast<Uint16>(strong * 65535.0), weak ? static_cast<Uint16>(65535.0 * level) : 0, strong > 0.0 || weak ? 200 : 0);
}

// a new controller takes the first free port, the second one plugs in player 2
void open_pad(int device) {
    const SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(device);
    for (SDL_GameController *pad : g_pads)
        if (pad && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) == id) return;
    for (int port = 0; port < 2; ++port)
        if (!g_pads[port]) {
            g_pads[port] = SDL_GameControllerOpen(device);
            return;
        }
}

#ifdef PS2_UI
bool ui_keyboard() { return ps2ui::captures_keyboard(); }
bool ui_pads() { return ps2ui::captures_pads(); }
#else
bool ui_keyboard() { return false; }
bool ui_pads() { return false; }
#endif

// A key or controller button pressed while the UI took it stays away from the game until it is
// released, even when the UI lets go in between (Enter that leaves a text field, a menu closed
// with a held button).
bool g_ui_keys[SDL_NUM_SCANCODES] = {};
bool g_ui_buttons[2][SDL_CONTROLLER_BUTTON_MAX] = {};

int pad_port(SDL_JoystickID id) {
    for (int port = 0; port < 2; ++port)
        if (g_pads[port] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_pads[port])) == id) return port;
    return -1;
}

void note_ui_owned(const SDL_Event &e, bool taken) {
    if (e.type == SDL_KEYDOWN && taken) g_ui_keys[e.key.keysym.scancode] = true;
    if (e.type == SDL_KEYUP) g_ui_keys[e.key.keysym.scancode] = false;
    if (e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP) {
        const int port = pad_port(e.cbutton.which);
        if (port >= 0 && e.cbutton.button < SDL_CONTROLLER_BUTTON_MAX)
            g_ui_buttons[port][e.cbutton.button] = e.type == SDL_CONTROLLERBUTTONDOWN && taken;
    }
}

void poll_port(int port) {
    static bool plugged[2] = {};
    SDL_GameController *pad = g_pads[port];
    if (port > 0 && plugged[port] != (pad != nullptr)) {
        plugged[port] = pad != nullptr;
        ps2::set_pad_connected(port, plugged[port]);
    }
    std::uint16_t pressed = 0;
    std::uint8_t l2 = 0xFF, r2 = 0xFF;
    std::uint8_t lx = 0x80, ly = 0x80, rx = 0x80, ry = 0x80;
    // while the UI holds the keyboard or the controllers the game sees them released
    if (port == 0 && !ui_keyboard()) {
        const Uint8 *keys = SDL_GetKeyboardState(nullptr);
        const auto held = [&](int c) {
            for (int k : g_input.keys[c])
                if (keys[k] && !g_ui_keys[k]) return true;
            return false;
        };
        for (int c = 0; c < input::kPadControls; ++c)
            if (held(c)) pressed |= static_cast<std::uint16_t>(1u << c);
        // the sticks' directions, the later one winning when both of a pair are held
        if (held(input::kLeftStickLeft)) lx = 0x00;
        if (held(input::kLeftStickRight)) lx = 0xFF;
        if (held(input::kLeftStickUp)) ly = 0x00;
        if (held(input::kLeftStickDown)) ly = 0xFF;
        if (held(input::kRightStickLeft)) rx = 0x00;
        if (held(input::kRightStickRight)) rx = 0xFF;
        if (held(input::kRightStickUp)) ry = 0x00;
        if (held(input::kRightStickDown)) ry = 0xFF;
    }
    if (pad && !ui_pads()) {
        // buttons first, then the triggers: a trigger's pressure counts only when no button holds its bit
        for (int c = 0; c < input::kPadControls; ++c) {
            const int b = g_input.pad[c];
            if (b >= 0 && b < input::kTrigger && SDL_GameControllerGetButton(pad, static_cast<SDL_GameControllerButton>(b)) && !g_ui_buttons[port][b])
                pressed |= static_cast<std::uint16_t>(1u << c);
        }
        for (int c = 0; c < input::kPadControls; ++c) {
            const int b = g_input.pad[c];
            const std::uint16_t bit = static_cast<std::uint16_t>(1u << c);
            if (b < input::kTrigger || (pressed & bit)) continue;
            const int v = SDL_GameControllerGetAxis(pad, static_cast<SDL_GameControllerAxis>(b - input::kTrigger));
            if (v <= 2000) continue;
            pressed |= bit;
            const std::uint8_t pressure = static_cast<std::uint8_t>(std::max(1, v * 255 / 32767));
            if (bit == kL2) l2 = pressure;
            else if (bit == kR2) r2 = pressure;
        }
        stick(pad, SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY, g_input.deadzone[0], lx, ly);
        stick(pad, SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY, g_input.deadzone[1], rx, ry);
    }
    rumble(port);
    static std::uint64_t last[2] = {~0ull, ~0ull};
    const std::uint64_t state = pressed | (static_cast<std::uint64_t>(rx) << 16) | (static_cast<std::uint64_t>(ry) << 24) | (static_cast<std::uint64_t>(lx) << 32) |
                                (static_cast<std::uint64_t>(ly) << 40) | (static_cast<std::uint64_t>(l2) << 48) | (static_cast<std::uint64_t>(r2) << 56);
    if (state == last[port]) return;
    last[port] = state;
#if defined(PS2_UI) && defined(PS2_TEST_HOOKS)
    // PS2_UI_TRACE=1: what reaches the emulated pad, to check that UI input stays out of the game
    static const bool trace = std::getenv("PS2_UI_TRACE") != nullptr;
    static std::uint16_t traced[2] = {};
    if (trace && pressed != traced[port]) std::fprintf(stderr, "[window] pad %d buttons %04x\n", port, traced[port] = pressed);
#endif
    ps2::set_pad_pressure(8, l2, port);
    ps2::set_pad_pressure(9, r2, port);
    ps2::set_pad_buttons(pressed, port);
    ps2::set_pad_axis(0, rx, port);
    ps2::set_pad_axis(1, ry, port);
    ps2::set_pad_axis(2, lx, port);
    ps2::set_pad_axis(3, ly, port);
}

bool running() { return ps2::pause_state() == ps2::PauseState::running; }

std::function<void(int)> g_game_key;
std::function<void()> g_game_tick;

#ifdef PS2_TEST_HOOKS
// PS2_KEY_TEST="<ms>:<key> ...": presses each key (SDL's name: F5, Return, Down) that many
// milliseconds after the window began taking input (main menu included), as the player would; for
// tests of the keys and menus.
void key_test() {
    struct Key {
        std::uint64_t at;
        SDL_Scancode code;
    };
    static std::vector<Key> keys = [] {
        std::vector<Key> list;
        if (const char *spec = std::getenv("PS2_KEY_TEST")) {
            std::istringstream in(spec);
            std::string item;
            while (in >> item) {
                const std::size_t colon = item.find(':');
                const SDL_Scancode code = colon == std::string::npos ? SDL_SCANCODE_UNKNOWN : SDL_GetScancodeFromName(item.substr(colon + 1).c_str());
                if (code == SDL_SCANCODE_UNKNOWN) std::fprintf(stderr, "[window] PS2_KEY_TEST: cannot read %s\n", item.c_str());
                else list.push_back({std::strtoull(item.c_str(), nullptr, 10), code});
            }
        }
        return list;
    }();
    static const std::uint64_t started = SDL_GetTicks64();
    static std::size_t next = 0;
    if (next >= keys.size() || SDL_GetTicks64() - started < keys[next].at) return;
    const SDL_Scancode code = keys[next++].code;
    std::fprintf(stderr, "[window] key test: %s at frame %llu\n", SDL_GetScancodeName(code), static_cast<unsigned long long>(ps2::frame_count()));
    SDL_Event e{};
    e.type = SDL_KEYDOWN;
    e.key.state = SDL_PRESSED;
    e.key.keysym.scancode = code;
    e.key.keysym.sym = SDL_GetKeyFromScancode(code);
    e.key.windowID = SDL_GetWindowID(g_window);
    SDL_PushEvent(&e);
    e.type = SDL_KEYUP;
    e.key.state = SDL_RELEASED;
    SDL_PushEvent(&e);
}
#endif

void poll() {
#ifdef PS2_TEST_HOOKS
    key_test();
#endif
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        // keys and buttons pressed while paused never reach the game, not even after it resumes
        const bool paused = !running();
#ifdef PS2_UI
        const bool taken = ps2ui::handle_event(e);
#else
        const bool taken = false;
#endif
        note_ui_owned(e, taken || paused || g_in_menu);
        if (e.type == SDL_DROPFILE) {
            // a disc image dropped onto the main menu; elsewhere it means nothing
            if (g_in_menu && e.drop.file) g_dropped = e.drop.file;
            SDL_free(e.drop.file);
            continue;
        }
        if (taken) continue;
        if (e.type == SDL_QUIT) {
            g_close_requested = true;
            ps2::halt("window closed");
        }
        if (e.type == SDL_KEYDOWN && e.key.keysym.scancode == SDL_SCANCODE_F9 && !e.key.repeat && ps2::diag::enabled()) {
            // diagnostics: the player marks a stutter or a sound fault they noticed
            ps2::diag::mark("user");
            std::fprintf(stderr, "[diag] marked by the player at frame %llu\n", static_cast<unsigned long long>(ps2::frames_run()));
        }
        if (e.type == SDL_KEYDOWN && !e.key.repeat && !g_in_menu && running() && g_game_key &&
            (e.key.keysym.scancode == SDL_SCANCODE_F5 || e.key.keysym.scancode == SDL_SCANCODE_F8))
            g_game_key(e.key.keysym.scancode);
        if (e.type == SDL_KEYDOWN && e.key.keysym.scancode == SDL_SCANCODE_F11 && !e.key.repeat) {
            ps2::diag::mark("fullscreen");
            const bool full = SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN;
            SDL_SetWindowFullscreen(g_window, full ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
            SDL_ShowCursor(full ? SDL_ENABLE : SDL_DISABLE);
        }
        // diagnostics: moving the window or switching to another one can hold up the window's message
        // loop, and with it the presenting of frames
        if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_MOVED) ps2::diag::mark("move");
        if (e.type == SDL_WINDOWEVENT && (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED || e.window.event == SDL_WINDOWEVENT_FOCUS_LOST)) ps2::diag::mark("focus");
        if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED && !(SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN)) {
            g_windowed_w = e.window.data1;
            g_windowed_h = e.window.data2;
        }
        if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED && g_gpu_present) {
            ps2::diag::mark("resize");
            int w = 0, h = 0;
#ifdef __APPLE__
            SDL_Metal_GetDrawableSize(g_window, &w, &h);
#else
            SDL_GetWindowSizeInPixels(g_window, &w, &h);
#endif
            ps2::resize_window(static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h));
        }
        if (e.type == SDL_CONTROLLERDEVICEADDED) open_pad(e.cdevice.which);
        if (e.type == SDL_CONTROLLERDEVICEREMOVED)
            for (SDL_GameController *&pad : g_pads)
                if (pad && e.cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad))) {
                    SDL_GameControllerClose(pad);
                    pad = nullptr;
                }
    }
    if (!running() || g_in_menu) return;
    poll_port(0);
    poll_port(1);
}

void show_pixels(const std::uint32_t *rgba, std::uint32_t w, std::uint32_t h) {
    if (w != g_tex_w || h != g_tex_h) {
        if (g_texture) SDL_DestroyTexture(g_texture);
        g_texture = SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, static_cast<int>(w), static_cast<int>(h));
        SDL_RenderSetLogicalSize(g_renderer, static_cast<int>(w), static_cast<int>(w) * (ps2::g_options.widescreen ? 9 : 3) / (ps2::g_options.widescreen ? 16 : 4));
        g_tex_w = w;
        g_tex_h = h;
    }
    SDL_UpdateTexture(g_texture, nullptr, rgba, static_cast<int>(w * 4));
    SDL_RenderClear(g_renderer);
    SDL_RenderCopy(g_renderer, g_texture, nullptr, nullptr);
    SDL_RenderPresent(g_renderer);
}

void present() {
    if (g_gpu_present) {
        ps2::present_frame();
        return;
    }
    std::uint32_t w = 0, h = 0;
    if (ps2::display_frame(g_pixels, w, h)) show_pixels(g_pixels.data(), w, h);
}

constexpr Uint32 kAudioBytesPerMs = 48 * 4;

// Sound waits here for the audio device. A pause fades it out over a few milliseconds and keeps
// what is still queued; resuming waits until some sound is queued again and fades it back in, so
// neither end clicks, nothing is lost and the first frames after a pause do not run dry.
struct AudioRing {
    static constexpr std::size_t kFrames = 48000;  // one second of stereo samples
    static constexpr float kFadeStep = 1.0f / 240.0f;  // 5 ms
    static constexpr std::size_t kPreroll = 48 * 64, kPrerollLimit = 48 * 150;  // 64 ms, at most 150 ms
    std::int16_t samples[kFrames * 2] = {};
    std::size_t read = 0, size = 0;
    float gain = 1.0f;
    bool paused = false;
    bool preroll = false;
    std::size_t prerolled = 0;
};
AudioRing g_ring;
// PS2_AUDIO_RECORD=<file> keeps what goes to the device, as raw 48 kHz stereo 16-bit (tests;
// only with the build option PS2_TEST_HOOKS)
std::FILE *g_audio_record = nullptr;

// The player's volume (0 to 1), applied on top of the pause fade.
std::atomic<float> g_volume{1.0f};

void audio_callback(void *, Uint8 *stream, int len) {
    std::int16_t *out = reinterpret_cast<std::int16_t *>(stream);
    const std::size_t frames = static_cast<std::size_t>(len) / 4;
    const std::lock_guard<std::mutex> lock(g_ring_lock);
    AudioRing &r = g_ring;
    std::size_t underrun = 0, sounded = 0;
    const float volume = g_volume.load(std::memory_order_relaxed);
    if (ps2::diag::enabled()) {
        static std::uint64_t last = 0;
        if (!last) ps2::diag::register_thread("audio");
        const std::uint64_t now = ps2::diag::now_ns();
        if (last) ps2::diag::peak(ps2::diag::peak_audio_gap, now - last);
        last = now;
    }
    for (std::size_t i = 0; i < frames; ++i) {
        if (r.preroll && !r.paused) {
            if (r.size >= AudioRing::kPreroll || r.prerolled >= AudioRing::kPrerollLimit) r.preroll = false;
            else ++r.prerolled;
        }
        if ((r.paused || r.preroll) && r.gain <= 0.0f) {
            out[i * 2] = out[i * 2 + 1] = 0;
            continue;
        }
        // with less than the fade queued, fade over what there is, so a pause never cuts sound off
        const float out_step = r.size ? std::max(AudioRing::kFadeStep, r.gain / static_cast<float>(r.size)) : AudioRing::kFadeStep;
        r.gain = r.paused ? std::max(0.0f, r.gain - out_step) : std::min(1.0f, r.gain + AudioRing::kFadeStep);
        if (!r.size) {
            out[i * 2] = out[i * 2 + 1] = 0;
            if (!r.paused) ++underrun;
            continue;
        }
        ++sounded;
        const float gain = volume == 1.0f ? r.gain : r.gain * volume;
        for (int c = 0; c < 2; ++c) out[i * 2 + c] = static_cast<std::int16_t>(static_cast<float>(r.samples[r.read * 2 + c]) * gain);
        r.read = (r.read + 1) % AudioRing::kFrames;
        --r.size;
    }
    if (g_audio_record) std::fwrite(stream, 1, static_cast<std::size_t>(len), g_audio_record);
    ps2::diag::add(ps2::diag::audio_callbacks, 1);
    ps2::diag::add(ps2::diag::audio_underrun, underrun);
    ps2::diag::add(ps2::diag::audio_out, sounded);
}

Uint32 queued_audio_bytes() {
    g_ring_lock.lock();
    const Uint32 bytes = static_cast<Uint32>(g_ring.size * 4);
    g_ring_lock.unlock();
    return bytes;
}

void pause_audio(bool paused) {
    if (!g_audio) return;
    g_ring_lock.lock();
    g_ring.paused = paused;
    if (!paused) {
        g_ring.preroll = true;
        g_ring.prerolled = 0;
    }
    g_ring_lock.unlock();
}

std::atomic<double> g_paced_ms{0.0};

struct PaceTimer {
    std::uint64_t start = SDL_GetPerformanceCounter();
    ~PaceTimer() {
        const double ms = static_cast<double>(SDL_GetPerformanceCounter() - start) * 1000.0 / static_cast<double>(SDL_GetPerformanceFrequency());
        g_paced_ms.store(g_paced_ms.load() + ms);
    }
};

// Frames leave on a steady clock. The audio device takes sound in blocks of 20 to 30 ms, too coarse to
// time single frames by: pacing on the queue alone let frames go in pairs, two at once and then none.
// The sound still queued steers the clock instead, a frame lasting at most 5 % longer or shorter, so
// emulated time keeps to the device's clock and the queue stays near 80 ms. Far below that (after a
// slow stretch) frames go unpaced until it has refilled, and a clock fallen behind starts afresh
// rather than rushing frames to catch up.
void pace() {
    const PaceTimer timer;
    const ps2::diag::Scope waiting(ps2::diag::emu_wait_pace);
    const double frequency = static_cast<double>(SDL_GetPerformanceFrequency());
    double period = frequency / (ps2::g_options.pal ? 50.0 : 60.0);
    if (g_audio) {
        static double level = 80.0;
        const double queued = queued_audio_bytes() / static_cast<double>(kAudioBytesPerMs);
        level += (queued - level) * 0.05;
        if (queued < 40.0) {
            g_last = 0;
            return;
        }
        period *= 1.0 + std::clamp((level - 80.0) * 0.002, -0.05, 0.05);
    }
    const std::uint64_t now = SDL_GetPerformanceCounter();
    const auto ticks = static_cast<std::uint64_t>(period);
    if (!g_last || now >= g_last + 2 * ticks) {
        g_last = now;
        return;
    }
    const std::uint64_t deadline = g_last + ticks;
    g_last = deadline;
    const auto spin = static_cast<std::uint64_t>(frequency * 0.0015);
    for (std::uint64_t t = now; t < deadline; t = SDL_GetPerformanceCounter()) {
        if (deadline - t > spin) SDL_Delay(1);
        else std::this_thread::yield();
    }
}

#ifdef _WIN32
double process_cpu_seconds() {
    FILETIME created, exited, kernel, user;
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) return 0.0;
    const auto seconds = [](const FILETIME &t) { return static_cast<double>((static_cast<std::uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime) / 1e7; };
    return seconds(kernel) + seconds(user);
}

double resident_mb() {
    PROCESS_MEMORY_COUNTERS counters{};
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof counters)) return 0.0;
    return static_cast<double>(counters.WorkingSetSize) / (1024.0 * 1024.0);
}
#else
double process_cpu_seconds() {
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    return static_cast<double>(usage.ru_utime.tv_sec + usage.ru_stime.tv_sec) + static_cast<double>(usage.ru_utime.tv_usec + usage.ru_stime.tv_usec) / 1e6;
}

double resident_mb() {
#ifdef __APPLE__
    mach_task_basic_info_data_t task{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&task), &count) != KERN_SUCCESS) return 0.0;
    return static_cast<double>(task.resident_size) / (1024.0 * 1024.0);
#endif
    long pages = 0, resident = 0;
    if (std::FILE *f = std::fopen("/proc/self/statm", "r")) {
        if (std::fscanf(f, "%ld %ld", &pages, &resident) != 2) resident = 0;
        std::fclose(f);
    }
    return static_cast<double>(resident) * static_cast<double>(sysconf(_SC_PAGESIZE)) / (1024.0 * 1024.0);
}
#endif

void show_speed() {
    static std::uint64_t start = 0, frames = 0;
    static double cpu_start = 0.0, gpu_start = 0.0, emu_start = 0.0, vu_start = 0.0, gs_start = 0.0;
    static std::uint64_t interpreted_start = 0;
    const auto emu_idle = [] { return ps2::thread_waited_ms(0) + g_paced_ms.load(); };
    const std::uint64_t now = SDL_GetPerformanceCounter();
    if (!start) {
        start = now;
        cpu_start = process_cpu_seconds();
        gpu_start = ps2::gpu_busy_ms();
        emu_start = emu_idle();
        vu_start = ps2::vu_thread_idle_ms();
        gs_start = ps2::thread_waited_ms(2);
        interpreted_start = ps2::vu1_interpreted_calls();
    }
    ++frames;
    const double seconds = static_cast<double>(now - start) / static_cast<double>(SDL_GetPerformanceFrequency());
    if (seconds < 1.0) return;
    ps2::diag::sample_second(ps2::gpu_busy_ms());
    const double cpu = process_cpu_seconds(), gpu = ps2::gpu_busy_ms(), emu = emu_idle(), vu = ps2::vu_thread_idle_ms(), gs = ps2::thread_waited_ms(2);
    const std::uint64_t interpreted = ps2::vu1_interpreted_calls();
    char title[256];
    const double queued = g_audio ? queued_audio_bytes() / static_cast<double>(kAudioBytesPerMs) : 0.0;
    std::snprintf(title, sizeof title, "ps2-web-recomp  %.1f fps  CPU %.0f%%  GPU %.0f%%  idle emu %.0f%% vu %.0f%% gs %.0f%%  RAM %.0f MB  audio %.0f ms",
                  static_cast<double>(frames) / seconds, (cpu - cpu_start) / seconds * 100.0, (gpu - gpu_start) / (seconds * 10.0),
                  (emu - emu_start) / (seconds * 10.0), (vu - vu_start) / (seconds * 10.0), (gs - gs_start) / (seconds * 10.0), resident_mb(), queued);
    if (interpreted > interpreted_start) {
        const std::size_t used = std::strlen(title);
        std::snprintf(title + used, sizeof title - used, "  vu1 interpreted %.0f/s", static_cast<double>(interpreted - interpreted_start) / seconds);
    }
    SDL_SetWindowTitle(g_window, title);
    start = now;
    frames = 0;
    emu_start = emu;
    vu_start = vu;
    gs_start = gs;
    interpreted_start = interpreted;
    cpu_start = cpu;
    gpu_start = gpu;
}

// diagnostics: one record per emulated frame, on the emulation thread
void diag_frame() {
    if (ps2::diag::enabled()) ps2::diag::frame(g_audio ? queued_audio_bytes() / static_cast<double>(kAudioBytesPerMs) : 0.0, !running());
}

void on_vblank() {
    diag_frame();
    show_speed();
    poll();
    present();
    pace();
}

void queue_audio(const std::int16_t *samples, std::size_t frames) {
    g_ring_lock.lock();
    AudioRing &r = g_ring;
    if (r.size * 4 <= 500 * kAudioBytesPerMs && r.size + frames <= AudioRing::kFrames) {
        std::size_t at = (r.read + r.size) % AudioRing::kFrames;
        for (std::size_t i = 0; i < frames; ++i, at = (at + 1) % AudioRing::kFrames) {
            r.samples[at * 2] = samples[i * 2];
            r.samples[at * 2 + 1] = samples[i * 2 + 1];
        }
        r.size += frames;
        ps2::diag::add(ps2::diag::audio_in, frames);
    } else {
        ps2::diag::add(ps2::diag::audio_dropped, frames);
    }
    g_ring_lock.unlock();
}

// Runs on the emulation thread as it stops and before it goes on again.
void on_pause(bool paused) {
    ps2::diag::mark(paused ? "pause" : "resume");
    pause_audio(paused);
    if (!paused) g_last = 0;  // the frame timer starts afresh instead of catching up the pause
}

// While paused the last frame goes on the window again at about 60 Hz, so the UI stays alive.
// Returns 0 once shown, or how many milliseconds are left until it is time.
std::uint64_t g_shown_again = 0;
int show_again() {
    const std::uint64_t frequency = SDL_GetPerformanceFrequency(), now = SDL_GetPerformanceCounter();
    const std::uint64_t period = frequency / 60;
    if (g_shown_again && now - g_shown_again < period) return static_cast<int>((period - (now - g_shown_again)) * 1000 / frequency) + 1;
    // keep a steady beat unless a whole period was missed
    g_shown_again = g_shown_again && now - g_shown_again < 2 * period ? g_shown_again + period : now;
    if (g_gpu_present) {
        ps2::present_paused_frame();
    } else if (g_texture) {
        SDL_RenderClear(g_renderer);
        SDL_RenderCopy(g_renderer, g_texture, nullptr, nullptr);
        SDL_RenderPresent(g_renderer);
    }
    return 0;
}

// PS2_PAUSE_TEST=<run ms>,<pause ms>,<cycles>[,<first after ms>] pauses and resumes the emulation by
// itself, for tests (only with the build option PS2_TEST_HOOKS).
struct PauseTest {
    int run_ms = 0, pause_ms = 0, cycles = 0, done = 0, first_ms = -1;
    std::uint64_t next = 0;
    bool paused = false;
    void parse(const char *spec) {
        if (!spec || std::sscanf(spec, "%d,%d,%d,%d", &run_ms, &pause_ms, &cycles, &first_ms) < 3) cycles = 0;
        if (first_ms < 0) first_ms = run_ms;
    }
    void step() {
        if (done >= cycles) return;
        const std::uint64_t now = SDL_GetTicks64();
        if (!next) next = now + static_cast<std::uint64_t>(first_ms);
        if (now < next) return;
        paused = !paused;
        if (paused) {
            ps2::request_pause(ps2::pause_test);
        } else {
            ps2::resume(ps2::pause_test);
            if (++done == cycles) std::fprintf(stderr, "[window] pause test finished %d cycles\n", done);
        }
        next = now + static_cast<std::uint64_t>(paused ? pause_ms : run_ms);
    }
};
PauseTest g_pause_test;

#ifdef PS2_UI
// What the player chose in the in-game menu. Returning to the main menu first writes the memory
// card while the game is held at the safe point; only then does the emulation stop.
enum class Pending { none, save_and_return, return_unsaved };
Pending g_pending = Pending::none;

void game_actions() {
    if (g_game_tick) g_game_tick();
    switch (ps2ui::take_action()) {
    case ps2ui::Action::quit: ps2::halt("quit from the menu"); break;
    case ps2ui::Action::return_to_menu: g_pending = Pending::save_and_return; break;
    case ps2ui::Action::return_without_saving: g_pending = Pending::return_unsaved; break;
    default: break;
    }
#ifdef PS2_TEST_HOOKS
    // PS2_MENU_TEST=<menu ms>,<game ms>,<cycles>: after <game ms> in the game, back to the main
    // menu the way the in-game menu does it (see host/app/app.cpp)
    static const int game_ms = [] {
        int menu_ms = 0, ms = 0, cycles = 0;
        const char *spec = std::getenv("PS2_MENU_TEST");
        return spec && std::sscanf(spec, "%d,%d,%d", &menu_ms, &ms, &cycles) == 3 ? ms : 0;
    }();
    static const std::uint64_t started = SDL_GetTicks64();
    static bool fired = false;
    if (game_ms > 0 && !fired && SDL_GetTicks64() - started >= static_cast<std::uint64_t>(game_ms)) {
        fired = true;
        std::fprintf(stderr, "[window] menu test: back to the main menu at frame %llu\n", static_cast<unsigned long long>(ps2::frame_count()));
        ps2::request_pause(ps2::pause_test);
        g_pending = Pending::save_and_return;
    }
#endif
    if (g_pending == Pending::none || ps2::halted()) return;
    if (ps2::pause_state() != ps2::PauseState::paused) {
        // the menu was closed before the game had stopped: the request goes with it
        if (ps2::pause_state() == ps2::PauseState::running && !ps2ui::captures_pads()) g_pending = Pending::none;
        return;
    }
    if (g_pending == Pending::save_and_return) {
        std::string error;
        if (!ps2::save_memory_cards(error)) {
            g_pending = Pending::none;
            ps2ui::report_return_failed(error);
            return;
        }
    }
    g_pending = Pending::none;
    g_to_menu = true;
    std::fprintf(stderr, "[window] returning to the main menu\n");
    ps2::halt("return to main menu");
}
#else
void game_actions() {}
#endif

// After the emulation ended: a changed memory card is written now instead of after its usual
// quiet spell, so quitting right after saving loses nothing.
void save_cards_at_end() {
    std::string error;
    if (!ps2::save_memory_cards(error)) std::fprintf(stderr, "[window] memory card not saved at exit: %s\n", error.c_str());
}

}

namespace {

// The player's device, or the system's default when it is gone; 0 when there is no sound at all.
SDL_AudioDeviceID open_audio_device() {
    SDL_AudioSpec want{}, have{};
    want.freq = 48000;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 1024;
    want.callback = audio_callback;
    SDL_AudioDeviceID id = 0;
    if (!g_audio_device.empty()) {
        id = SDL_OpenAudioDevice(g_audio_device.c_str(), 0, &want, &have, 0);
        if (!id) std::fprintf(stderr, "[window] audio device \"%s\" not available (%s), using the default\n", g_audio_device.c_str(), SDL_GetError());
        else std::fprintf(stderr, "[window] audio device \"%s\"\n", g_audio_device.c_str());
    }
    if (!id) id = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (id) {
        const char *driver = SDL_GetCurrentAudioDriver();
        std::fprintf(stderr, "[window] audio: driver %s, %s, %d Hz, %d channels, %d samples per block\n", driver ? driver : "?",
                     g_audio_device.empty() ? "the system's default device" : "the chosen device", have.freq, have.channels, have.samples);
        SDL_PauseAudioDevice(id, 0);
    }
    return id;
}

}

std::vector<std::string> audio_devices() {
    std::vector<std::string> names;
    if (!SDL_WasInit(SDL_INIT_AUDIO)) return names;
    const int n = SDL_GetNumAudioDevices(0);
    for (int i = 0; i < n; ++i)
        if (const char *name = SDL_GetAudioDeviceName(i, 0); name && *name) names.emplace_back(name);
    return names;
}

void set_audio_device(const std::string &name) {
    if (name == g_audio_device) return;
    g_audio_device = name;
    if (!g_audio) return;  // before the window opens: it opens this one
    // closing waits for the device's thread; the ring keeps what was queued for the new device
    SDL_CloseAudioDevice(g_audio.exchange(0));
    g_audio = open_audio_device();
    if (!g_audio) std::fprintf(stderr, "[window] no audio device: %s\n", SDL_GetError());
}

bool open_window(bool fullscreen, int width, int height) {
#ifdef _WIN32
    SDL_SetMainReady();
#endif
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return false;
    }
#ifdef __APPLE__
    const Uint32 metal = std::getenv("PS2_SDL_RENDERER") ? 0u : SDL_WINDOW_METAL;
#else
    const Uint32 metal = 0u;
#endif
    const Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | metal | (fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0u);
    if (width <= 0 || height <= 0) {
        width = ps2::g_options.widescreen ? 1280 : 960;
        height = 720;
    }
    g_window = SDL_CreateWindow("ps2-web-recomp", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width, height, flags);
    if (!g_window) {
        std::fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return false;
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
#ifdef PS2_TEST_HOOKS
    if (const char *path = std::getenv("PS2_AUDIO_RECORD")) g_audio_record = std::fopen(path, "wb");
#endif
    g_audio = open_audio_device();
    if (g_audio) ps2::set_audio_sink(queue_audio);
    for (int i = 0; i < SDL_NumJoysticks(); ++i)
        if (SDL_IsGameController(i)) open_pad(i);
    if (fullscreen) SDL_ShowCursor(SDL_DISABLE);
    SDL_GetWindowSize(g_window, &g_windowed_w, &g_windowed_h);
    if (fullscreen) g_windowed_w = width, g_windowed_h = height;
    return true;
}

bool start_window() {
    ps2::init_graphics();
    g_gpu_present = attach_gpu();
    std::fprintf(stderr, "[window] %s\n", g_gpu_present ? "presenting through WebGPU" : "presenting through SDL");
    if (!g_gpu_present && !create_renderer()) return false;
#ifdef PS2_UI
    // PS2_UI=0 leaves a UI build without its UI; PS2_UI_DEBUG=1 adds the F1 debug panel,
    // PS2_UI_SHOW=1 opens it at once
    const char *ui_env = std::getenv("PS2_UI");
    if (g_gpu_present && !(ui_env && !std::strcmp(ui_env, "0"))) {
        ps2ui::Options ui_options;
        ui_options.debug_panel = std::getenv("PS2_UI_DEBUG") != nullptr;
        ui_options.start_visible = std::getenv("PS2_UI_SHOW") != nullptr;
        if (ps2ui::init(g_window, ui_options)) {
            // a start from the command line keeps nothing: volume and fullscreen work for this run, the
            // rest came from the command line (the main menu replaces this with the saved settings)
            static ps2ui::Settings run;
            const char *scale = std::getenv("PS2_SCALE");
            run.render_scale = std::clamp(scale && *scale ? std::atoi(scale) : static_cast<int>(ps2::g_options.render_scale), 1, 3);
            run.widescreen = ps2::g_options.widescreen;
            ps2ui::SettingsHost host;
            host.get = [] {
                run.fullscreen = window_state().fullscreen;
                return run;
            };
            run.deadzone_left = g_input.deadzone[0];
            run.deadzone_right = g_input.deadzone[1];
            run.rumble = g_input.rumble;
            run.audio_device = g_audio_device;
            host.set = [](const ps2ui::Settings &s) {
                set_fullscreen(s.fullscreen);
                const float v = static_cast<float>(s.volume) / 100.0f;
                set_audio_volume(s.mute ? 0.0f : v * v);
                g_input.deadzone[0] = s.deadzone_left;
                g_input.deadzone[1] = s.deadzone_right;
                g_input.rumble = s.rumble;
                ps2::set_vsync(s.vsync);
                set_audio_device(s.audio_device);
                run = s;
            };
            host.running_scale = run.render_scale;
            host.audio_devices = audio_devices();
            host.scale_lock = host.widescreen_lock = "Set on the command line for this run.";
            ps2ui::set_settings_host(std::move(host));
            set_ui_input_host({});
        }
    }
#endif
    return true;
}

bool menu_frame() {
    g_in_menu = true;
    poll();
    if (g_close_requested) return false;
    if (const int wait = show_again()) SDL_Delay(static_cast<Uint32>(std::min(wait, 4)));
    return true;
}

std::string take_dropped_file() { return std::move(g_dropped); }

void leave_menu() {
    g_in_menu = false;
    g_shown_again = 0;
}

WindowState window_state() {
    WindowState s;
    s.fullscreen = g_window && (SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN);
    s.width = g_windowed_w;
    s.height = g_windowed_h;
    return s;
}

void set_fullscreen(bool fullscreen) {
    if (!g_window || fullscreen == ((SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN) != 0)) return;
    SDL_SetWindowFullscreen(g_window, fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    SDL_ShowCursor(fullscreen ? SDL_DISABLE : SDL_ENABLE);
    std::fprintf(stderr, "[window] fullscreen %s\n", fullscreen ? "on" : "off");
}

void set_input_map(const input::Map &map) { g_input = map; }

#ifdef PS2_UI
namespace {
// the Controls pages' order: the face buttons first, as a player looks for them
constexpr int kMenuOrder[input::kControls] = {14, 13, 15, 12, 10, 11, 8, 9, 1, 2, 3, 0, 4, 6, 7, 5, 16, 17, 18, 19, 20, 21, 22, 23};
}

void set_ui_input_host(std::function<void()> changed) {
    static std::function<void()> on_change;
    on_change = std::move(changed);
    const auto done = [] {
        if (on_change) on_change();
    };
    ps2ui::InputHost h;
    for (int c : kMenuOrder) {
        h.key_labels.push_back(input::control_label(c));
        if (c < input::kPadControls) h.pad_labels.push_back(input::control_label(c));
    }
    h.key_text = [](int row) { return input::keys_text(g_input, kMenuOrder[row]); };
    h.pad_text = [](int row) { return input::pad_text(g_input, kMenuOrder[row]); };
    h.key_reserved = input::reserved_key;
    h.bind_key = [done](int row, int scancode) {
        const std::string note = input::bind_key(g_input, kMenuOrder[row], scancode);
        done();
        return note;
    };
    h.bind_pad = [done](int row, int in) {
        const std::string note = input::bind_pad(g_input, kMenuOrder[row], in);
        done();
        return note;
    };
    h.clear_key = [done](int row) {
        g_input.keys[kMenuOrder[row]].clear();
        done();
    };
    h.clear_pad = [done](int row) {
        g_input.pad[kMenuOrder[row]] = input::kNone;
        done();
    };
    h.reset_keyboard = [done] {
        const input::Map d = input::defaults();
        for (int c = 0; c < input::kControls; ++c) g_input.keys[c] = d.keys[c];
        done();
    };
    h.reset_controller = [done] {
        const input::Map d = input::defaults();
        std::copy(std::begin(d.pad), std::end(d.pad), std::begin(g_input.pad));
        done();
    };
    ps2ui::set_input_host(std::move(h));
}
#endif

const input::Map &input_map() { return g_input; }

void set_audio_volume(float volume) {
    g_volume.store(std::clamp(volume, 0.0f, 1.0f), std::memory_order_relaxed);
}

void set_window_title(const std::string &title) {
    if (g_window) SDL_SetWindowTitle(g_window, title.c_str());
}

void set_game_hooks(std::function<void(int)> key, std::function<void()> tick) {
    g_game_key = std::move(key);
    g_game_tick = std::move(tick);
}

void set_game_exit_hooks(std::function<void(bool)> before_quit, std::function<void(bool)> after_quit) {
    g_before_quit = std::move(before_quit);
    g_after_quit = std::move(after_quit);
}

void close_window() {
#ifdef PS2_UI
    ps2ui::shutdown();
#endif
    SDL_Quit();
}

int run_window(const std::function<int()> &emulate) {
    if (!start_window()) return 1;
    return run_game(emulate);
}

int run_game(const std::function<int()> &emulate) {
    leave_menu();
    const bool threads = !std::getenv("PS2_ONE_THREAD") && !std::getenv("PS2_TIME") && ps2::g_options.frames_dir.empty();
    ps2::g_options.on_pause = on_pause;
    ps2::diag::start();
    ps2::diag::register_thread("main");
#ifdef PS2_TEST_HOOKS
    g_pause_test.parse(std::getenv("PS2_PAUSE_TEST"));
#endif
    if (!threads) {
        ps2::g_options.on_vblank = [] {
            on_vblank();
            g_pause_test.step();
            game_actions();
        };
        ps2::g_options.while_paused = [] {
            poll();
            g_pause_test.step();
            game_actions();
            if (const int wait = show_again()) SDL_Delay(static_cast<Uint32>(wait));
        };
        const int result = emulate();
        ps2::diag::stop();
        save_cards_at_end();
#ifdef PS2_UI
        ps2ui::shutdown();
#endif
        if (g_before_quit) g_before_quit(g_to_menu);
        if (g_to_menu) SDL_Quit();
        if (g_after_quit) g_after_quit(g_to_menu);
        return result;
    }
    ps2::g_options.on_vblank = [] {
        diag_frame();
        ps2::post_present();
        pace();
    };
    ps2::start_render_thread();
    if (!std::getenv("PS2_NO_VU_THREAD")) {
        ps2::start_vu_thread();
        std::thread(ps2::run_vu_thread).detach();
    }
    std::atomic<bool> done{false};
    int result = 0;
    std::thread emulation([&] {
        ps2::diag::register_thread("emulation");
        result = emulate();
        done.store(true);
        ps2::wake_render_thread();
    });
    const std::function<void(const std::uint32_t *, std::uint32_t, std::uint32_t)> copy = show_pixels, none;
    while (!done.load()) {
        poll();
        g_pause_test.step();
        game_actions();
        ps2::Rendered rendered;
        {
            const ps2::diag::Scope busy(ps2::diag::render_busy);
            rendered = ps2::render_pending(g_gpu_present, g_gpu_present ? none : copy, show_speed, 8.0);
        }
        if (rendered != ps2::Rendered::idle) continue;
        // pending GPU work is drained first; only then is the last whole frame shown again
        if (ps2::pause_state() == ps2::PauseState::paused) {
            if (const int wait = show_again()) ps2::wait_render_work(std::min(wait, 4));
        } else {
            g_shown_again = 0;
            ps2::wait_render_work(4);
        }
    }
    emulation.join();
    ps2::diag::stop();
    save_cards_at_end();
#ifdef PS2_UI
    ps2ui::shutdown();
#endif
    if (g_before_quit) g_before_quit(g_to_menu);
    SDL_Quit();
    if (g_after_quit) g_after_quit(g_to_menu);
    std::fflush(nullptr);
    std::_Exit(result);
}
