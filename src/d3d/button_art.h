#pragma once
#include <cstdint>
#include <string_view>
#include <vector>

#include "gpu/texture.h"

namespace gpu::sharp {

bool ButtonAtlasSize(const TextureDesc& d);  // the texture may be a button atlas
bool ButtonAtlas(const TextureDesc& d, const std::vector<uint8_t>& guest);  // and is one
// draws today's Xbox buttons over picture, the atlas scale times its size in B8G8R8A8; false when the guest's bytes are
// not an atlas's. texels: its own size
bool DrawButtons(const TextureDesc& d, const std::vector<uint8_t>& guest, const std::vector<uint32_t>& texels,
                 uint32_t scale, std::vector<uint32_t>& picture);

// one button's picture as the atlases draw it, side pixels square in B8G8R8A8: A B X Y LB RB LT RT START BACK LS RS,
// "D-PAD" with all its arms lit, "D-PAD UP DOWN" and "D-PAD LEFT RIGHT" two, "D-PAD UP" and the like one; empty for
// another name (overlay_keys.cpp)
std::vector<uint32_t> ButtonPicture(std::string_view name, int side);

}  // namespace gpu::sharp
