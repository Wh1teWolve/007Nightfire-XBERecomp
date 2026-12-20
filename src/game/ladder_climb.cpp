// Ladders are climbed faster, on every map. The game climbs 0.02 m a 60 fps frame with the stick all the way, 1.2 m a
// second, which is slow beside a walk. Its climb (0xAEB30) puts the frame's move, up the ladder and in onto it, in the
// player's own axes; 0xAD520 then makes it. In between it is kFaster times as long: the same way, sooner. Only the up
// part would bring the head to the edge at the top before the player is in over it.
#include "game/ladder_climb.h"

#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kData = 0xBC, kPosture = 0xD2;  // of the object; the posture s16
constexpr int16_t kOnLadder = 1;
constexpr uint32_t kMove = 0x0C;  // of the controller: the frame's move, 3 floats
constexpr float kFaster = 2.0f;

}  // namespace

void game::LadderStep(uint32_t object) {
    uint32_t data = object ? R32(object + kData) : 0;
    if (!data || G<int16_t>(object + kPosture) != kOnLadder) return;
    for (uint32_t i = 0; i < 3; i++) G<float>(data + kMove + i * 4) *= kFaster;
}
