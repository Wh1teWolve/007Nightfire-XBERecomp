#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game {

// the figure of a player's own hands is about to have its bones made (0xDD290, bones.cpp): with two Glocks each hand
// finishes its shot while the other one fires
void PoseTwinGlocks(X86Context& ctx, uint32_t figure, uint32_t instance);

}  // namespace game
