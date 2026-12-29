#pragma once
#include <cstdint>

// The faces of people who say a line the game has no talk for (mouths.cpp).
namespace game {

// This request for a sound was just made, and is said by whoever stands at its place, if anyone does.
void MouthSays(uint32_t request);

}  // namespace game
