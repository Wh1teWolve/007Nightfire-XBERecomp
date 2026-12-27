#pragma once
#include <array>
#include <cstdint>

#include "d3d/occlusion.h"
#include "xdk/hle.h"

// What the passes over a view's opaque scene share: the projection the game draws with and its camera
namespace game {

using PassParams = std::array<float, gpu::kOcclusionMostParams>;

inline constexpr uint32_t kCamera = 0x2FF1AC;  // world to view, its rows

PassParams BasePassParams();  // ambient_occlusion.cpp

// a world place, or with w 0 a direction, in the view
void ToView(const float (&world)[3], float w, float* out);

// surfaces.cpp; late: after the additive list, over the water in it
void ApplySurfaces(X86Context& ctx, bool late);
inline constexpr uint32_t kNoSeaMesh = 0xFFFFFFFF;
void SeaAfterSky(uint32_t mesh);  // before each mesh is drawn, and with kNoSeaMesh after a list of them
void AddFootprint(const float place[3], float turn);
void ForgetFootprints();  // the level is about to go

}  // namespace game
