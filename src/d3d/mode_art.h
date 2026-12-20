#pragma once
#include <cstdint>
#include <vector>

#include "gpu/texture.h"

namespace gpu::sharp {

// draws a game mode's HUD icon (shield, bomb, flag, target, rifle, dish or a GoldenEye half) over picture, the
// texture scale times its size in B8G8R8A8; false when the guest's bytes are none of theirs
bool DrawModeIcon(const TextureDesc& d, const std::vector<uint8_t>& guest, uint32_t scale, std::vector<uint32_t>& picture);

}  // namespace gpu::sharp
