#pragma once
#include <cstddef>

#include "game/paint.h"

// What moves on the pages of Phoenix Base's control room (control_room.h): light on black, added over each page, which
// stands still (tools/control_room/pages.py has them, with the same places: 512 across, 430 down).
namespace game::control_room_art {

struct Moment {
    double time = 0;  // seconds, for what always moves
    int hour = 0, minute = 0;
};

enum Page : size_t { kSonar, kTarget, kRadar, kBay, kCode, kPower, kWeather, kSea, kPages };  // as the file has them

constexpr uint32_t kSide = 512;
paint::Image Moving(Page page, const Moment& m);

}  // namespace game::control_room_art
