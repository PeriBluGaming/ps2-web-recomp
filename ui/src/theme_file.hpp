#pragma once

// A game's look for the menus, from theme.ini files:
//
//   [theme]
//   base = ps2                 ; one of recomp-ui's console themes
//   background = background.png ; PNG, shown behind the main menu (relative to this file)
//   background_dim = 45        ; percent the background is darkened behind the menu
//   logo = logo.png            ; PNG, shown beside the main menu where there is room
//   menu_opacity = 92          ; percent, the main menu's panels
//
//   [colors]
//   accent = #E8452C           ; recomp-ui's colour tokens, #RRGGBB or #RRGGBBAA
//
// Several files can be read in order (the build's, then the player's); a later file's keys win,
// keys it does not set keep the earlier values. Nothing here draws or checks the pictures.

#include <string>
#include <vector>

namespace ps2ui::theme {

struct Look {
    std::string base;           // console theme name; empty: keep the build's
    std::string colors;         // the [colors] entries of every file, in order, as recomp-ui reads them
    std::string background;     // UTF-8 path, empty for none
    std::string logo;
    int background_dim = -1;    // percent, -1: the default
    int menu_opacity = -1;
    std::vector<std::string> files;     // the files that were read
    std::vector<std::string> problems;  // lines that were skipped, for the log
};

// Reads `text` as the file `path` (its folder anchors relative picture paths) into `look`.
void read(const std::string &text, const std::string &path, Look &look);
// Reads the files that exist, in order.
Look load(const std::vector<std::string> &paths);

// The console themes a player can choose besides the game's own: name and label.
struct Choice {
    const char *name, *label;
};
const std::vector<Choice> &choices();

}
