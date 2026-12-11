#pragma once

// The build's manifest (scripts/manifest.py writes it, CMake embeds it): the game's title and id,
// the executables the build translated with their serials and SHA-256, and optional branding.
// A build without one falls back to the names the translated code registered, without checksums.

#include "ps2/disc_check.hpp"

#include <string>
#include <vector>

namespace app {

struct Manifest {
    bool embedded = false;   // false: built without a manifest
    std::string title = "PS2 Recomp";
    std::string game_id;
    bool boot_from_disc = true;  // false: the build's boot program is not the disc's own
    std::string theme = "ps2";
    // branding a port may add; the main menu shows what it supports
    std::string subtitle, accent_color, logo;
    std::vector<ps2::disc_check::Expected> programs;
    std::string problem;     // what was wrong with the embedded manifest, if anything
};

Manifest load_manifest();
Manifest parse_manifest(const std::string &text);

}
