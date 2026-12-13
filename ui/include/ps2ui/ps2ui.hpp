#pragma once

// Optional native UI layer for the SDL2 window host (CMake option PS2_UI).
//
// It draws Dear ImGui over the game's picture with the renderer's own WebGPU device, inside the
// pass that presents the frame (ps2::set_present_overlay), so it needs no second graphics API and
// no thread of its own: every call here is made on the thread that polls SDL events and presents.
// Nothing in it depends on a particular game; the runtime does not depend on it.
//
// Two menus come from the same recomp-ui components: the main menu before a game starts and the
// in-game menu (F2) while it runs. Neither acts on its own: what a choice means is the host's
// business, which collects them with take_action().

#include <functional>
#include <string>

union SDL_Event;
struct SDL_Window;

namespace ps2ui {

struct Options {
    bool start_visible = false;  // show the debug panel from the first frame (measurements)
    bool debug_panel = false;    // F1 opens the M1 debug panel (PS2_UI_DEBUG=1)
};

// What the main menu and its About page show; comes from the build's manifest.
struct AppInfo {
    std::string title = "PS2 Recomp";
    std::string subtitle;
    std::string game_id;
    std::string region;
    std::string version;
    std::string theme = "ps2";
    std::string storage;  // where configuration and memory cards are kept
};

// What the main menu shows about the disc image; the host updates it whenever it changes.
struct MainMenuState {
    bool can_play = false;
    std::string disc_name;     // file name, or "none"
    std::string disc_message;  // verification result or what to do, for a person
    std::string start_hint;    // why the game cannot start yet (shown under Start game)
    bool native_dialog = false;
};

// The settings both menus show (Graphics, Audio) and the in-game menu's backdrop. The host keeps,
// applies and saves them; the menus only read and change them through SettingsHost.
struct Settings {
    int render_scale = 1;     // internal resolution, 1 to 3; the renderer takes it when graphics start
    bool widescreen = false;  // the game takes it when it starts
    bool fullscreen = false;
    int volume = 100;         // percent
    bool mute = false;
    int menu_dim = 60, menu_opacity = 100;  // percent
};

struct SettingsHost {
    std::function<Settings()> get;                // the current values (also when F11 changed one)
    std::function<void(const Settings &)> set;    // one value changed: apply what can be, save
    int running_scale = 1;                        // the renderer's resolution in this run
    // not empty: the value was set elsewhere for this run (command line, environment); the row
    // shows this text and cannot be changed
    std::string scale_lock, widescreen_lock;
};

enum class Action {
    none,
    play,                   // main menu: start the game
    browse,                 // main menu: open the native file dialog
    enter_path,             // main menu: a path was typed in (take_path)
    quit,                   // main menu or in-game menu: leave the program
    return_to_menu,         // in-game menu: back to the main menu
    return_without_saving,  // in-game menu: back even though the memory card could not be saved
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

void set_app_info(const AppInfo &info);
// Without a host the settings rows are shown but cannot be used.
void set_settings_host(SettingsHost host);
void show_main_menu();
void hide_main_menu();
bool main_menu_visible();
void update_main_menu(const MainMenuState &state);

// The next choice made in a menu, once.
Action take_action();
// The path typed into the path dialog, after Action::enter_path.
std::string take_path();
// Opens the dialog for typing a path (any length), starting with `initial`.
void open_path_entry(const std::string &initial);

// A notice over everything for `ms` milliseconds.
void notify(const std::string &title, const std::string &body, int ms = 6000);

// In-game menu: the memory card could not be saved before returning to the main menu.
void report_return_failed(const std::string &message);
// In-game menu: everything is saved, the program now returns to the main menu.
void close_game_menu();

// Native file dialog (Native File Dialog Extended). Blocks until the player chooses or cancels.
bool native_dialog_available();
enum class DialogResult { chosen, cancelled, failed };
DialogResult choose_disc_image(const std::string &start_folder, std::string &path, std::string &error);

}
