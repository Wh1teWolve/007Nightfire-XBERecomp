#pragma once
#include <cstdint>

namespace game {

// Ladders are climbed faster, on every map. A player's each frame between their posture's move and the move being made
// (0xB7610, from 0xAD520).
void LadderStep(uint32_t object);

}  // namespace game
