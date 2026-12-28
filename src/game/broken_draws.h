#pragma once
#include <cstddef>
#include <cstdint>

#include "game/screen_breaks.h"
#include "xdk/hle.h"

namespace game {

// The layers of broken screens (screen_breaks.h) as records the game draws in place of a mesh, one after another with that
// mesh's place: countdown_screens.cpp and control_room.cpp put them among their own. One record of ours, drawn over and
// over, each time with the next of a ring of vertices, since the renderer reads them after the draw is recorded.
// Game thread.

enum class Blend { Opaque, Added, Taken };  // the last is taken away from what is there

void StartBroken(uint32_t record);  // before a mesh's: its record, whose states ours are drawn with
// one more layer: what to draw as the mesh's so manieth record, or 0
uint32_t BrokenRecord(X86Context& ctx, const BrokenLayer& layer, Blend blend, uint16_t slot, size_t which);
// a broken glass: dark if it is dead, and its cracks; how many draws there are with them, at most 3 more
size_t BrokenGlass(X86Context& ctx, size_t screen, const Pane& glass, uint32_t* draws, size_t count);
void BrokenPart(size_t which);  // before each of a mesh's records is drawn
void BrokenDrawn();             // after them all

void FreeBroken(X86Context& ctx);  // the level's meshes go
void ForgetBrokenBuffers();        // the game let go of all buffers

}  // namespace game
