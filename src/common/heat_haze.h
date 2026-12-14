#pragma once
#include <array>

#include "d3d/occlusion.h"

// The air shimmers over what burns and over hot barrels: a pass over the scene bends what lies behind them
// (d3d/haze_hlsl.h). The setting HEAT HAZE, GOGGLES AND SPACE.
namespace game {

using HazeParams = std::array<float, gpu::kOcclusionMostParams>;

void AddHeat(const float (&at)[3], float radius);  // an explosion, in the world, metres
// a barrel seen in the view at a place (x right, y up, z ahead), one a player: firing or not this frame
void HeatBarrel(int player, const float (&at)[3], bool firing);

void HeatMark(int player, const float (&at)[3]);  // where a player's laser burns this frame, in the world

// to_view(world, out); after the pass's base parameters
void ApplyHaze(HazeParams p, int player, void (*to_view)(const float (&world)[3], float* out));

}  // namespace game
