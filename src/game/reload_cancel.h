#pragma once
#include <cstdint>

namespace game {

// the hand is reloading: the states 5 to 7 of the first-person weapon (its +0xD0)
inline bool Reloading(int16_t hand_state) { return hand_state >= 5 && hand_state <= 7; }

}  // namespace game
