#pragma once
#include <cstdint>

namespace mem {

// The guest's physical memory: 128 MB, as on a development kit, where the retail Xbox (and the SDK's kPhysicalSize)
// has 64. The game's heap takes the extra (src/game/out_of_memory.cpp), which big imported maps need: a level's
// package is one heap block. Physical memory shows at kContiguousBase up to the host's range at 0x88000000.
constexpr uint32_t kRam = 128u << 20;

}  // namespace mem
