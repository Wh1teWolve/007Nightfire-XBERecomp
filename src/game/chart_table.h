#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

#include "game/gadget_body.h"
#include "xdk/hle.h"

namespace game {

// The glowing table of Phoenix Base's control room, ours (models\chart_table.pcg, tools/chart_table) in place of the
// level's: a sea chart of its own, controls along the rim and a blue glow, with MODERN TERMINALS on. The level's own mesh
// is never changed, so with that off, or without the file, it is as it was; what stops players and shots always is. Shots
// break its glass (screen_breaks.h).

// the records to draw one after another in place of an item's mesh, with its matrix; none for any but the table's
std::span<const uint32_t> ChartTable(X86Context& ctx, uint32_t item, uint32_t matrix);
// The longer one in the control room of Countdown's third part, whose own is in the level's mesh (control_room.cpp): after
// so many of an item's draws and StartBroken; how many there are with it, at most five more
size_t LongChartTable(X86Context& ctx, uint32_t record, uint32_t matrix, uint32_t item, uint32_t* draws, size_t count);
// a table's body and its glass, or what shots left of that, after so many others and StartBroken: how many draws there are
// with them, at most five more, or as many as before if they could not be made (the hologram tables too, holo_table.cpp)
size_t DrawTable(X86Context& ctx, GadgetBody& tables, size_t body, size_t glass, uint32_t record, uint32_t matrix, uint32_t item, uint32_t* draws, size_t count);
bool HasChartTable(uint32_t mesh);     // a mesh of the level's that ours is there instead of
void FreeChartTable(X86Context& ctx);  // the level's meshes go
void ForgetChartTableBuffers();        // the game let go of all buffers

}  // namespace game
