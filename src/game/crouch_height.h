#pragma once
#include <cstdint>

namespace game {

// a player's height over the ground without the jumps of crouching and standing up, while it is in scope
class SmoothHeight {
public:
    SmoothHeight(uint32_t object, bool new_frame);
    ~SmoothHeight();
    SmoothHeight(const SmoothHeight&) = delete;
    SmoothHeight& operator=(const SmoothHeight&) = delete;

private:
    uint32_t at_ = 0;
    float was_ = 0;
};

}  // namespace game
