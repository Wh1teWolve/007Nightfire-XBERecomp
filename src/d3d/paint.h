#pragma once
#include <string>

#include "d3d/backend_common.h"

// The cars of the driving missions. The game draws the road, the trees and the sky round the player's car into a
// sphere map each frame and adds a little of it to paint and windows; here it adds a little more of
// it, most toward the edges: close to the game's own look. The setting REFLECTIONS.
namespace gpu::paint {

enum Look : uint32_t { kNone, kSolid, kSeeThrough };

Look Mirrors(const State& s, const StageInfo& stages);  // what the draw is of a car
std::string PixelHlsl(std::string s, Look look);        // its pixel shader, from the plain one

}  // namespace gpu::paint
