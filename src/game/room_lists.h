#pragma once
#include <cstdint>

namespace game {

// checks a room's list of objects (the room's +0x08, each object's +0x08 on, +0x0C back, +0x20 its room) and cuts it
// before the first entry that is not a placed object, so a walk of it can't read freed memory
void CheckRoomList(uint32_t room);

}  // namespace game
