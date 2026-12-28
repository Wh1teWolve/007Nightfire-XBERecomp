#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game {

// the keyboard player's look each frame: the weapon wheel's key held opens the wheel, which then takes the mouse
// (true), and letting it go switches to what it pointed at
bool WeaponWheel(X86Context& ctx, uint32_t player, uint32_t controller);
bool WeaponWheelOpen();
// The missions' short ways to two gadgets: the action button held for a second where the grapple's card shows takes the
// grapple out, and the scoreboard's key the phone, or puts it back for what was in hand before. Each frame of the player.
void GadgetKeys(X86Context& ctx, uint32_t player);

}  // namespace game
