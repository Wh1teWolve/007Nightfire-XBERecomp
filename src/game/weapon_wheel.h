#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game {

// the keyboard player's look each frame: the weapon wheel's key held opens the wheel, which then takes the mouse
// (true), and letting it go switches to what it pointed at
bool WeaponWheel(X86Context& ctx, uint32_t player, uint32_t controller);
bool WeaponWheelOpen();

}  // namespace game
