#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game {

// Industrial Espionage's pickup. The console's is a flat picture of a disc on two sides of one square ("Esponage-
// Blueprint"); ours is a data drive in the round, a gold case shaped as the HUD's icon, its faces bevelled, with the
// icon's block raised on them and connector pins below in a darker gold that shines a little by itself (surfaces
// Kind::Glow), turning slowly and bobbing where it lies.

// the record to draw in place of the mesh with this number, 0 for the game's own
uint32_t DataDrive(X86Context& ctx, uint32_t mesh);
// the matrix to draw it with: the game's, turned about its upright and raised and lowered a little over time
uint32_t DataDriveMatrix(uint32_t matrix);
// its glow, a soft gold ring round it as the console's disc had, and the matrix it pulses with (the drive's last,
// grown and shrunk about its middle); 0 when there is none
uint32_t DataDriveHalo();
uint32_t DataDriveHaloMatrix();

void FreeDataDrive(X86Context& ctx);  // the level's meshes go
void ForgetDataDriveBuffers();        // the game let go of all buffers

}  // namespace game
