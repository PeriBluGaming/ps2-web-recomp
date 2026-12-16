#pragma once

// Translated game code from a library built on the player's machine (see game_dll.cpp).
// register_generated_code() and register_generated_vu() load it on first use.

namespace game_dll {

// "<program> --prepare ..." : runs ps2prepare from the program's folder; returns its exit code.
int prepare(int argc, char **argv);

}
