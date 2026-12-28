#pragma once
#include <cstdint>
#include <vector>

namespace gpu::sharp {

// The sun's flares on the lens, on foot: the game's own are 16 to 64 texels, spread over hundreds of pixels. The same
// again from their own texels, by how far each is from the flare's middle, with smooth edges and without steps in their
// light. picture: a texture's key in a texture pack. False for any other.
bool DrawFlare(uint64_t picture, const std::vector<uint32_t>& texels, uint32_t side, uint32_t& scale, std::vector<uint32_t>& out);

}  // namespace gpu::sharp
