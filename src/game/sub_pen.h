#pragma once
#include <cstdint>
#include <span>

#include "game/bones.h"
#include "xdk/hle.h"

namespace game {

// The consoles in the control rooms of Sub Pen's two submarines, ours (models\sub_pen.pcg, tools/sub_pen_consoles) in place
// of the level's with MODERN TERMINALS on: four in each. The level's screens stay its own, with their pages
// (terminal_screens.cpp) and how they break (map_monitors.cpp); the metal round them is moved out of sight in its meshes,
// and back with the option off. What stops players and shots stays the level's. Each console is in parts along itself, and
// each of those there twice: the second, for where it is far from the eye or SURFACE QUALITY is LOW, with about a quarter
// of the triangles. Game thread.

// the records to draw one after another in place of an item's mesh, the level's first; none for any but the consoles'
std::span<const uint32_t> SubPen(X86Context& ctx, uint32_t item);
// where a shot meets them, as OnControlRoom (control_room.h)
bool OnSubPen(uint32_t thing, bones::V from, bones::V way, float length, bones::V& at, bones::V& normal);
void FreeSubPen(X86Context& ctx);  // the level's meshes go
void ForgetSubPenBuffers();        // the game let go of all buffers

}  // namespace game
