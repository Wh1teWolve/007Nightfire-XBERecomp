#pragma once
#include <cstdint>
#include <span>

namespace game {

// A converted map as its file has it, before the game reads it: guns, ammo and armour that lie in a barrel come out
// beside it
void ClearOfBarrels(std::span<uint8_t> level);

}  // namespace game
