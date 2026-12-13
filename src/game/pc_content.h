#pragma once
#include <cstdint>

namespace game {

// What was brought over from the PC version, for matches with other copies of the game: each has the files its player
// made, and everyone in a match needs the same. A bit for each part, and from kPcMaps on for each map.
constexpr uint32_t kPcFighters = 1, kPcGunsToo = 2, kPcMaps = 0x100;
constexpr uint32_t kFamasToo = 4;  // from the console's own disc, so the option leaves it

uint32_t PcContentHere();  // whose files are there
// what the match may have: here, or in a session what its host has and allows (Options::host_pc_content)
uint32_t PcContent();
void KeepToPcContent();  // each frame the menus of a session are up: what was chosen before and is not allowed goes

}  // namespace game
