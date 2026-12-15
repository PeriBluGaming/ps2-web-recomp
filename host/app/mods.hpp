#pragma once

// Mods: PCSX2 patch files (.pnach) in the build's mods folder (next to the program) and in the
// player's (the game's configuration folder). Each [section] of a file is a mod of its own that the
// player switches on or off; patch lines before the first section make one mod named after the
// file. Nothing here draws anything: the main menu shows the list (ps2ui::ModsHost).
//
// A patch either changes data or a word of the code this build translated. Data patches take
// effect when the game starts, the way --patches applies them. A code patch would change memory
// but not the translated code, so a mod with one cannot be switched on here: it needs a port
// translated again with it (scripts/port.py --pnach).

#include "ps2/system.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace app::mods {

struct Mod {
    std::string id;           // "<file name>" or "<file name>/<section>", what the configuration keeps
    std::string name;         // the section, or the file's game title or name
    std::string author, description;
    std::string file;         // the file's path
    bool player = false;      // from the player's folder
    bool code = false;        // changes translated code (see above)
    bool restore = false;     // "restore=on": switched off, its writes put back what they found
    std::vector<ps2::Patch> patches;
    std::vector<std::string> skipped;  // lines left out, for a person ("line 12: IOP patch")
};

// The mods of one file's text, in the order of the file, without telling code from data.
std::vector<Mod> parse(const std::string &text, const std::string &file_name);
// Marks a mod that writes into translated code.
void classify(Mod &mod, const std::function<bool(std::uint32_t)> &is_code);

// PCSX2 names patch files by the boot program's CRC (an XOR of its words), with or without the
// serial in front: "SLES-54027_1A2B3C4D.pnach", "1A2B3C4D.pnach". A name that says another game or
// another version of the program is not used; `crc` 0 means unknown. `why` says what was wrong.
std::uint32_t program_crc(const std::vector<std::uint8_t> &elf);
bool made_for(const std::string &file_name, const std::string &game_id, std::uint32_t crc, std::string &why);

struct Folder {
    std::string path;
    bool player = false;
};
struct Found {
    std::vector<Mod> mods;
    std::vector<std::string> problems;  // files left out, for a person
};
// Reads the .pnach files of the folders (missing folders are fine). A player's file with the name
// of one of the build's replaces it.
Found scan(const std::vector<Folder> &folders, const std::string &game_id, std::uint32_t crc,
           const std::function<bool(std::uint32_t)> &is_code);

// The patches of the mods switched on that can take effect here (no code mods), in list order.
std::vector<ps2::Patch> runtime_patches(const std::vector<Mod> &mods, const std::vector<std::string> &enabled);

}
