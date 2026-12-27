#pragma once
#include <cstdint>
#include <span>

#include "xdk/hle.h"

namespace game {

// Randomize, a choice among a match's weapons: whatever has it is another weapon each time. On a place of the weapon set
// (weapon_sets.cpp) a new one lies on the map each time the last was taken, and in a loadout (loadouts.cpp) a new one
// comes with each life.
constexpr uint32_t kRandomize = 0x1FF;  // among Custom's numbers, past the PC guns'

// a LAN or online match's, from the host: everyone has to have the same guns in the same records. 0 for one of our own.
void SeedRandomWeapons(uint32_t seed);
uint32_t NewRandomSeed();
uint32_t RandomWeaponsSeed();  // that one, or a new one each time

// a match's weapons are picked (0xA8030, weapon_sets.cpp), the set's and the loadouts' PC guns lent their records: those
// that Randomize gives come from the choices, and more of the PC guns are lent records, as many as there are. Fixed are
// the console weapons the match has anyway.
void PrepareRandomWeapons(std::span<const uint32_t> choices, std::span<const uint32_t> fixed);
void NoRandomWeapons();

// the record of one, another than the last given; one to come into the match with is none that is thrown or laid
uint32_t RandomWeapon(bool to_start_with, uint32_t other_than = 0);

uint32_t NextRandomPickup();         // the record of the next one laid, the same on every copy of a match
void RandomPickup(uint32_t pickup);  // one just laid has another weapon each time
void RollRandomPickup(X86Context& ctx, uint32_t pickup, uint32_t own);  // each pickup's frame

}  // namespace game
