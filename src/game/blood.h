#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game {

// A bullet's blood: a short burst and fast drops. n is the hit surface's normal (unit). Through a living character it
// leaves by the far side too; a body on the ground bleeds along n alone, which its far side would lead into the floor.
void SprayBlood(X86Context& ctx, uint32_t room, const float at[3], const float n[3], bool body);

// draws the object if it is blood; from the draw of every object (0xDA750, fov.cpp)
bool DrawBloodParticle(X86Context& ctx, uint32_t object, uint32_t view);

}  // namespace game
