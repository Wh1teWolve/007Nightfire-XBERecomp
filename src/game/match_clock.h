#pragma once
#include <cstdint>

#include "xdk/hle.h"

// The time left in a match, the game's one 2D item for the whole screen (0x2637D8, its text written by 0x9CC50 each
// frame), drawn in the sharp letters of the camera's battery meter (flight_view.cpp), in the colour of the ammo and its firing
// mode, at about 80% of the game's size.
namespace game {

uint32_t MatchClockItem();  // 0 outside a match
// after the HUD's layer has drawn its items, the clock among them hidden: x is its place, the screen's sides done
void DrawMatchClock(X86Context& ctx, uint32_t view, float x);

}  // namespace game
