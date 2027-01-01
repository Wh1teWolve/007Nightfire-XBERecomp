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

// Round the game's easing of a player's eyes (0xA8A60). In matches someone crouched is 0.3 m lower as soon as they stand still, and
// the view sank with them each time they stopped: the eyes stay as high as those of a crouched walk.
class CrouchedEyes {
public:
    explicit CrouchedEyes(uint32_t object);
    ~CrouchedEyes();
    CrouchedEyes(const CrouchedEyes&) = delete;
    CrouchedEyes& operator=(const CrouchedEyes&) = delete;

private:
    uint32_t object_ = 0, data_ = 0;
};

// how far a player's eyes are down as they crouch, as the body is: without what CrouchedEyes keeps them up by
float CrouchedBy(uint32_t object);

void EyesWithLegs(uint32_t object);  // a player has just moved: before the weapon in hand is placed

}  // namespace game
