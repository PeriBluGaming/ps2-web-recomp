#pragma once

// A game's configuration, as JSON (config.json in the game's configuration folder).
//
//   {
//     "format_version": 1,
//     "game_id": "<the build's game id>",
//     "disc": { "path": "<disc image the player chose>" },
//     "memcards": { "slot1": "slot1.ps2" },
//     "window": { "width": 1280, "height": 720, "fullscreen": false },
//     "graphics": { "render_scale": 2, "widescreen": true, "vsync": false, "effects": "original" },
//     "audio": { "volume": 100, "mute": false, "device": "" },
//     "menu": { "dim": 60, "opacity": 100, "theme": "" },
//     "input": { "keyboard": { "cross": ["Z"], ... }, "controller": { "cross": "a", ... },
//                "deadzone_left": 0, "deadzone_right": 0, "rumble": 100 },
//     "mods": { "enabled": ["<patch file>/<section>", ...] }
//   }
//
// The input bindings name controls and inputs (SDL's key and controller names); a control that is
// not listed keeps its default binding, an empty list or name means it has none.
//
// Memory card paths are relative to the game's memory card folder unless absolute. Keys this
// version does not know are kept when the file is written again, so a later, fuller configuration
// can grow the same file. A file that is not valid JSON is set aside (config.json.bad-<time>) and
// the defaults are used; a file of another game or of a newer format is read but never
// overwritten. Writing goes through a temporary file that then replaces config.json.

#include <nlohmann/json.hpp>

#include <map>
#include <string>
#include <vector>

namespace app {

constexpr int kConfigFormat = 1;
constexpr int kMaxRenderScale = 3;
constexpr int kMaxDeadzone = 50;

struct Config {
    std::string disc_path;
    std::string memcard_slot1 = "slot1.ps2";
    int window_width = 0, window_height = 0;  // 0: the program's default
    bool fullscreen = false;
    int render_scale = 1;   // internal resolution of the GPU renderer, 1 to kMaxRenderScale
    bool widescreen = false;
    bool vsync = false;
    int effects = 0;        // the game's picture effects (host/app/effects.hpp): 0 original, 1 reduced, 2 off
    int volume = 100;       // percent
    bool mute = false;
    std::string audio_device;  // the output device's name; empty: the system's default
    int menu_dim = 60, menu_opacity = 100;  // the in-game menu's backdrop, percent
    std::string menu_theme;  // the menus' look: empty for the game's own, else a console theme name
    std::map<std::string, std::vector<std::string>> keyboard;  // control -> key names
    std::map<std::string, std::string> controller;              // control -> controller input name
    int deadzone_left = 0, deadzone_right = 0;  // percent of the stick's travel, 0 to kMaxDeadzone
    int rumble = 100;                           // percent
    std::vector<std::string> mods_enabled;      // the mods switched on, by id (host/app/mods.hpp)
    nlohmann::json document = nlohmann::json::object();  // everything read, unknown keys included
};

enum class ConfigStatus { loaded, missing, corrupt, wrong_game, newer_format, unreadable };

struct ConfigLoad {
    ConfigStatus status = ConfigStatus::missing;
    bool writable = true;               // false: never overwrite this file
    std::string notice;                 // for a person, empty when there is nothing to say
    std::vector<std::string> defaulted; // keys whose values were unusable and fell back to defaults
};

ConfigLoad load_config(const std::string &file, const std::string &game_id, Config &config);
bool save_config(const std::string &file, const std::string &game_id, Config &config, std::string &error);

}
