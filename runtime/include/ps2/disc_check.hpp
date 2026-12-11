#pragma once

// Checks a disc image before anything boots from it: is it a readable PS2 DVD image, which program
// does its SYSTEM.CNF start, and is that program one this build translated (same name and, when
// known, the same bytes, so another region or revision is told apart)?
//
// It reads the image on its own and leaves the emulated drive (ps2::disc) alone. Every length and
// position read from the image is checked against the image's size, so a damaged or hostile image
// produces a result, never a crash.

#include <cstdint>
#include <string>
#include <vector>

namespace ps2::disc_check {

// A program this build can run, from its manifest. sha256 empty: only the name is compared.
struct Expected {
    std::string program;  // file name as SYSTEM.CNF names it, e.g. SLUS_123.45 or GAME/MAIN.ELF
    std::string serial;   // e.g. SLUS-12345, or empty
    std::string sha256;   // lower-case hex of the program file
};

enum class Result {
    ok,
    not_found,       // no file at that path
    unreadable,      // exists but cannot be opened or read
    not_iso,         // no ISO 9660 volume at sector 16
    raw_sectors,     // a raw 2352-byte image (BIN), which the drive does not read
    incomplete,      // shorter than its own volume says
    damaged,         // a structure points outside the image or cannot be read
    no_system_cnf,   // not a PS2 disc: no SYSTEM.CNF
    no_boot2,        // SYSTEM.CNF names no BOOT2 program
    program_missing, // the program SYSTEM.CNF names is not on the disc
    wrong_game,      // another program than this build translated (other game or region)
    wrong_revision,  // the right name, other bytes
};

struct Report {
    Result result = Result::unreadable;
    std::string boot;     // BOOT2 value, e.g. cdrom0:\SLUS_123.45;1
    std::string program;  // e.g. SLUS_123.45
    std::string serial;   // e.g. SLUS-12345, empty when the name is not a serial
    std::string region;   // e.g. NTSC-U/C, empty when unknown
    std::string sha256;
    std::string detail;   // technical detail: system error, sector, sizes
    int match = -1;       // index into the expected list when result is ok
    std::vector<std::uint8_t> executable;  // the program's bytes when result is ok
};

Report inspect(const std::string &image_utf8, const std::vector<Expected> &expected);

// BOOT2 value of a SYSTEM.CNF text; spaces or tabs may surround '='. Empty when there is none.
std::string boot_line(const std::string &system_cnf);
// cdrom0:\SLUS_123.45;1 -> SLUS_123.45 (folders are kept, with '/')
std::string program_of(const std::string &boot);
// SLUS_123.45 -> SLUS-12345; empty when the name does not look like a serial
std::string serial_of(const std::string &program);
// SLUS-12345 -> NTSC-U/C; empty when unknown
std::string region_of(const std::string &serial);

// One or two sentences for a person, in English.
std::string describe(const Report &report, const std::vector<Expected> &expected);

}
