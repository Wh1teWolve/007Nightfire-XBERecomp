#pragma once

#include <cstdint>

#include "xdk/hle.h"

namespace game {

// Ravine is the one map of the game's own with no computer players: it has no routes for them, and they would walk into
// the gorge. maps\ravine.nav has routes (tools/pc_maps/ravine.py); without it the map stays as it was.
uint32_t RavineGrowth();          // bytes its package needs over its own, 0 for any other level
bool AddRavineRoutes(uint32_t package);  // to the package that was just read

bool OnRavine();  // in a match, with its routes

// once a frame: who is about to leave the edge stays on it
void RavineFrame(X86Context& ctx);

}  // namespace game
