#include "common/crosshair.h"

#include <cmath>
#include <iterator>

#include "common/options.h"

namespace {

// by game::Options::crosshair_colour less one, the first being the game's own
constexpr uint32_t kColours[] = {0x00FF00, 0x00FFFF, 0x2060FF, 0xFFFF00, 0xFF8000, 0xFF40C0, 0xFFFFFF, 0x000000};

// by game::Options::crosshair_stroke_colour
constexpr uint32_t kStrokeColours[] = {0x000000, 0xFFFFFF, 0xFF0000, 0x00FF00, 0x00FFFF,
                                       0x2060FF, 0xFFFF00, 0xFF8000, 0xFF40C0};

constexpr float kArmStart = 1.5f, kRingRadius = 4.5f, kOuterRing = 13;
// free aim's: its ring drawn at 0.6, the game's 0x94 of 0xFF, and long arms past the middle's that cross it and end a texel
// and a half outside
constexpr float kRingAlpha = 0.6f, kLongArmEnd = kOuterRing + 1.5f;

// how much of a pixel is within a shape whose edge passes its middle at distance 0 and is in by d pixels
float In(float d) { return std::clamp(d + 0.5f, 0.0f, 1.0f); }

// a distance from the middle, moved to the edge of a pixel
float EdgeAt(const game::CrossShape& s, float texels, float scale) {
    float odd = (s.line & 1) ? 0.5f : 0.0f;
    return std::round(texels * scale - odd) + odd;
}
float CrossEdge(const game::CrossShape& s, float texels) { return EdgeAt(s, texels, s.scale); }

// the free aim ring's radius, the game's whatever the crosshair's size
float OuterRing(const game::CrossShape& s) { return std::round(kOuterRing * s.game_scale); }  // whole: the ring then covers whole pixels along the axes

}  // namespace

bool game::CrossShape::Square() const { return !ring && type != kCrosshairDot && type != kCrosshairRing; }

// the long arms' ends: a gap of a texel after the middle's arms, to past the ring
static float LongArmStart(const game::CrossShape& s) {
    float end = std::max(CrossEdge(s, game::kCrossArmEnd), CrossEdge(s, kArmStart) + 1) + float(s.apart);
    return end + float(std::max(1L, std::lround(s.scale)));
}
static float LongArmEnd(const game::CrossShape& s) { return EdgeAt(s, kLongArmEnd, s.game_scale); }

// Free aim's sight is the game's larger picture, a faint ring round the cross with long arms through it: here the
// centre is the player's own crosshair, of their type and width, and the ring and the long arms are added round it, the
// arms as wide as theirs. The ring and the long arms are as large as the game's at any crosshair size: the size is the
// centre's.
game::CrossShape game::ShapeCross(float scale, bool ring, uint32_t type, uint32_t width, float game_scale) {
    int line = width ? int(std::min(width, kMaxCrosshairWidth)) : std::max(1, int(std::lround(scale)));
    CrossShape s{line, 0, float(line) / 2, 0, scale, game_scale > 0 ? game_scale : scale, ring, type};
    float half = float(line) / 2, reach = kCrossArmEnd * scale;
    if (width && type != kCrosshairDot) {
        float first = type == kCrosshairRing ? kRingRadius * scale - half : CrossEdge(s, kArmStart);
        float clear = type == kCrosshairRing ? 1.0f : half + 1;
        s.apart = std::max(0, int(std::ceil(clear - first)));
    }
    if (type == kCrosshairRing) reach = std::max(reach, kRingRadius * scale + half);
    reach += float(s.apart);
    if (ring) reach = std::max({reach, OuterRing(s) + s.band, LongArmEnd(s)}) + 1;
    s.side = 2 * int(std::ceil(reach)) + (line & 1);
    return s;
}

float game::CrossAlpha(const CrossShape& s, int x, int y) {
    float middle = float(s.side) / 2;
    float apart = float(s.apart);
    float dx = std::fabs(float(x) + 0.5f - middle), dy = std::fabs(float(y) + 0.5f - middle);
    float along = std::max(dx, dy), across = std::min(dx, dy);
    float a = 0;
    if (s.type == kCrosshairDot) {
        a = In(1.5f * s.scale - std::hypot(dx, dy));
    } else if (s.type == kCrosshairRing) {
        a = In(float(s.line) / 2 - std::fabs(std::hypot(dx, dy) - kRingRadius * s.scale - apart));
    } else if (across < float(s.line) / 2) {
        float arm0 = CrossEdge(s, kArmStart) + apart, arm1 = std::max(CrossEdge(s, kCrossArmEnd) + apart, arm0 + 1);
        if (along > arm0 && along < arm1) a = 1;
        if (s.type == kCrosshairCrossDot && along < float(s.line) / 2) a = 1;
    }
    if (s.ring && across < float(s.line) / 2 && along > LongArmStart(s) && along < LongArmEnd(s)) a = 1;
    // the cross without its top arm: nor the long one above it
    bool top = float(y) + 0.5f < middle && dy > dx;
    if (s.type == kCrosshairNoTop && top) a = 0;
    if (s.ring) a = std::max(a, kRingAlpha * In(s.band - std::fabs(std::hypot(dx, dy) - OuterRing(s))));
    return a;
}

float game::CrosshairSize() { return float(std::clamp(Opt().crosshair_size, kMinCrosshair, kMaxCrosshair)) / 100; }

bool game::CrosshairColour(uint32_t& colour) {
    uint32_t c = Opt().crosshair_colour;
    if (!c || c > std::size(kColours)) return false;
    colour = kColours[c - 1];
    return true;
}

uint32_t game::CrosshairStrokeColour() {
    return kStrokeColours[std::min<size_t>(Opt().crosshair_stroke_colour, std::size(kStrokeColours) - 1)];
}
