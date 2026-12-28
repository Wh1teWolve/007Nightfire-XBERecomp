#pragma once
#include <cstdint>
#include <span>

#include "xdk/hle.h"

namespace game {

// The two hologram tables of Night Shift, and of Phoenix Fire in the same building, ours (models\holo_tables.pcg,
// tools/holo_table) in place of the level's with MODERN TERMINALS on: a site plan on the glass and controls all round. The
// offices' is a mesh of its own, which is never changed. The one by the lobby is part of its room's mesh, and is moved out
// of sight there, and back with the option off. The hologram over them and what stops players and shots stay the level's.
// Shots break the glass (screen_breaks.h). Game thread.

// the records to draw one after another in place of an item's mesh, with its matrix; none for any but the tables'
std::span<const uint32_t> HoloTable(X86Context& ctx, uint32_t item, uint32_t matrix);
bool HasHoloTable(uint32_t mesh);     // a mesh of the level's with a table that ours is there instead of
void FreeHoloTable(X86Context& ctx);  // the level's meshes go
void ForgetHoloTableBuffers();        // the game let go of all buffers

}  // namespace game
