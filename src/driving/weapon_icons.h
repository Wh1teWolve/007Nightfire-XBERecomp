#pragma once
#include <cstdint>

// Small pictures of the driving missions' weapons, for beside their names.
namespace driving {

constexpr float kIconHigh = 28;  // lengths on a screen 1080 high

// how wide the icon of a weapon is, by its place in the game's table (0x1C94D8), 0 when it has none
float IconWidth(uint32_t weapon);

// how much of the square a side long around a place in it is covered
float IconAt(uint32_t weapon, float x, float y, float side);

}  // namespace driving
