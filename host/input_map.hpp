#pragma once

// What the keyboard and the game controller do on the emulated PS2 pad: the player's bindings.
//
// Controls 0 to kPadControls - 1 are the pad's 16 buttons, in the order of their bits in the pad's
// button word (control c is bit c); the keyboard and the controller can both drive them. The last
// eight are the analog sticks' directions, for the keyboard only (a controller's sticks drive the
// pad's sticks directly). The defaults are the bindings the window host always had.
//
// Names are SDL's: key names as SDL_GetScancodeName gives them ("Z", "Keypad 4"), controller
// inputs as SDL_GameControllerGetStringForButton / ...ForAxis ("a", "leftshoulder",
// "lefttrigger"), so a saved configuration reads the same on every system.

#include <map>
#include <string>
#include <vector>

namespace input {

constexpr int kControls = 24;
constexpr int kPadControls = 16;
constexpr int kKeysPerControl = 2;
// A controller input: an SDL game controller button, or kTrigger + an SDL axis (the two triggers).
constexpr int kTrigger = 100;
constexpr int kNone = -1;

enum Stick { kLeftStickLeft = 16, kLeftStickRight, kLeftStickUp, kLeftStickDown, kRightStickLeft, kRightStickRight, kRightStickUp, kRightStickDown };

const char *control_id(int control);     // "cross", for the configuration
const char *control_label(int control);  // "Cross", for people
int control_from_id(const std::string &id);  // kNone when unknown

struct Map {
    std::vector<int> keys[kControls];  // SDL scancodes, at most kKeysPerControl each
    int pad[kPadControls];             // a controller input or kNone
    int deadzone[2] = {0, 0};          // left and right stick, percent of the full deflection
    int rumble = 100;                  // percent
};

Map defaults();

std::string key_name(int scancode);   // "" for none; the key's place, the same on every layout
// What the key at that place says on the keyboard in use ("Y" for the place of Z on a German
// keyboard), for people; the configuration keeps key_name.
std::string key_label(int scancode);
int key_from_name(const std::string &name);  // kNone when unknown
std::string pad_name(int input);
int pad_from_name(const std::string &name);

// What a row shows: "Z, Keypad 4", "A", "Left trigger", or "Not set".
std::string keys_text(const Map &map, int control);
std::string pad_text(const Map &map, int control);

// Binds `scancode` (or a controller input) to `control` alone: it leaves any other control that had
// it. Returns what a person should know, such as "Z no longer does Square", or "".
std::string bind_key(Map &map, int control, int scancode);
std::string bind_pad(Map &map, int control, int input);

// The bindings as the configuration keeps them (control id -> names). Reading starts from `map`:
// a control that is not listed keeps its binding, a name that is not known is left out (a
// controller name that is not known keeps the control's binding).
using KeyNames = std::map<std::string, std::vector<std::string>>;
using PadNames = std::map<std::string, std::string>;
void read_names(Map &map, const KeyNames &keys, const PadNames &pad);
void write_names(const Map &map, KeyNames &keys, PadNames &pad);

// Keys the window host keeps for itself (F1, F2, F9, F11, Escape): never bound to the pad.
bool reserved_key(int scancode);

}
