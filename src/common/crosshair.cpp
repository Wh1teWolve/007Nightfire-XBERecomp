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

constexpr float kArmStart = 1.5f, kRingRadius = 4.5f, kOuterRing = 13, kOuterEnd = 14.5f;

// how much of a pixel is within a shape whose edge passes its middle at distance 0 and is in by d pixels
float In(float d) { return std::clamp(d + 0.5f, 0.0f, 1.0f); }

// a distance from the middle, moved to the edge of a pixel
float CrossEdge(const game::CrossShape& s, float texels) {
    float odd = (s.line & 1) ? 0.5f : 0.0f;
    return std::round(texels * s.scale - odd) + odd;
}

}  // namespace

bool game::CrossShape::Square() const { return type != kCrosshairDot && type != kCrosshairRing; }

game::CrossShape game::ShapeCross(float scale, bool ring, uint32_t type, uint32_t width) {
    if (type == kCrosshairDot || type == kCrosshairRing) ring = false;
    int line = width ? int(std::min(width, kMaxCrosshairWidth)) : std::max(1, int(std::lround(scale)));
    CrossShape s{line, 0, width ? float(line) / 2 : 0.9f * scale, 0, scale, ring, type};
    float half = float(line) / 2, reach = kCrossArmEnd * scale;
    if (width && type != kCrosshairDot) {
        float first = type == kCrosshairRing ? kRingRadius * scale - half : CrossEdge(s, kArmStart);
        float clear = type == kCrosshairRing ? 1.0f : half + 1;
        s.apart = std::max(0, int(std::ceil(clear - first)));
    }
    if (type == kCrosshairRing) reach = std::max(reach, kRingRadius * scale + half);
    reach += float(s.apart);
    if (ring) reach = std::max({reach, kOuterEnd * scale, kOuterRing * scale + s.band}) + 1;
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
        if (s.ring && along > CrossEdge(s, 6.5f) + apart && along < CrossEdge(s, kOuterEnd)) a = 1;
        if (s.type == kCrosshairCrossDot && along < float(s.line) / 2) a = 1;
    }
    if (s.ring) {
        float off = std::fabs(std::hypot(dx, dy) - kOuterRing * s.scale);
        a = std::max(a, 0.62f * In(s.band - off));
    }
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
