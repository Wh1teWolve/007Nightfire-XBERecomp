#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace gpu::key_art {

struct Image {
    int width = 0;  // pixels
    int height = 0;
    std::vector<uint32_t> bgra;
};

// a keyboard key or a mouse button as input::FirstKey names it, or one of these; as dark as the controller's buttons
inline constexpr char kUpDown[] = "UP DOWN";
inline constexpr char kLeftRight[] = "LEFT RIGHT";
inline constexpr char kArrows[] = "ARROWS";
Image Draw(const std::string& key);

}  // namespace gpu::key_art
