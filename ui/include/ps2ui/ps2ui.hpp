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
#include <vector>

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
    // theme.ini files read in order, later ones winning (the build's, then the player's); see
    // ui/README.md. Missing files are fine.
    std::vector<std::string> theme_files;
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
    bool vsync = false;
    int effects = 0;          // the game's picture effects: 0 original, 1 reduced, 2 off
    int volume = 100;         // percent
    bool mute = false;
    std::string audio_device;  // by name; empty: the system's default
    int menu_dim = 60, menu_opacity = 100;  // percent
    std::string menu_theme;  // the menus' look: empty for the game's own, else a console theme name
    int deadzone_left = 0, deadzone_right = 0;  // percent of a stick's travel, 0 to 50
    int rumble = 100;                           // percent
};

struct SettingsHost {
    std::function<Settings()> get;                // the current values (also when F11 changed one)
    std::function<void(const Settings &)> set;    // one value changed: apply what can be, save
    int running_scale = 1;                        // the renderer's resolution in this run
    std::vector<std::string> audio_devices;       // the output devices to offer besides the default
    // not empty: the value was set elsewhere for this run (command line, environment); the row
    // shows this text and cannot be changed
    std::string scale_lock, widescreen_lock;
    // the game's picture effects that can be turned down (an effects file): the row's name and
    // what it says; an empty name: the game has none and the row cannot be changed
    std::string effects_name, effects_description;
};

// The Controls pages: one row per control, in the order given here. The rows are the host's
// business through these calls; a row is a number, from 0. A bind returns a note for the player
// (another control lost the input), or nothing. Keyboard inputs are SDL scancodes, controller
// inputs SDL controller buttons or kTriggerInput plus a trigger's SDL axis.
struct InputHost {
    static constexpr int kTriggerInput = 100;
    std::vector<std::string> key_labels, pad_labels;
    std::function<std::string(int row)> key_text, pad_text;  // the current binding, for a person
    std::function<bool(int scancode)> key_reserved;          // keys the program keeps for itself
    std::function<std::string(int row, int scancode)> bind_key;
    std::function<std::string(int row, int input)> bind_pad;
    std::function<void(int row)> clear_key, clear_pad;
    std::function<void()> reset_keyboard, reset_controller;
};

// The main menu's Mods page: one switch per mod. The host finds, keeps and applies them; a change
// takes effect when the game is next started.
struct ModInfo {
    std::string id;           // what the host knows it by
    std::string name;
    std::string description;  // for a person, may be empty
    bool usable = true;       // false: shown, but cannot be switched (why: in the description)
};
struct ModsHost {
    std::vector<ModInfo> mods;
    std::string folder;                 // where the player puts mods (shown on the page)
    std::vector<std::string> problems;  // files left out, for a person
    std::function<bool(const std::string &id)> enabled;
    std::function<void(const std::string &id, bool on)> set;
    std::function<void()> open_folder;  // empty: the page has no "Open mods folder"
};

// The in-game menu's Save states page: slot 0 is the quick slot (also on keys), then numbered
// slots. The host keeps the files; save and load only ask for it (the game is paused while the
// menu is open, so it happens at once) and the host reports the outcome with notify().
struct SaveStatesHost {
    int slots = 0;                               // numbered slots besides the quick slot
    std::string quick_keys;                      // for the quick slot's label, e.g. "F5 / F8"
    std::function<std::string(int slot)> when;  // when it was saved, for a person; empty: none
    std::function<void(int slot)> save, load;
};

enum class Action {
    none,
    play,                   // main menu: start the game
    browse,                 // main menu: choose the disc image (native file dialog or the UI's own browser)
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
// The Controls pages; the menus are made again with its rows, so set it before showing them.
void set_input_host(InputHost host);
// The Mods page; like set_input_host, before the main menu is shown.
void set_mods_host(ModsHost host);
// The in-game menu's Cheats page: one switch per cheat, the same kind of list as the Mods page,
// but a switch takes effect at once while the game runs. Before the game starts.
void set_cheats_host(ModsHost host);
// The in-game menu's Save states page; before the game starts. Without it the page is left out.
void set_save_states_host(SaveStatesHost host);
// True while a Controls row waits for the key or button to bind.
bool binding();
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
// Opens the UI's own file browser in `folder`, for a system without a usable file dialog. A chosen
// disc image comes back like a typed path: Action::enter_path, then take_path.
void open_file_browser(const std::string &folder);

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
