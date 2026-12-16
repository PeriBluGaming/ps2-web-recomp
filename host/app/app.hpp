#pragma once

// The main menu path of a UI build: the program starts without a game named on the command line,
// shows its main menu in the game's window, and starts the game from the disc image the player
// picked, in the same window, on the same WebGPU device and surface.
//
//   start -> configuration and manifest -> window, graphics, UI -> main menu
//         -> Play: check the disc image, boot from it, run (the in-game menu pauses it)
//         -> Return to main menu: save the memory card and configuration, start again with --menu
//         -> Quit: save the configuration and leave

#include <string>

namespace app {

struct MenuArgs {
    bool widescreen = false;  // --widescreen: 16:9 for this run, whatever the settings say
    bool play = false;        // --play: start the game at once (the restart that applies a new resolution)
    std::string disc;         // --disc <image>: the disc image a launcher hands over, chosen for this run
};

// register_generated_code() must have run. Returns the exit code; once the game started it does
// not return (the window host exits the process when the game ends).
int run_main_menu(const MenuArgs &args = {});

}
