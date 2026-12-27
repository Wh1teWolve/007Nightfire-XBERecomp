#pragma once
#include <string>

#include "d3d/backend_common.h"

// The sky of the space mission, the only level with its textures: sharp stars in place of a small picture laid sixty
// times on a box, a sun without the black square it came on, and the northern lights over the Earth (sky_hlsl.h).
// The setting SPACE SKY. The levels' TV static goes the same way (tv_static.h): a place in the model and the clock.
// Phoenix Fire's sun, a few square texels where two pictures of its sky meet, goes the same way, with no setting: a round
// one, and haze over the sea under it, whose light showed between the towers as boxes.
// Island Infiltration's sun, a blob of sixteen texels laid over everything with a turning cross on it, is drawn into the
// layers of its sky, behind its clouds and with a glow in the haze; driving/island_sun.cpp takes the game's away.
namespace gpu::sky {

constexpr uint32_t kAdded = 0x100;  // the sun, where the game adds it to the stars
constexpr uint32_t kTvStatic = 0x200;  // a screen with the levels' TV static, of any setting of the sky
constexpr uint32_t kClouds = 0x400;    // a layer of the island's clouds over its sky
// of a draw of the sky: the surfaces::Kind and kAdded or kClouds; of a screen with static kTvStatic; or 0
bool Sunset(uint32_t part);
bool Island(uint32_t part);
bool IslandLately();  // whether the island's sky, with its sun, was drawn in the last half second
uint32_t Part(const State& s, const Assembled& a, uint32_t surface);
float Seconds();  // for the lights, in surf.w

std::string VertexHlsl(std::string s, uint32_t part);
std::string PixelHlsl(std::string s, uint32_t part);

}  // namespace gpu::sky
