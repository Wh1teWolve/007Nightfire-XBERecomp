#pragma once

#include <cstdint>

struct X86Context;

namespace game {

// a computer player with the knife runs at its enemy (knife_rush.cpp); before its update each frame
void KnifeRush(X86Context& ctx, uint32_t object);
// the legs a computer player asks for (0x341C0): for one with the knife, a sprint for a walk or a run
uint32_t KnifeRushPosture(uint32_t object, uint32_t posture);

}  // namespace game
