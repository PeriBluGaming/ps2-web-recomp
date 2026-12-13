#include "input_map.hpp"

#include <SDL.h>

#include <algorithm>
#include <cstring>

namespace input {

namespace {

struct Control {
    const char *id, *label;
};

// control c is bit c of the pad's button word, then the sticks' directions
constexpr Control kControlsTable[kControls] = {
    {"select", "Select"},
    {"l3", "L3"},
    {"r3", "R3"},
    {"start", "Start"},
    {"up", "D-pad up"},
    {"right", "D-pad right"},
    {"down", "D-pad down"},
    {"left", "D-pad left"},
    {"l2", "L2"},
    {"r2", "R2"},
    {"l1", "L1"},
    {"r1", "R1"},
    {"triangle", "Triangle"},
    {"circle", "Circle"},
    {"cross", "Cross"},
    {"square", "Square"},
    {"lstick_left", "Left stick left"},
    {"lstick_right", "Left stick right"},
    {"lstick_up", "Left stick up"},
    {"lstick_down", "Left stick down"},
    {"rstick_left", "Right stick left"},
    {"rstick_right", "Right stick right"},
    {"rstick_up", "Right stick up"},
    {"rstick_down", "Right stick down"},
};

void remove(std::vector<int> &keys, int scancode) { keys.erase(std::remove(keys.begin(), keys.end(), scancode), keys.end()); }

}

const char *control_id(int c) { return c >= 0 && c < kControls ? kControlsTable[c].id : ""; }
const char *control_label(int c) { return c >= 0 && c < kControls ? kControlsTable[c].label : ""; }

int control_from_id(const std::string &id) {
    for (int c = 0; c < kControls; ++c)
        if (id == kControlsTable[c].id) return c;
    return kNone;
}

Map defaults() {
    Map m;
    const auto key = [&](int c, std::initializer_list<SDL_Scancode> keys) {
        for (SDL_Scancode k : keys) m.keys[c].push_back(k);
    };
    // the window host's bindings before they could be changed
    key(4, {SDL_SCANCODE_UP});
    key(6, {SDL_SCANCODE_DOWN});
    key(7, {SDL_SCANCODE_LEFT});
    key(5, {SDL_SCANCODE_RIGHT});
    key(14, {SDL_SCANCODE_Z});
    key(13, {SDL_SCANCODE_X});
    key(15, {SDL_SCANCODE_A});
    key(12, {SDL_SCANCODE_S});
    key(10, {SDL_SCANCODE_Q});
    key(11, {SDL_SCANCODE_W});
    key(8, {SDL_SCANCODE_1});
    key(9, {SDL_SCANCODE_2});
    key(3, {SDL_SCANCODE_RETURN});
    key(0, {SDL_SCANCODE_BACKSPACE});
    key(kLeftStickLeft, {SDL_SCANCODE_J});
    key(kLeftStickRight, {SDL_SCANCODE_L});
    key(kLeftStickUp, {SDL_SCANCODE_I});
    key(kLeftStickDown, {SDL_SCANCODE_K});
    key(kRightStickLeft, {SDL_SCANCODE_4, SDL_SCANCODE_KP_4});
    key(kRightStickRight, {SDL_SCANCODE_6, SDL_SCANCODE_KP_6});
    key(kRightStickUp, {SDL_SCANCODE_8, SDL_SCANCODE_KP_8});
    key(kRightStickDown, {SDL_SCANCODE_5, SDL_SCANCODE_KP_5});
    std::fill(std::begin(m.pad), std::end(m.pad), kNone);
    m.pad[14] = SDL_CONTROLLER_BUTTON_A;
    m.pad[13] = SDL_CONTROLLER_BUTTON_B;
    m.pad[15] = SDL_CONTROLLER_BUTTON_X;
    m.pad[12] = SDL_CONTROLLER_BUTTON_Y;
    m.pad[10] = SDL_CONTROLLER_BUTTON_LEFTSHOULDER;
    m.pad[11] = SDL_CONTROLLER_BUTTON_RIGHTSHOULDER;
    m.pad[8] = kTrigger + SDL_CONTROLLER_AXIS_TRIGGERLEFT;
    m.pad[9] = kTrigger + SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
    m.pad[1] = SDL_CONTROLLER_BUTTON_LEFTSTICK;
    m.pad[2] = SDL_CONTROLLER_BUTTON_RIGHTSTICK;
    m.pad[0] = SDL_CONTROLLER_BUTTON_BACK;
    m.pad[3] = SDL_CONTROLLER_BUTTON_START;
    m.pad[4] = SDL_CONTROLLER_BUTTON_DPAD_UP;
    m.pad[6] = SDL_CONTROLLER_BUTTON_DPAD_DOWN;
    m.pad[7] = SDL_CONTROLLER_BUTTON_DPAD_LEFT;
    m.pad[5] = SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
    return m;
}

std::string key_name(int scancode) {
    if (scancode <= SDL_SCANCODE_UNKNOWN || scancode >= SDL_NUM_SCANCODES) return {};
    const char *name = SDL_GetScancodeName(static_cast<SDL_Scancode>(scancode));
    return name ? name : "";
}

std::string key_label(int scancode) {
    if (scancode <= SDL_SCANCODE_UNKNOWN || scancode >= SDL_NUM_SCANCODES) return {};
    const char *name = SDL_GetKeyName(SDL_GetKeyFromScancode(static_cast<SDL_Scancode>(scancode)));
    return name && *name ? name : key_name(scancode);
}

int key_from_name(const std::string &name) {
    if (name.empty()) return kNone;
    const SDL_Scancode s = SDL_GetScancodeFromName(name.c_str());
    return s == SDL_SCANCODE_UNKNOWN ? kNone : static_cast<int>(s);
}

std::string pad_name(int input) {
    const char *name = nullptr;
    if (input >= kTrigger) name = SDL_GameControllerGetStringForAxis(static_cast<SDL_GameControllerAxis>(input - kTrigger));
    else if (input >= 0) name = SDL_GameControllerGetStringForButton(static_cast<SDL_GameControllerButton>(input));
    return name ? name : "";
}

int pad_from_name(const std::string &name) {
    if (name.empty()) return kNone;
    const SDL_GameControllerButton b = SDL_GameControllerGetButtonFromString(name.c_str());
    if (b != SDL_CONTROLLER_BUTTON_INVALID) return b;
    const SDL_GameControllerAxis a = SDL_GameControllerGetAxisFromString(name.c_str());
    if (a == SDL_CONTROLLER_AXIS_TRIGGERLEFT || a == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) return kTrigger + a;
    return kNone;
}

std::string keys_text(const Map &m, int c) {
    if (c < 0 || c >= kControls || m.keys[c].empty()) return "Not set";
    std::string text;
    for (int k : m.keys[c]) text += (text.empty() ? "" : ", ") + key_label(k);
    return text;
}

namespace {

std::string input_text(int input) {
    switch (input) {
    case SDL_CONTROLLER_BUTTON_A: return "A (bottom)";
    case SDL_CONTROLLER_BUTTON_B: return "B (right)";
    case SDL_CONTROLLER_BUTTON_X: return "X (left)";
    case SDL_CONTROLLER_BUTTON_Y: return "Y (top)";
    case SDL_CONTROLLER_BUTTON_BACK: return "Back / Select";
    case SDL_CONTROLLER_BUTTON_GUIDE: return "Guide";
    case SDL_CONTROLLER_BUTTON_START: return "Start";
    case SDL_CONTROLLER_BUTTON_LEFTSTICK: return "Left stick press";
    case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return "Right stick press";
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return "Left bumper";
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return "Right bumper";
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return "D-pad up";
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return "D-pad down";
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return "D-pad left";
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return "D-pad right";
    case kTrigger + SDL_CONTROLLER_AXIS_TRIGGERLEFT: return "Left trigger";
    case kTrigger + SDL_CONTROLLER_AXIS_TRIGGERRIGHT: return "Right trigger";
    default: return pad_name(input);
    }
}

}

std::string pad_text(const Map &m, int c) {
    if (c < 0 || c >= kPadControls || m.pad[c] == kNone) return "Not set";
    return input_text(m.pad[c]);
}

std::string bind_key(Map &m, int c, int scancode) {
    if (c < 0 || c >= kControls) return {};
    std::string note;
    for (int other = 0; other < kControls; ++other) {
        if (other == c || std::find(m.keys[other].begin(), m.keys[other].end(), scancode) == m.keys[other].end()) continue;
        remove(m.keys[other], scancode);
        note = key_label(scancode) + " no longer does " + control_label(other) + ".";
    }
    m.keys[c] = {scancode};
    return note;
}

std::string bind_pad(Map &m, int c, int input) {
    if (c < 0 || c >= kPadControls) return {};
    std::string note;
    for (int other = 0; other < kPadControls; ++other) {
        if (other == c || m.pad[other] != input) continue;
        m.pad[other] = kNone;
        note = input_text(input) + " no longer does " + control_label(other) + ".";
    }
    m.pad[c] = input;
    return note;
}

void read_names(Map &m, const KeyNames &keys, const PadNames &pad) {
    for (const auto &[id, names] : keys) {
        const int c = control_from_id(id);
        if (c == kNone) continue;
        m.keys[c].clear();
        for (const std::string &name : names) {
            const int k = key_from_name(name);
            if (k != kNone && !reserved_key(k) && m.keys[c].size() < kKeysPerControl &&
                std::find(m.keys[c].begin(), m.keys[c].end(), k) == m.keys[c].end())
                m.keys[c].push_back(k);
        }
    }
    for (const auto &[id, name] : pad) {
        const int c = control_from_id(id);
        if (c == kNone || c >= kPadControls) continue;
        if (name.empty()) m.pad[c] = kNone;
        else if (const int in = pad_from_name(name); in != kNone) m.pad[c] = in;
    }
}

void write_names(const Map &m, KeyNames &keys, PadNames &pad) {
    keys.clear();
    pad.clear();
    for (int c = 0; c < kControls; ++c) {
        std::vector<std::string> &names = keys[control_id(c)];
        for (int k : m.keys[c]) names.push_back(key_name(k));
        if (c < kPadControls) pad[control_id(c)] = m.pad[c] == kNone ? std::string() : pad_name(m.pad[c]);
    }
}

bool reserved_key(int scancode) {
    return scancode == SDL_SCANCODE_F1 || scancode == SDL_SCANCODE_F2 || scancode == SDL_SCANCODE_F5 || scancode == SDL_SCANCODE_F8 ||
           scancode == SDL_SCANCODE_F9 || scancode == SDL_SCANCODE_F11 ||
           scancode == SDL_SCANCODE_ESCAPE;
}

}
