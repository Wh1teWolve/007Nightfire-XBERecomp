#pragma once
#include "xdk/hle.h"

namespace game {
// the aim button as the game reads it for a player: not pressed where aiming makes no sense (aim_input.cpp)
bool AimHeldBack(uint32_t player);
}  // namespace game
