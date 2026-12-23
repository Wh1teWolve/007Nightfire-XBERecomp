#pragma once
#include <cstdint>
#include <vector>

#include "gpu/texture.h"

namespace gpu::sharp {

// draws a multiplayer score's skull, pistol or star over picture, the texture scale times its size in B8G8R8A8; false
// when the guest's bytes are none of theirs. texels: its own size
bool DrawIcon(const TextureDesc& d, const std::vector<uint8_t>& guest, const std::vector<uint32_t>& texels,
              uint32_t scale, std::vector<uint32_t>& picture);

// one of the arcs round what the Micro-Camera has found, which are drawn in the world and not over it
bool CameraArc(const TextureDesc& d, const uint8_t* guest);

// the same skull and pistol, white on nothing
std::vector<uint32_t> KillsIcon(uint32_t side);
std::vector<uint32_t> DeathsIcon(uint32_t side);
// Industrial Espionage's data drive, as the HUD has it
std::vector<uint32_t> DriveIcon(uint32_t side);

}  // namespace gpu::sharp
