#pragma once
#include <cstdint>
#include <vector>

#include "gpu/texture.h"

namespace gpu::sharp {

bool ButtonAtlasSize(const TextureDesc& d);  // the texture may be a button atlas
bool ButtonAtlas(const TextureDesc& d, const std::vector<uint8_t>& guest);  // and is one
// draws today's Xbox buttons over picture, the atlas scale times its size in B8G8R8A8; false when the guest's bytes are
// not an atlas's. texels: its own size
bool DrawButtons(const TextureDesc& d, const std::vector<uint8_t>& guest, const std::vector<uint32_t>& texels,
                 uint32_t scale, std::vector<uint32_t>& picture);

}  // namespace gpu::sharp
