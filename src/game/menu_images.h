#pragma once
#include <cstdint>
#include <optional>
#include <vector>

#include "common/key_pictures.h"
#include "xdk/hle.h"

// The menus' images, read from the menus' own file so that they can be shown in a mission too, where they are not
// loaded.
namespace game {

void LoadMenuImages(X86Context& ctx, const std::vector<uint32_t>& hashes);  // those not asked for before
// dark: as what it stands for is not to be had yet. Null when the file has none of that hash.
const KeyPicture* MenuImage(uint32_t hash, bool dark = false);
struct MenuPixels {
    uint32_t width, height;
    const std::vector<uint32_t>& bgra;
};
std::optional<MenuPixels> MenuImagePixels(uint32_t hash);
// the pixels of a round picture in DXT1, its corners cut off as the menus' are
std::vector<uint32_t> RoundPixels(const std::vector<uint8_t>& dxt, uint32_t side);

}  // namespace game
