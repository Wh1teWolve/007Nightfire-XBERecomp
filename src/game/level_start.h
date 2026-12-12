#pragma once
#include <cstdint>

namespace game {

// how many levels have been started, a restart or a checkpoint counted too: what is kept by a guest address is another's
// once this changes
uint32_t LevelStarts();

}  // namespace game
