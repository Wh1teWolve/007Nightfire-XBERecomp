#pragma once
#include <cstdint>

namespace game {

// The armour that lies about, at one size in every level: the game has it 0.79 m wide in most of them, 0.95 m in the last
// part of Countdown and 1.27 and 1.35 m in Chain Reaction, wider than anyone who might wear it.
// the matrix to draw a mesh with (0xDDE50, xray.cpp): the one given but for such a vest, which keeps to what it lies on
uint32_t VestMatrix(uint32_t mesh, uint32_t matrix);

}  // namespace game
