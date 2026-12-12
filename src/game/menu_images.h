#pragma once
#include <cstdint>
#include <vector>

#include "common/key_pictures.h"
#include "xdk/hle.h"

// The menus' images, read from the menus' own file so that they can be shown in a mission too, where they are not
// loaded.
namespace game {

void LoadMenuImages(X86Context& ctx, const std::vector<uint32_t>& hashes);  // those not asked for before
// dark: as what it stands for is not to be had yet. Null when the file has none of that hash.
const KeyPicture* MenuImage(uint32_t hash, bool dark = false);

}  // namespace game
