#pragma once
#include <cstdint>

// The missions go without the shaver grenade: it is not handed out (0xBA5E0) and one from an older save is put away.
namespace game {

bool NoShaver(uint32_t weapon);     // whether a weapon about to be given is one, in a mission
void DropShaver(uint32_t player);  // the player's first-person weapon was updated (0xBCAA0)

}  // namespace game
