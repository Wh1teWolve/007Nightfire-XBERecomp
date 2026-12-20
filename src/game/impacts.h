#pragma once
#include <cstdint>

struct X86Context;

namespace game {

// an explosion (its owner, where, how far it reaches): on water or under it, the water splashes and rings out. How deep
// under the water it went off, metres (less than 0 over it), or kNoSplash. From kInWater down it is in the water: no
// fire of its own, only a great column of water thrown up
constexpr float kNoSplash = -1000.0f;
constexpr float kInWater = -0.15f;
float SplashBlast(X86Context& ctx, uint32_t owner, const float (&at)[3], float radius);

// once a frame: has the hit sound open before the first hit
void PrepareHitSound();

}  // namespace game
