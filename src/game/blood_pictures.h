#pragma once
#include <cstdint>
#include <vector>

namespace game {

// The blood's pictures, drawn here from droplets flung out and followed through the air: alpha how much of the pixel
// blood covers, grey how light it is. Made once, off the game's thread.
struct Picture {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> alpha, grey;
};

inline constexpr int kSprayFrames = 14;
inline constexpr int kSplats = 6;

struct BloodPictures {
    std::vector<Picture> burst;  // a spurt seen along its way, from the picture's middle: kSprayFrames, in order
    std::vector<Picture> jet;    // and from its side, from the middle of the bottom edge upwards
    std::vector<Picture> splat;  // dried on a surface: kSplats of them
    std::vector<Picture> stain;  // soaked into a body: kSplats of them
    Picture drop;                // one drop in flight, its head at the top
};

BloodPictures MakeBloodPictures();

}  // namespace game
