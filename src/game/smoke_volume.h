#pragma once
// VOLUMETRIC SMOKE (game::Opt().volumetric_smoke): a thrown smoke grenade's cloud as one volume each view steps
// through (common/explosion_fx.h's SmokeCloud, d3d/particles_hlsl.h's kind 12) in place of the game's flat sprites.
// Off, the game's own sprites as ever.

#include "xdk/hle.h"

namespace game {

// at the game's making of a sprite (0xCD140), after TakeSprite: true when it is a smoke grenade's puff that the cloud
// stands for, to be hidden
bool SmokeVolume(X86Context& ctx);

}  // namespace game
