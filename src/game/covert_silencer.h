#pragma once
#include <cstdint>
#include <vector>

#include "game/bones.h"
#include "xdk/hle.h"

namespace game {

// The covert sniper rifle's silencer in the player's hands. The console's model has the barrel, the silencer's slanted
// rear face and its tube share the corners where they meet, with one normal for both sides: the light ran askew over all
// three, in dark wedges. Ours is the same mesh with corners of their own for each, lit as a round tube and a flat slope.

// With RetroWars's looks on, it keeps its white frame and the rest is the AI AW's (his ask, the white one's scope shone far
// too much): its scope, the block under it and its bolt; and a finer silencer in the AI AW's scope's steel.

// the record to draw in place of the mesh with this number, 0 for the game's own
uint32_t CovertRifle(X86Context& ctx, uint32_t mesh);
// and the scope to draw after it with the same matrix, 0 for none
uint32_t CovertScope(X86Context& ctx);
// its bolt about to draw (mesh, item, matrix): true if it waits to be drawn as the AI AW's after the rifle
bool HoldCovertBolt(uint32_t mesh, uint32_t item, uint32_t matrix);
// what to draw then, from the rifle's matrix: the bolt and what is behind it, each an item, its mesh's number, the record
// to draw in its place and the matrix
struct CovertPart {
    uint32_t item, mesh, record;
    bones::M at;
};
std::vector<CovertPart> CovertBolt(X86Context& ctx, uint32_t matrix);

void FreeCovertRifle(X86Context& ctx);  // the level's meshes go
void ForgetCovertRifleBuffers();        // the game let go of all buffers

}  // namespace game
