#pragma once
#include <string>

#include "d3d/backend_common.h"

// The cars and the ice of the driving missions. The game draws the road, the trees and the sky round the player's car
// into a sphere map each frame and adds a little of it to paint and windows; here it adds a little more of
// it, most toward the edges: close to the game's own look. On the ice it lays a picture of some other sky, placed by
// where the camera is at each corner of the ice's large triangles, so it slides and bends as one drives: here the ice
// gets one steady tint, and the pass ice_hlsl.h mirrors the scene in it. The setting REFLECTIONS.
// And a RetroWars map's ground, with any settings: one picture over all of it, times a fine one laid on every square; and
// its walls (wall_light.h).
namespace gpu::paint {

enum Look : uint32_t { kNone, kSolid, kSeeThrough, kIce, kIceFar, kGround, kWallLight };  // kIceFar: in a sphere map, not the frame's scene

Look Mirrors(const State& s, const StageInfo& stages, bool scene);  // what the draw is of a car, or ice
std::string PixelHlsl(std::string s, Look look);                    // its pixel shader, from the plain one
void KeyIce(PsoKey& k, Look look);  // the ice's alpha holds how much it mirrors, for the pass

}  // namespace gpu::paint
