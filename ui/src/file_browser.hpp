#pragma once

// The main menu's own file browser for the disc image: folders and .iso files, worked with keys,
// mouse or a controller. It stands in where the system's file dialog is missing (a build without
// one, or a Linux system without the xdg-desktop-portal's file chooser, such as the Steam Deck's
// game mode). Drawn with ImGui inside the UI's frame; nothing here knows the host.

#include <string>

union SDL_Event;

namespace ps2ui::browser {

// Opens in `folder` (the user's home folder when empty or missing).
void open(const std::string &folder);
bool is_open();
void close();

// Keys and controller buttons while open; true: the event belongs to the browser.
bool handle_event(const SDL_Event &event);

// Inside an ImGui frame. True once a file was chosen: its UTF-8 path in `chosen`; the browser closes.
bool draw(std::string &chosen);

}
