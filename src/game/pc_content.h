#pragma once
#include <cstdint>

namespace game {

// What was brought over from the PC version, for matches with other copies of the game: each has the files its player
// made, and everyone in a match needs the same. A bit for each part, and from kPcMaps on for each map.
// RetroWars's have three bits, and from kRetroMade on the number their files were made as (MADE_AS in
// tools/retrowars/import_retrowars.py), so that files made differently do not meet. Copies older than 1.7 know none of
// those bits and stay out by themselves.
constexpr uint32_t kPcFighters = 1, kPcGunsToo = 2, kPcMaps = 0x100;
constexpr uint32_t kPcSnow = 0x80;   // Zoe in her snowsuit, made after the others: a match goes on without her, as without the FAMAS
constexpr uint32_t kFamasToo = 4;  // from the console's own disc, so the option leaves it
constexpr uint32_t kRetroGunsToo = 8, kRetroFighters = 0x10, kRetroMaps = 0x20;
// one more of its maps, which few have: a match asks for it only while it is the map chosen
constexpr uint32_t kRetroOwnMap = 0x40;
constexpr uint32_t kRetroParts = kRetroGunsToo | kRetroFighters | kRetroMaps;
constexpr uint32_t kRetroMade = 1u << 20, kRetroMadeMask = ~(kRetroMade - 1);
constexpr uint32_t kRetroMadeNow = 11;  // the MADE_AS this version makes them as (CMakeLists.txt holds the two together)
constexpr uint32_t kAllOfPc = ~(kFamasToo | kPcSnow | kRetroParts | kRetroOwnMap | kRetroMadeMask);

uint32_t PcContentHere();  // whose files are there
bool RetroWarsWhole();     // all of RetroWars's are, with their number: matches with other copies need that
// what the match may have: here, or in a session what its host has and allows (Options::host_pc_content, host_retrowars)
uint32_t PcContent();
// what is not here of what a host asks for
struct Missing {
    // RetroWars's are here, made as another number; or all but the map chosen
    bool pc = false, retro = false, retro_other = false, retro_map = false;
    bool Any() const { return pc || retro || retro_other || retro_map; }
};
Missing MissingOf(uint32_t asked);
void KeepToPcContent();  // each frame the menus of a session are up: what was chosen before and is not allowed goes

}  // namespace game
