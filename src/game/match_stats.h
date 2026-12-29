#pragma once
#include <cstdint>

#include "common/weapon_wheel.h"
#include "xdk/hle.h"

// What each player of this copy did in a multiplayer match, for the strip under its results (scoreboard.cpp)
namespace game {

struct PlayerStats {
    int shots = 0, hits = 0;  // pulls of the trigger, not a shotgun's pellets; explosives are left out
    int streak = 0;           // the most kills without a death between them
    int weapon_kills = 0;     // with the weapon it killed most with
    wheel::Item weapon;       // as the wheel shows one
};

void StartMatchStats();                // a match is made
void MatchStatsFrame(X86Context& ctx);  // each frame, once the network's deaths are counted
PlayerStats StatsOf(uint32_t slot);    // in the match, or the last one

// from the hooks on rounds and blasts
void StatsRound(uint32_t round, uint32_t shooter, uint32_t record);  // one was made
void StatsContact(uint32_t round, uint32_t character, uint32_t contact);  // it touched a living character, there
void StatsBurst(uint32_t what);                                      // something went off
uint32_t KillWeapon(uint32_t by, uint32_t victim);  // the weapon of a kill just made
void StatsBlast(uint32_t shooter, uint32_t character);               // and reached a character

}  // namespace game
