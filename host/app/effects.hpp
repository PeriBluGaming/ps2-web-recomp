#pragma once

// A game's picture effects that the player can turn down: an effects file next to the program
// (effects/<serial>_<CRC>.ini, named like a PCSX2 patch file) describes the GS draws that make
// them. The Graphics menu then offers "Original", "Reduced" (half the draws' FIX blend factor)
// and "Off" (the draws left out); without a file the row says the game has none.
//
//   ; comment
//   name=Light effects
//   description=Glow and rays of light the game lays over the picture.
//   draw=sprite frame=50 texture=1400 format=CT16S blend=68
//
// A draw line matches GS draws by the fields it names, all others match anything: the primitive
// (point, line, linestrip, triangle, tristrip, trifan, sprite), FRAME's FBP (frame=) and FBW
// (width=), TEX0's TBP0 (texture=) and PSM (format=: CT32, CT24, CT16, CT16S, T8, T4, T8H, T4HL,
// T4HH, Z32, Z24, Z16, Z16S) and ALPHA's low byte (blend=). Numbers are hexadecimal, as in the GS
// registers.

#include "ps2/system.hpp"

#include <string>
#include <vector>

namespace app::effects {

struct Effects {
    std::string name, description;     // empty name: no file
    std::vector<ps2::EffectRule> rules;
    std::vector<std::string> problems;  // lines or files left out, for a person
};

// The text of one file.
Effects parse(const std::string &text, const std::string &file_name);
// The file in the folder made for this game (missing folder or file: no effects).
Effects find(const std::string &folder, const std::string &game_id, std::uint32_t crc);

}
