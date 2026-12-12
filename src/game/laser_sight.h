#pragma once
#include <cstdint>

namespace game {

// a bone of a figure was placed (0x13070, fov.cpp): while a laser sight is drawn, its gun's points where the shots go
void AimLaserSight(uint32_t matrix);

}  // namespace game
