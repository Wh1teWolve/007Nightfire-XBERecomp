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
// the same set inside the empty green ring of the menus' items (kRing), for a picture that has no ring of its own: the
// medals' 007s. As a part of its side.
constexpr uint32_t kRing = 0x030000A5;
const KeyPicture* RingedMenuImage(uint32_t hash, float part, bool dark = false);
std::optional<MenuPixels> RingedImagePixels(uint32_t hash, float part);
// a medal's badge, 0 bronze to 3 platinum: its own 007 in its colour on a dark disc ringed in that colour; the medals'
// pictures must have been loaded (kMedalImages). BGRA, side x side; none while they are not
constexpr uint32_t kMedalImages[4] = {0x0300013D, 0x03000140, 0x0300013E, 0x0300013F};
std::optional<std::vector<uint32_t>> MedalBadgePixels(int medal, int side, bool dark = false);
const KeyPicture* MedalBadge(int medal, bool dark = false);  // 128 texels a side
// the pixels of the square picture xray\<name>.xrp, in DXT1 or plain colours, its corners cut off as the menus' are; empty
// without it
std::vector<uint32_t> RoundPixels(const char* name, uint32_t& side);

}  // namespace game
