#pragma once
#include <cstdint>

#include "common/weapon_wheel.h"
#include "xdk/hle.h"

// What the kill feed (common/kill_feed.h) shows of a match: the deaths match_stats.cpp finds in the game's score, in
// a match over the network too as each copy counts them, and what is done for the mode, from the mode's things and
// what the players carry as this copy sees them.
namespace game {

void StartKillFeed();  // a match is made
// someone died this frame: by -1 for nobody or their own doing; the weapon without a name where it is not known
void FeedDeath(X86Context& ctx, int by, uint32_t victim, const wheel::Item& weapon, bool head = false);  // head: a headshot
void KillFeedFrame(X86Context& ctx);  // each frame, after the deaths

}  // namespace game
