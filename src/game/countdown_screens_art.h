#pragma once
#include <cstddef>

#include "game/paint.h"

// What moves on the pages of Countdown's screens (countdown_screens.h): light on black, added over each page, which stands
// still (tools/countdown_screens/pages.py has them, with the same places).
namespace game::countdown_art {

enum Page : size_t { kLaunch, kRadar, kLocks, kCamera, kAir, kPower, kNoPower, kTarget, kPlan, kSilo, kSignal, kPages };

constexpr uint32_t kSide = 512, kStaticSide = 256;
paint::Image Moving(Page page, double time);  // seconds
paint::Image Static(double time);             // the glass's own: faint snow, and a band of light that wanders down it

}  // namespace game::countdown_art
