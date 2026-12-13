#pragma once

// Save states of the game that runs: a quick slot on F5 (save) and F8 (load), and numbered slots
// on the in-game menu's Save states page. The files are the runtime's machine states
// (ps2::request_state_operation), one per slot, in a folder of the player's game data.

#include <string>

namespace save_states {

constexpr int kSlots = 5;  // numbered slots besides the quick slot (0)

// Where the slot files go, before the game starts; the folder is made on the first save.
void start(const std::string &folder);

// The slot's file, and when it was written for a person ("13.12.2026 18:40"); empty: none.
std::string slot_file(int slot);
std::string when(int slot);

// Asks the emulation for a save or a load; false while another one is still under way.
bool save(int slot);
bool load(int slot);

// F5 and F8 in the game (the window's game hook).
void on_key(int scancode);
// On the UI thread, each turn of its loop: tells the player how a save or load went.
void tick();

}
