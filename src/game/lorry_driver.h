#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game {

// The driver of the lorry that comes up to the castle's gate at the start of The Exchange: the game has nobody in its cab,
// only the stub of a steering column, and has the man himself no sooner than the mission's second part. He is his mesh from
// there, read from the player's own files, sat at a wheel and drawn with the lorry's matrix; no more than a picture, so
// nothing sees, hits or counts him.

void NoteLorry(X86Context& ctx, uint32_t record);  // a mesh registered (0xDE220): the lorry's has his read

// the record to draw over a mesh (its number) with its matrix, 0 for any but the lorry. warm: as the infrared sees him
uint32_t LorryDriver(X86Context& ctx, uint32_t mesh, bool warm);
void FreeLorryDriver(X86Context& ctx);  // the level's meshes go
void ForgetLorryDriverBuffers();        // the game let go of all buffers

}  // namespace game
