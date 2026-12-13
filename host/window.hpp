#pragma once

#include "input_map.hpp"

#include <functional>
#include <string>
#include <vector>

// width/height 0: the default size
bool open_window(bool fullscreen, int width = 0, int height = 0);
// Graphics, UI and the game in one go (the command line start). Exits the process when the game
// ends, except in one-thread mode.
int run_window(const std::function<int()> &emulate);

// The pieces of run_window, for a host that shows its main menu before the game starts: the menu
// and the game share the window, the WebGPU device and the surface.
bool start_window();
// One turn of the menu loop: events, then the menu frame on a steady 60 Hz beat. False once the
// window was closed.
bool menu_frame();
// A file dropped onto the window while the menu showed, once (UTF-8).
std::string take_dropped_file();
int run_game(const std::function<int()> &emulate);
// Leaves the program from the menu: UI and SDL go away.
void close_window();

struct WindowState {
    int width = 0, height = 0;  // the windowed size, also while fullscreen
    bool fullscreen = false;
};
WindowState window_state();
void set_window_title(const std::string &title);
// As F11 does.
void set_fullscreen(bool fullscreen);
// What keys and controller inputs do on the pad; takes effect at once.
void set_input_map(const input::Map &map);
const input::Map &input_map();
#ifdef PS2_UI
// The menus' Controls pages work on the bindings above; `changed` runs after each change (to save).
void set_ui_input_host(std::function<void()> changed);
#endif
// The output devices SDL offers, by name; set_audio_device("") is the system's default. Before
// open_window it only chooses the device that opens; after it the sound moves at once.
std::vector<std::string> audio_devices();
void set_audio_device(const std::string &name);
// The game's sound level, 0 (silent) to 1 (as the game mixes it); takes effect at once.
void set_audio_volume(float volume);

// While the game runs: `key` gets the keys the window keeps for the host (F5, F8; see
// input::reserved_key) as they are pressed, `tick` runs on the UI thread once per turn of its loop.
void set_game_hooks(std::function<void(int scancode)> key, std::function<void()> tick);

// Called when the game has ended (emulation stopped, memory card written, UI shut down):
// before_quit while the window still exists, after_quit once SDL is gone. to_menu: the player
// asked for the main menu.
void set_game_exit_hooks(std::function<void(bool to_menu)> before_quit, std::function<void(bool to_menu)> after_quit);
