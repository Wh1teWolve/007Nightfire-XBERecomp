#pragma once
#include <cstdint>

// Ambient occlusion goes to the renderer as a Clear, so it keeps its place among the draws on the render thread
namespace gpu {

constexpr uint32_t kClearOcclusion = 0x80000000;  // no D3DCLEAR flag: the rects hold the parameters below
constexpr uint32_t kOcclusionRects = 3;  // and what kAoContact and kAoLights add
// 1 / the projection's x and y scale, its x and y centre, view z = [4] / (depth - [5]), then the fog
// (slope, offset and amount over view z), the AoKind, view z per clip w unit of a w buffer, and how many lights
constexpr uint32_t kOcclusionParams = kOcclusionRects * 4;
enum AoKind : int { kAoSsao, kAoGtao, kAoContact, kAoLights, kAoSurface, kAoHaze, kAoVisor, kAoIce, kAoParticles, kAoScorch };
// after them, in the view (x right, y up, z ahead): for kAoContact the world's up, and 1 if only what CastsShadows marked
// casts them, 0 if everything does; for kAoLights a place and reach, then a colour and 0, for each light
constexpr uint32_t kMostLights = 8;
// for kAoSurface what surface_hlsl.h lists: its settings, then lights, and the footprints past kOcclusionMoreRects; its
// [11] is 1 for the water alone that came after the first pass
constexpr uint32_t kSurfaceWeatherAt = 4;  // its y and z: the flakes and the wetness
constexpr uint32_t kSurfaceLightsAt = 6;
constexpr uint32_t kSurfaceLights = 6;
// for kAoHaze what haze_hlsl.h lists: a vector, then two for each hot place
constexpr uint32_t kMostHaze = 8;
// for kAoVisor the two vectors visor_hlsl.h lists; for kAoIce the view to the world as kAoSurface has it
// for kAoParticles the light's colour, then past kOcclusionMoreRects kParticleRects for each particle (particles_hlsl.h)
constexpr uint32_t kParticleRects = 3;
constexpr uint32_t kOcclusionMoreRects = kSurfaceLightsAt + 2 * kSurfaceLights;
constexpr uint32_t kOcclusionMostParams = (kOcclusionRects + kOcclusionMoreRects) * 4;
// All the level's footprints, whatever their distance, so that none comes into view as the player nears it. The ground
// is in cells a metre wide, kPrintCells a side before they repeat: first, for each, where its prints start and how many
// (16 bits each). Then the prints, two words each: x in 1/256 m (18 bits) and y in 1/32 m (14); z as x (18), the turn
// (7) and how fresh (7).
constexpr uint32_t kPrintCells = 32;
constexpr uint32_t kPrintCellRects = kPrintCells * kPrintCells / 4;
constexpr uint32_t kMostPrints = 6144;  // with the rest just under the 64 KB of constants a pass can have
constexpr uint32_t kPrintRects = kPrintCellRects + kMostPrints / 2;
// no rects, stencil 1 or 0: the draws that follow are characters or not
constexpr uint32_t kClearCharacters = 0x40000000;
// no rects, the stencil a percentage: how much of the reflective steel the draws that follow show, and their Detail
// from bit 8 on
constexpr uint32_t kClearSteel = 0x02000000;
// no rects, stencil 1 or 0: the draws that follow are a player's own gun or not
constexpr uint32_t kClearOwnGun = 0x01000000;
// no rects, stencil kCastingObject, kMovingObject and kSkyOfSea or none: what the draws that follow are
constexpr uint32_t kClearCasts = 0x00800000;
constexpr uint32_t kCastingObject = 1;  // casts contact shadows
constexpr uint32_t kMovingObject = 2;   // moves about: no glints or prints on its snow (MarkRef)
// Beringia's sky (game::SeaAfterSky): marked as water, by which the sea's pass knows it. The map has no other then
constexpr uint32_t kSkyOfSea = 4;
// no rects, stencil 0 to kFadeSteps: how much the draws that follow show, in a dither, kFadeSteps or 0 all of them
constexpr uint32_t kClearFade = 0x00400000;
constexpr uint32_t kFadeSteps = 16;

}  // namespace gpu

namespace d3d {

void Occlusion(const float* p, uint32_t rects);  // over the scene drawn so far
void MarkCharacters(bool on);  // the draws between on and off stay unoccluded
// the draws between on and off cast contact shadows, or are of a thing that moves, or both
void CastsShadows(bool on, bool moving = false);
void MarksSeaSky(bool on);  // the draws between on and off are of the sky over Beringia's sea
// what tells a gun from another with the same model: a painted band round a rocket launcher, in the player's hands or
// elsewhere, or the finishes game/glock.cpp gives parts of the Glock 17 (gold_hlsl.h)
enum class Detail : uint32_t { None, Band, BandElsewhere, Marks };
// how much of the reflective steel the draws from here on show, 100 all of it, and the detail they have
void SteelShare(uint32_t percent, Detail detail = Detail::None);
void OwnGun(bool on);  // the draws between on and off are the gun in a player's view: it does not mirror itself
// how much the draws from here on show, from 0 to 1 in gpu::kFadeSteps steps of a dither: a thing that comes into view
// far off fades in; 1 shows them whole
void FadeDraws(float share);
inline constexpr uint32_t kSteelShare = 18;  // of a gun with no share of its own

}  // namespace d3d
