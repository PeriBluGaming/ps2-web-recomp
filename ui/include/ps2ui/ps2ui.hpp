#pragma once

// Optional native UI layer for the SDL2 window host (CMake option PS2_UI).
//
// It draws Dear ImGui over the game's picture with the renderer's own WebGPU device, inside the
// pass that presents the frame (ps2::set_present_overlay), so it needs no second graphics API and
// no thread of its own: every call here is made on the thread that polls SDL events and presents.
// Nothing in it depends on a particular game; the runtime does not depend on it.

union SDL_Event;
struct SDL_Window;

namespace ps2ui {

struct Options {
    bool start_visible = false;  // show the prototype panel from the first frame (measurements)
};

// After the window presents through WebGPU (ps2::attach_window succeeded). False leaves the
// game running without UI.
bool init(SDL_Window *window, const Options &options = {});
// Before the WebGPU device or the SDL window goes away.
void shutdown();
bool active();

// Every SDL event, before the host acts on it. True: the event belongs to the UI.
bool handle_event(const SDL_Event &event);
// While true the host keeps the keyboard, or the game controllers, away from the emulated pads.
bool captures_keyboard();
bool captures_pads();

}
