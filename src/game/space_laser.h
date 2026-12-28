#pragma once
#include <cstdint>
#include <span>

#include "xdk/hle.h"

namespace game {

// The space station's laser in Equinox (models\space_laser.pcg, tools/space_laser): light that is added up, a white core in
// a glowing beam with threads running along it, in place of the level's tubes with a picture of water on them. With
// the sharp sky (space_sky); what it hurts is the level's own. Game thread.

// Before a mesh is drawn: whether it waits. The level's are among what is solid, before the sky, which would cover light.
bool HoldSpaceLaser(uint32_t item, uint32_t matrix);
void DrawSpaceLasers(X86Context& ctx);  // those that wait, after a view's additive list
// for these the records to draw one after another in place of the item's mesh, with its matrix
std::span<const uint32_t> SpaceLaser(X86Context& ctx, uint32_t item, uint32_t matrix);
void FreeSpaceLaser(X86Context& ctx);  // the level's meshes go
void ForgetSpaceLaserBuffers();        // the game let go of all buffers

}  // namespace game
