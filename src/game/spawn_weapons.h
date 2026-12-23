#pragma once
#include <cstdint>

// Who decides what a player of a match comes into it with. Gun Game, and other modes with weapons of their own, come
// first; then the loadouts (loadouts.cpp); then the weapon set's starting weapon, as the game has it.
namespace game {

// a mode that gives everyone its own weapons: its name and how, for the Weapons and Loadout page, which it locks
struct WeaponsMode {
    const char* name;  // "Gun Game"
    const char* how;   // a line under "Controlled by the game mode"; its %d is Sharpshooter's seconds
};
const WeaponsMode* ModeWithWeapons();  // the mode chosen, or the match's; null for none

bool ModeSpawnWeapons();  // a mode gives everyone its own weapons: loadouts stay out of the match, the page is locked

// the record a player of this slot starts with, 0 for the set's own; the weapon after it comes in its next frame
// (gun_game.cpp's spawn hooks ask, loadouts.cpp answers)
uint32_t SpawnFirstWeapon(uint32_t slot);

}  // namespace game
