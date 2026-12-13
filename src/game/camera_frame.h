#pragma once
#include <cstdint>

#include "game/sharp_hud.h"

namespace game {

// the PC version's frame round the Micro-Camera's view; false when the console's is to be drawn
bool DrawCameraFrame(X86Context& ctx, const SharpSprite& sprite);

}  // namespace game
