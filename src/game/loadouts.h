#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "game/weapon_sets.h"
#include "xdk/hle.h"

// Loadouts: what the players of a match start with, two weapons each, picked from up to five; either may be Randomize
// (random_weapons.h), another each time. With them on, a line under
// the middle of a player's view says for a few seconds after each time it comes into the match how to open the list,
// at the top left, and the one taken there is that player's weapons at once and each time after. Computer players take
// one at random each time. Chosen on the Weapons and Loadout page (weapon_sets.cpp), where the map's weapons can be
// left out of the match as well; in a LAN or online match everyone has the host's.
namespace game {

struct Loadout {
    uint32_t first = 0, second = 0;  // weapons by Custom's numbers, the PC guns from kPcGun; the second 0 for none
};
constexpr size_t kMostLoadouts = 5;
constexpr size_t kMostOffered = 7;  // Bomb Defusal's list, which has loadouts of its own (bomb_mode.h)

// as chosen here: the first loadout is the weapon set's starting weapon and its second until it is changed
std::vector<Loadout> OwnLoadouts();  // the first's weapons 0 while it is the set's
void SetOwnLoadouts(const std::vector<Loadout>& loadouts);  // kept until the game closes, as the two switches:
                                                            // each run starts with one loadout, Loadouts off
bool OwnLoadoutsOn();
void SetOwnLoadoutsOn(bool on);
bool OwnMapWeapons();  // weapons lie about the map
void SetOwnMapWeapons(bool on);

// for a LAN or online match, whose guests have the host's
struct LoadoutRules {
    bool on = false;
    bool map_weapons = true;
    std::vector<Loadout> loadouts;
};
LoadoutRules OwnLoadoutRules();
void SetMatchLoadoutRules(std::optional<LoadoutRules> rules);  // the host's, none without
bool MatchMapWeapons();

// a match's weapons are picked (0xA8030, weapon_sets.cpp): the set's as records, the PC guns' lent
void PrepareLoadouts(const MatchWeapons& set);
void LoadoutsNewRound();  // everyone is about to be put back: they come in anew, with what they choose now
// the console's weapons the loadouts of the match to come have, which the set's PC guns may not be lent: that comes first
std::vector<uint32_t> LoadoutConsoleWeapons();
bool LoadoutsRandomize();  // one of the match's has a weapon that is another each time

// in a match with loadouts, the record the starting weapon's places on the map have: the first loadout's first weapon
// when it is not the set's own, else 0 (the set's, as the game lays it)
uint32_t LoadoutStartWeapon();

// each frame, once the players' input is read (keyboard.cpp): weapons given, the list opened and taken from
void LoadoutsFrame(X86Context& ctx);

}  // namespace game
