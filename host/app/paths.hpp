#pragma once

// Where the program lives and where it keeps a game's configuration and memory cards.
//
// The default is the operating system's folder for application data: %APPDATA% (the roaming
// AppData folder) on Windows, $XDG_CONFIG_HOME and $XDG_DATA_HOME on Linux, Application Support
// on macOS. A file named portable.txt next to the executable switches to portable mode: everything
// goes into a userdata folder next to the executable instead. Both are found from the executable's
// real location, never from the current working directory.

#include <string>

namespace app {

// UTF-8; empty when the system does not say.
std::string executable_path();
std::string executable_dir();

struct Storage {
    bool portable = false;
    std::string config_dir;   // holds config.json
    std::string config_file;
    std::string memcard_dir;  // holds the memory cards
    bool writable = false;
    std::string error;        // why it is not writable, for a person
};

// Finds (and creates) the folders for one game; game_id names its subfolder.
Storage find_storage(const std::string &game_id);

// A game id made safe as a folder name.
std::string folder_name(const std::string &game_id);

}
