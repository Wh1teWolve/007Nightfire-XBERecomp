#pragma once
#include <cstdint>

// A shot through a scope kicks the view and the scope up a little, and both come back to where they were.
namespace game {

void ScopeShot(uint32_t shooter, uint32_t record);  // a round left the shooter's weapon, of this record
// round the player's look each frame (mouse.cpp): the look works on the view as it is without the kick
void LiftScopeKick(uint32_t controller);
void AddScopeKick(uint32_t controller);
float ScopeKick(uint32_t player);  // how far up the scope is off the view's middle, in halves of its height

}  // namespace game
