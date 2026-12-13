#pragma once
#include <cstdint>

namespace game {

// Where the light on a player's scope comes from, for the gleams on its glass (Glass in d3d/glass_hlsl.h), as a
// sprite's red, green and blue: 11 bits its way round the glass, a turn from the right on downward, 9 bits how far off
// the way the player looks it is, half a turn, and 4 bits how strong.
uint32_t ScopeLight(uint32_t player);  // by number

}  // namespace game
