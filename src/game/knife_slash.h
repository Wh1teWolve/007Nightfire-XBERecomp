#pragma once
#include <cstdint>

struct X86Context;

namespace game {

// A player's knife that meets someone leaves a slash of blood across their view, as Counter-Strike's does: it comes at
// once, holds a moment and fades.
void KnifeSlashed(uint32_t shooter, uint32_t struck);  // a knife's round of shooter's hurts struck
void DrawKnifeSlash(X86Context& ctx, uint32_t player);  // over the end of the player's view's 2D layer

}  // namespace game
