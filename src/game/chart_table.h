#pragma once
#include <array>
#include <cstdint>

#include "xdk/hle.h"

namespace game {

// The glowing table of Phoenix Base's control room, ours (models\chart_table.pcg, tools/chart_table) in place of the
// level's: a sea chart of its own, controls along the rim and a blue glow, with MODERN TERMINALS on. The level's own mesh
// is never changed, so with that off, or without the file, it is as it was; what stops players and shots always is.

// the records to draw in place of a mesh (its number), both 0 for any but the table
std::array<uint32_t, 2> ChartTable(X86Context& ctx, uint32_t mesh);
void FreeChartTable(X86Context& ctx);  // the level's meshes go
void ForgetChartTableBuffers();        // the game let go of all buffers

}  // namespace game
