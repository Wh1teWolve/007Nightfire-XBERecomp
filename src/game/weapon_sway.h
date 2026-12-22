#pragma once
#include <cstdint>

namespace game {
// after the game has placed the player's first-person weapon this frame
void SwayWeapon(uint32_t player);
// how far the weapon of the view of that index trails now, metres left and up; false with the setting off
bool WeaponSwayOf(uint32_t view, float off[2]);
}  // namespace game
