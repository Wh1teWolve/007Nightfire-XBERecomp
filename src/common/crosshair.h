#pragma once
#include <algorithm>
#include <cstdint>

// The crosshair the options describe, for the screen's own pixels: on foot (src/game/sharp_hud.cpp) and in the driving
// missions (src/driving/crosshair.cpp).
namespace game {

// the player's cross, dot or ring, and for free aim a ring round it
struct CrossShape {
    int line;   // the lines' width
    int apart;  // how much further out the parts are than in the game's, so that wide lines don't meet
    float band;  // half the free aim ring's width
    int side;   // of the whole, as even or odd as the lines so that it has one middle
    float scale;  // pixels per texel of the game's picture
    float game_scale;  // and at the game's own crosshair size, which the free aim ring keeps
    bool ring;
    uint32_t type;

    bool Square() const;  // without curves
};

inline constexpr float kCrossArmEnd = 5.5f;  // texels from the middle to the end of the middle cross

// width is the lines' own in pixels, or 0; game_scale is scale at the game's own crosshair size, 0 for scale
CrossShape ShapeCross(float scale, bool ring, uint32_t type, uint32_t width, float game_scale = 0);
// how much of a pixel it covers, its first at 0, 0
float CrossAlpha(const CrossShape& shape, int x, int y);

// How much of a pixel beside a picture its stroke covers: a line one pixel wide. at(x, y) is the picture's alpha, 0
// outside it.
template <class At>
float StrokeAlpha(At at, int x, int y, bool square) {
    float own = at(x, y);
    float around = std::max({own, at(x - 1, y), at(x + 1, y), at(x, y - 1), at(x, y + 1)});
    for (int corner = 0; corner < 4; corner++) {
        float a = at(corner & 1 ? x + 1 : x - 1, corner & 2 ? y + 1 : y - 1);
        around = std::max(around, square && a == 1 ? a : a / 2);
    }
    return own < 1 ? (around - own) / (1 - own) : 0;
}

float CrosshairSize();                  // of the game's, 1 as it is
bool CrosshairColour(uint32_t& colour);  // red, green, blue; false where the game's own is kept
uint32_t CrosshairStrokeColour();

}  // namespace game
