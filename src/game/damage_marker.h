#pragma once
#include <cstdint>

struct X86Context;

namespace game {

// the red edge on the side a player was hit from, over the end of their view's 2D layer. The setting DAMAGE DIRECTION MARKER
void DrawDamageMarker(X86Context& ctx, uint32_t player);

}  // namespace game
