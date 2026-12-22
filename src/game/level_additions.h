#pragma once
#include <cstdint>

namespace game {

// Things the missions' levels get that the console's have not. A level's things are a chunk of records (its header
// word, type and size, counts in the size) the game goes over twice: 0xA6550 makes them, 0xA66F0 sets them going.
// This gives both a copy with ours at its end, or leaves the list and its size as they are.
void AddLevelThings(uint32_t& list, uint32_t& size);

}  // namespace game
