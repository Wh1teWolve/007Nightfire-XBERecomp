#pragma once
#include <cstdint>

namespace game {

// A muzzle flash is two flat flames that cross along the barrel, before a disc, all turned by chance about it. Where one of
// the two stood with its edge to the eyes, a thin bright line and a hole with straight sides showed in the flash: they are
// turned on till both show their faces.
// the matrix to draw a mesh with (0xDDE50, xray.cpp): the one given but for such a flash
uint32_t FlashMatrix(uint32_t mesh, uint32_t matrix);

}  // namespace game
