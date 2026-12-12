#pragma once
#include <cstdint>
#include <functional>

#include "xdk/hle.h"

namespace game {

// once a frame, after the objects: who has died again loses their last body, and its blood
void UpdateMatchBodies(X86Context& ctx);

// the object is about to be freed
void ForgetMatchBody(uint32_t object);

// the bodies left by players who are back in the match; they are in none of the game's lists
void EachPlayerBody(const std::function<void(uint32_t object)>& each);

// has a kept body (bodies.cpp) freed on the next frame
void ReleaseBody(uint32_t object);

}  // namespace game
