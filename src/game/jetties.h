#pragma once
#include <cstdint>

namespace game {

// Phoenix Base's two jetties made longer, in a chunk of a level's file the loader is about to read (its header word at
// the address given): the room's collision or its mesh. Any other chunk, a converted map's too, is left as it is.
void LengthenJetties(uint32_t chunk);

}  // namespace game
