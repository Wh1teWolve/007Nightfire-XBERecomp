#pragma once
#include <cstdint>

struct X86Context;

// The grates of the PC maps' vents break as metal, not as the glass the game makes of every such thing.
namespace game {

// A vent whose sill is over the floor: one who crouches and goes for the opening of a broken grate is lifted into it. A
// frame of a player on this copy, after the game has moved them; seconds of it. True while one is on the way, which
// nothing may hold up.
bool ClimbIntoVent(X86Context& ctx, uint32_t object, uint32_t player, bool crouching, float seconds);

bool GrateStep(X86Context& ctx, uint32_t shard);  // a frame of one shard: true if it is a grate's, whose fall is ours

}  // namespace game
