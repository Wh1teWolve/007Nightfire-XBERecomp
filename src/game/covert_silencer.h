#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game {

// The covert sniper rifle's silencer in the player's hands. The console's model has the barrel, the silencer's slanted
// rear face and its tube share the corners where they meet, with one normal for both sides: the light ran askew over all
// three, in dark wedges. Ours is the same mesh with corners of their own for each, lit as a round tube and a flat slope.

// the record to draw in place of the mesh with this number, 0 for the game's own
uint32_t CovertRifle(X86Context& ctx, uint32_t mesh);

void FreeCovertRifle(X86Context& ctx);  // the level's meshes go
void ForgetCovertRifleBuffers();        // the game let go of all buffers

}  // namespace game
