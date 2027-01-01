#pragma once
#include <cstdint>

namespace game {

// a bone of a figure was placed (0x13070, fov.cpp): while a laser sight is drawn, its gun's points where the shots go
void AimLaserSight(uint32_t matrix);
bool CastsLaserSight();  // one is being put, or put once more as it is drawn
void LaserSightIsOurs();  // the one being put starts at a gun of ours

// while it lives a gun's point 4 is where its laser starts, as when the game puts it
struct LaserSightAgain {
    LaserSightAgain();
    ~LaserSightAgain();
};

}  // namespace game
