#pragma once

#include <cstdint>

namespace game {

// The models some guns have on the ground and in others' hands come with paler pictures than the one in the player's
// hands. mesh: one about to be drawn; if it is such a gun's, its parts get the pictures of the same name of the latter.
void MatchGroundGun(uint32_t mesh);

}  // namespace game
