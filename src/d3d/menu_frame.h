#pragma once
#include <cstdint>
#include <vector>

#include "gpu/texture.h"

namespace gpu::sharp {

// of the size and form of the pause menu's frame on foot
bool FrameSize(const TextureDesc& d);

// The frame of the pause and failure menus, four times its size, from textures\hd\pause-frame.dds, which
// tools/hd_textures/make_pack.py makes: drawn over picture, the texture scale times its size in B8G8R8A8, where guest is
// a sheet that has the frame or a part of it. False when it is none, or without the file.
bool DrawFrame(const TextureDesc& d, const std::vector<uint8_t>& guest, uint32_t scale, std::vector<uint32_t>& picture);

}  // namespace gpu::sharp
