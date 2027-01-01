#pragma once
#include <cstdint>

struct X86Context;

namespace game {

// On the converted PC maps (tools/pc_maps/convert.py): deep water is swum in, and a player crouches as low as the PC's
// do, so vents are crawled through. Round the game's fall and spheres of a player each frame (0xAB5D0): before it, and
// after it.
void PcMapMoving(X86Context& ctx, uint32_t object);
void PcMapMoved(X86Context& ctx, uint32_t object);

// round the game's easing of a player's eyes down as they crouch (0xA8A60): there they go kLower further down,
// and the camera with them
class PcMapEyes {
public:
    explicit PcMapEyes(uint32_t object);
    ~PcMapEyes();
    PcMapEyes(const PcMapEyes&) = delete;
    PcMapEyes& operator=(const PcMapEyes&) = delete;

private:
    uint32_t object_ = 0, data_ = 0;
    float share_ = 1;
};


// the level of the deep water last swum in on this converted map, or kNoPcWater: the renderer lays caustics under it
inline constexpr float kNoPcWater = -1000;
float PcMapWaterLevel();

// the view of a player whose eyes are under water, over the end of their view's 2D layer: on the converted PC maps and
// in the missions
void DrawUnderwater(X86Context& ctx, uint32_t player);

}  // namespace game
