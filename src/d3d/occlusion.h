#pragma once
#include <cstdint>

// Ambient occlusion goes to the renderer as a Clear, so it keeps its place among the draws on the render thread
namespace gpu {

constexpr uint32_t kClearOcclusion = 0x80000000;  // no D3DCLEAR flag: the rects hold the parameters below
constexpr uint32_t kOcclusionRects = 3;  // and what kAoContact and kAoLights add
// 1 / the projection's x and y scale, its x and y centre, view z = [4] / (depth - [5]), then the fog
// (slope, offset and amount over view z), the AoKind, view z per clip w unit of a w buffer, and how many lights
constexpr uint32_t kOcclusionParams = kOcclusionRects * 4;
enum AoKind : int { kAoSsao, kAoGtao, kAoContact, kAoLights, kAoSurface };
// after them, in the view (x right, y up, z ahead): for kAoContact the world's up and 0; for kAoLights a place and
// reach, then a colour and 0, for each light
constexpr uint32_t kMostLights = 8;
// for kAoSurface what surface_hlsl.h lists: its settings, then lights and footprints; its [11] is 1 for the water
// alone that came after the first pass
constexpr uint32_t kSurfaceWeatherAt = 4;  // its y and z: the flakes and the wetness
constexpr uint32_t kSurfaceLightsAt = 6;
constexpr uint32_t kSurfaceLights = 6;
constexpr uint32_t kSurfacePrintsAt = kSurfaceLightsAt + 2 * kSurfaceLights;
constexpr uint32_t kSurfacePrints = 42;
constexpr uint32_t kOcclusionMoreRects = kSurfacePrintsAt + kSurfacePrints;
constexpr uint32_t kOcclusionMostParams = (kOcclusionRects + kOcclusionMoreRects) * 4;
// no rects, stencil 1 or 0: the draws that follow are characters or not
constexpr uint32_t kClearCharacters = 0x40000000;

}  // namespace gpu

namespace d3d {

void Occlusion(const float* p, uint32_t rects);  // over the scene drawn so far
void MarkCharacters(bool on);  // the draws between on and off stay unoccluded

}  // namespace d3d
