#pragma once
#include <cstdint>
#include <string>

#include "d3d/backend_common.h"

// The moving lights of the driving missions, worked out at each pixel. The game adds up to four to the world's vertex
// colours, bright at the light and gone at its reach: on the snow's large triangles they come out as facets that flash
// as the corners pass. One of them is no flash or fire but stands in for the headlights, a grey glow 14 units ahead of
// the player's vehicle; where the game's code says which vehicles have their lamps on, the glow gives way to a beam from
// the front of each.
// The setting DYNAMIC VEHICLE LIGHTING.
namespace gpu::lights {

constexpr int kMost = 4;
constexpr int kBeams = 8;
constexpr int kConstants = kMost * 2 + kBeams * 2;  // of DrawConstants::lt, which a vertex program leaves free

struct Beam {
    float at[3];
    float strength;  // 0 to 1
    float ahead[3];
    float cold;      // 0 the player's, 1 the others' bluer lamps
};

// from the game's thread, once a view: where its headlight's glow is this frame, and the beams to draw for it
void Headlights(const float glow[3], const Beam* beams, int count);
void InVehicle();  // the driving missions are running: only their programs have such lights

// of a draw of the scene: its program's first light constant and, above it, the first row of its model's matrix, or 0
uint32_t Lit(const State& s, const Assembled& a, bool scene);
void FillConstants(const State& s, uint32_t lit, float (*out)[4]);

std::string VertexHlsl(std::string s, uint32_t lit);
std::string PixelHlsl(std::string s);

}  // namespace gpu::lights
