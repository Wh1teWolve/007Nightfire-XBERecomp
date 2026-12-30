#pragma once
#include <cstdint>

#include "game/scene_pass.h"

struct X86Context;

// The last mission, Equinox, in a spacesuit: the sun's flares on the lens and the helmet's visor, drawn by the renderer
// (d3d/visor_hlsl.h), and the suit's own readouts. In a match, who plays as Bond Spacesuit or Drake Spacesuit has it too. The setting
// HEAT HAZE, GOGGLES AND SPACE.
namespace game {

struct SharpSprite;

void SkyToWorld(const float (&way)[3], float* out);  // a way in the sky's model as the station has turned now
void SawModel(uint32_t model, uint32_t matrix);  // one is drawn
void SeeThroughVisor(const PassParams& base, int player);  // a view's scene begins, player -1 when none sees by it
void DrawVisor();  // before a 2D layer goes over the scene
void SuitFrame(uint32_t controller, uint32_t slot);  // the panel of the sun's flares did its frame
bool DrawSuitHud(X86Context& ctx, const SharpSprite& s);

}  // namespace game
