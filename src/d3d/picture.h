#pragma once
#include <cstdint>
#include <vector>

#include "d3d/backend_common.h"

namespace gpu {

// B8G8R8A8, rows tightly packed
struct Picture {
    uint32_t w = 0;
    uint32_t h = 0;
    std::vector<uint32_t> px;
};

// a texture's first level; false for a format with no colours to show
bool DecodePicture(const TextureDesc& d, const uint8_t* guest, const uint32_t* palette, Picture& p);

}  // namespace gpu
