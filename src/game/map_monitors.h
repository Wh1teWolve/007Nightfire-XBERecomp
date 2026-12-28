#pragma once
#include <cstdint>
#include <span>

#include "xdk/hle.h"

namespace game {

// The monitors, screens and TVs that a level has painted into its meshes, broken by shots (screen_breaks.h) as Countdown's
// and Phoenix Base's are: the console's maps and missions, the PC version's and RetroWars's. Until one is broken its mesh
// is drawn as it always was. Left to the game: what it breaks itself, and the computers that a mission needs. With MODERN
// TERMINALS off, or without the cracks' pictures, all is as it was. Game thread.

// the records to draw one after another in place of an item's mesh, with its matrix; none while it has no broken screen
std::span<const uint32_t> MapMonitors(X86Context& ctx, uint32_t item, uint32_t matrix);
void ForgetMapMonitors();  // the level's meshes go

}  // namespace game
