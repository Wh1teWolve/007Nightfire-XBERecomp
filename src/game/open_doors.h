#pragma once

#include <cstdint>

namespace game {

// after a door was used by hand and began to move: door, and who used it
void DoorUsed(uint32_t door, uint32_t who);

// before a door's frame
void HoldDoor(uint32_t door);

}  // namespace game
