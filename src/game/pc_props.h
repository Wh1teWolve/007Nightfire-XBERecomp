#pragma once
#include <cstdint>
#include <span>

#include "xdk/hle.h"

namespace game {

// What stands about in the PC version's maps and breaks there: vases and plates come apart, desks, chairs, keyboards and
// boards are wrecks from then on, chandeliers, lanterns, scrolls and paintings swing or fall. The converter makes each a
// thing of the kind of the game's windows with a mesh named "brk" and a number (tools/pc_maps/convert.py), so that the
// game finds what hits it and counts its health, and tells at the end of the map's .vis how it breaks. Game thread.
void LoadPcProps(std::span<const uint8_t> told);  // of the map being loaded, none for one that tells nothing

bool IsPcProp(uint32_t thing);
// one's health is gone, or a hit made one swing (what 0x1FEE0 is called for): true if it was one of these
bool PcPropBreaks(X86Context& ctx, uint32_t thing, uint32_t hit);
void PcPropBrokenElsewhere(X86Context& ctx, uint32_t number);  // on another copy of the match

void PosePcProp(X86Context& ctx, uint32_t item);  // before an item is drawn: its corners where they are now

}  // namespace game
