// Scopes for the guns that shared the sniper rifle's: fine dots on the winter one, a ladder for the bolt's drop on the
// crossbow, a tiny lit dot with ticks beside and under it on the SG552, a small ring for the grenade launcher, whose ranges
// sharp_hud.cpp draws under it, and a screen for the rocket launchers: the Scorpion's green with a cross, the
// Sentinel's red with the ring its missile's camera has. The AIMS-20's is red, with the console's small sight.
// Lines are thinnest round the middle. Lengths are in halves
// of the view's height, from the middle, down positive.
#include "game/scope_pictures.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <string_view>

#include "game/exploding_arrows.h"
#include "game/pc_guns.h"
#include "xdk/hle.h"

namespace {

using game::Picture;
using game::ScopeStyle;
using kernel::G;

constexpr uint32_t kRecordFlags = 0x68;
constexpr uint32_t kRecordZoom = 0x88;

uint32_t Record(uint32_t weapon) {
    constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C;
    return kRecords + weapon * kRecordSize;
}

uint32_t& Flags(uint32_t weapon) { return G<uint32_t>(Record(weapon) + kRecordFlags); }

constexpr uint32_t kCrossbow = 0x11;
constexpr uint32_t kScopedSg552[] = {0x18, 0x19};  // by its firing mode
constexpr uint32_t kGrenadeLaunchers[] = {0x2A, 0x2B};
constexpr uint32_t kRocketFirst = 0x2C, kRocketLast = 0x31;
constexpr uint32_t kSentinel[] = {0x2C, 0x2D};
constexpr uint32_t kAims[] = {0x1A, 0x1B};
constexpr uint32_t kWinterFirst = 0x24, kWinterLast = 0x29;

struct Glass {
    float radius, soft;  // where the dark begins, and how far it takes to be full; of a screen, half its width
    float tint;          // how much of the marks' color lies over the scene
    uint32_t colour;
    bool screen = false;  // not round
    float dark = 1;       // how much of the scene what is round it hides
    float glow = 0;       // and how much of the marks' color that has
    float lit = 1;        // how much of the scene the lit marks hide
};

constexpr Glass GlassOf(ScopeStyle style) {
    switch (style) {
        case ScopeStyle::Crossbow: return {0.80f, 0.035f, 0.05f, 0xFF7F4606};
        case ScopeStyle::Rifle: return {0.86f, 0.07f, 0, 0xFF7F0F08, false, 0.72f};
        case ScopeStyle::Grenade: return {0.90f, 0.03f, 0, 0xFF7F4F0A};
        case ScopeStyle::Rocket: return {0.81f, 0.05f, 0.3f, 0xFF2C7F39, true};
        case ScopeStyle::Sentinel: return {0.81f, 0.05f, 0.3f, 0xFF7F1A1C, true};
        case ScopeStyle::Aims: return {0.88f, 0.06f, 0, 0xFF7F3A30, false, 0.55f, 0.07f, 0.55f};
        case ScopeStyle::Aw50f: return {0.90f, 0.04f, 0, 0xFF7F0F08};
        case ScopeStyle::Dragunov: return {0.86f, 0.045f, 0.03f, 0xFF6E3004};
        case ScopeStyle::Aug: return {0.80f, 0.07f, 0, 0xFF000000, false, 0.72f};
        case ScopeStyle::L85a1: return {0.82f, 0.07f, 0, 0xFF7F1408, false, 0.72f};
        case ScopeStyle::Tar21: return {0.74f, 0.04f, 0.02f, 0xFF7F0C08, false, 0.5f};
        case ScopeStyle::Rpg7: return {0.84f, 0.04f, 0.04f, 0xFF7F4A08};
        case ScopeStyle::Xm8: return {0.80f, 0.06f, 0, 0xFF7F5416, false, 0.72f};
        default: return {0.885f, 0.05f, 0, 0xFF000000};
    }
}

class Canvas {
public:
    Canvas(const Glass& glass, uint32_t extent, uint32_t side)
        : glass_(glass), extent_(int(extent)), unit_(float(side)), dark_(size_t(extent) * extent), lit_(dark_) {}

    float Pixels(float at_1080) const { return at_1080 / 540; }
    float Fine() const { return Pixels(1); }  // of the lines one aims by

    void Light(bool on, float strong = 1) { to_ = on ? &lit_ : &dark_, strong_ = strong; }

    // a line with round ends; a level or upright one covers whole pixels
    void Line(float x0, float y0, float x1, float y1, float width) {
        float w = std::max(width * unit_, 1.0f);
        x0 = X(x0), x1 = X(x1), y0 = X(y0), y1 = X(y1);
        if (x0 == x1 || y0 == y1) {
            w = std::round(w);
            float half = std::fmod(w, 2.0f) / 2;
            if (y0 == y1) y0 = y1 = std::round(y0 - half) + half;
            if (x0 == x1) x0 = x1 = std::round(x0 - half) + half;
        }
        float dx = x1 - x0, dy = y1 - y0, length = dx * dx + dy * dy;
        Each(std::min(x0, x1) - w, std::min(y0, y1) - w, std::max(x0, x1) + w, std::max(y0, y1) + w,
             [&](float x, float y) {
                 float t = length > 0 ? std::clamp(((x - x0) * dx + (y - y0) * dy) / length, 0.0f, 1.0f) : 0;
                 return w / 2 - std::hypot(x - x0 - t * dx, y - y0 - t * dy);
             });
    }

    // degrees of it are there either side of the top, or of where that is turned to: dx, dy, one of them 0
    void Ring(float cx, float cy, float radius, float width, float degrees = 180, float dx = 0, float dy = -1) {
        float r = radius * unit_, w = std::max(width * unit_, 1.0f), reach = r + w;
        cx = X(cx), cy = X(cy);
        Each(cx - reach, cy - reach, cx + reach, cy + reach, [&](float x, float y) {
            float d = std::hypot(x - cx, y - cy), in = w / 2 - std::fabs(d - r);
            if (degrees >= 180) return in;
            return std::min(in, (degrees / 57.29578f - std::fabs(std::atan2((y - cy) * dx - (x - cx) * dy, (x - cx) * dx + (y - cy) * dy))) * d);
        });
    }

    void Dot(float cx, float cy, float along_x, float along_y) {
        float rx = std::max(along_x * unit_, 1.0f), ry = std::max(along_y * unit_, 1.0f);
        cx = X(cx), cy = X(cy);
        Each(cx - rx - 1, cy - ry - 1, cx + rx + 1, cy + ry + 1, [&](float x, float y) {
            return (1 - std::hypot((x - cx) / rx, (y - cy) / ry)) * std::min(rx, ry);
        });
    }

    // its point in the middle, sharp, and its arms down to half either side, each so thick from top to bottom
    void Chevron(float half, float slope, float thick) { ChevronAt(0, half, slope, thick); }
    void ChevronAt(float top, float half, float slope, float thick) {
        float h = half * unit_, t = std::max(thick * unit_, 2.0f), across = std::hypot(1.0f, slope);
        Each(X(-half) - 1, X(top) - 1, X(half) + 1, X(top + half * slope + thick) + 2, [&](float x, float y) {
            float out = std::fabs(x - X(0)), under = y - X(top) - out * slope;
            return std::min({under / across, (t - under) / across, h - out});
        });
    }

    // a post from out at the edge of the glass, narrowing to a point at from; dx, dy the way out
    void Post(float dx, float dy, float from, float half) {
        float point = Pixels(2);
        Each(0, 0, float(extent_), float(extent_), [&](float x, float y) {
            float px = x - X(0), py = y - X(0);
            float along = px * dx + py * dy, across = std::fabs(px * dy - py * dx);
            float wide = std::min(point + std::max(along / unit_ - from, 0.0f) * 0.11f, half);
            return std::min(wide * unit_ - across, along - from * unit_);
        });
    }

    // a pointer up from the bottom of the glass to the middle, its sides straight from its tip to half at the bottom, and on
    void Obelisk(float half, float bottom) {
        float point = Pixels(1.5f);
        Each(0, X(0) - 1, float(extent_), float(extent_), [&](float x, float y) {
            float wide = point + (half - point) * (y - X(0)) / unit_ / bottom;
            return std::min(wide * unit_ - std::fabs(x - X(0)), y - X(0) + 0.5f);
        });
    }

    // a short line out from the middle, as wide on either side of it whatever the picture's size
    void Tick(float dx, float dy, float from, float to, float width) {
        float half = std::max(width * unit_, 1.0f) / 2;
        Each(0, 0, float(extent_), float(extent_), [&](float x, float y) {
            float along = (x - X(0)) * dx + (y - X(0)) * dy, across = std::fabs((x - X(0)) * dy - (y - X(0)) * dx);
            return std::min({half - across, along - from * unit_, to * unit_ - along});
        });
    }

    // the dark marks end in what is round the glass, as dark as that where they meet it
    void MeetTheEdge() {
        for (int y = 0; y < extent_; y++) {
            for (int x = 0; x < extent_; x++) {
                float in = (Out(float(x) + 0.5f - X(0), float(y) + 0.5f - X(0)) - glass_.radius) / glass_.soft;
                dark_[size_t(y) * size_t(extent_) + size_t(x)] *= 1 - std::clamp(in, 0.0f, 1.0f);
            }
        }
    }

    // faint dark rows, as a screen has them
    void Rows() {
        int apart = std::max(2, int(std::lround(unit_ / 135)));
        for (int y = 0; y < extent_; y += apart) {
            for (int row = y; row < std::min(y + apart / 2, extent_); row++) {
                for (int x = 0; x < extent_; x++) dark_[size_t(row) * size_t(extent_) + size_t(x)] = 0.12f;
            }
        }
    }

    // a disc of faint light, behind the dark marks there are
    void Disc(float radius, float light) {
        for (int y = 0; y < extent_; y++) {
            for (int x = 0; x < extent_; x++) {
                float in = radius * unit_ - std::hypot(float(x) + 0.5f - X(0), float(y) + 0.5f - X(0));
                size_t at = size_t(y) * size_t(extent_) + size_t(x);
                lit_[at] = std::max(lit_[at], std::clamp(in + 0.5f, 0.0f, 1.0f) * light * (1 - dark_[at]));
            }
        }
    }

    // digits of straight strokes, the first one's top left corner at x, y
    void Number(std::string_view digits, float x, float y, float height) {
        // strokes by letter: top, top right, low right, bottom, low left, top left, middle
        constexpr std::string_view kStrokes[] = {"abcdef", "bc",     "abged", "abgcd",   "fgbc",
                                                 "afgcd",  "afgedc", "abc",   "abcdefg", "abcdfg"};
        constexpr int kEnds[][4] = {{0, 0, 1, 0}, {1, 0, 1, 1}, {1, 1, 1, 2}, {0, 2, 1, 2},
                                    {0, 1, 0, 2}, {0, 0, 0, 1}, {0, 1, 1, 1}};
        float cell = height / 2;
        for (char digit : digits) {
            for (char stroke : kStrokes[digit - '0']) {
                const int* e = kEnds[stroke - 'a'];
                Line(x + float(e[0]) * cell, y + float(e[1]) * cell, x + float(e[2]) * cell, y + float(e[3]) * cell,
                     Pixels(2));
            }
            x += cell * 1.75f;
        }
    }

    Picture Finish() const {
        Picture p;
        p.width = p.height = std::bit_ceil(uint32_t(extent_));
        p.alpha.assign(size_t(p.width) * p.height, 255);
        p.grey.assign(p.alpha.size(), 0);
        for (int y = 0; y < extent_; y++) {
            for (int x = 0; x < extent_; x++) {
                float r = Out(float(x) + 0.5f - X(0), float(y) + 0.5f - X(0));
                float rim = std::pow(std::clamp((r - glass_.radius) / glass_.soft, 0.0f, 1.0f), 1.5f) * glass_.dark;
                size_t at = size_t(y) * size_t(extent_) + size_t(x);
                // one over the other: the tint, the dark marks, the lit ones, the dark round the glass
                float hidden = glass_.tint, colour = glass_.tint * kTintLight;
                auto over = [&](float a, float light) {
                    hidden = a + hidden * (1 - a);
                    colour = a * light + colour * (1 - a);
                };
                over(dark_[at], 0), over(lit_[at] * glass_.lit, 1), over(rim, glass_.glow);
                size_t to = size_t(y) * p.width + size_t(x);
                p.alpha[to] = uint8_t(std::lround(hidden * 255));
                p.grey[to] = hidden > 0 ? uint8_t(std::lround(std::min(colour / hidden, 1.0f) * 255)) : 0;
            }
        }
        return p;
    }

private:
    static constexpr float kTintLight = 0.7f;

    // how far out a point is: from the middle, or for a screen as far as the side nearest it, its corners round
    float Out(float x, float y) const {
        if (!glass_.screen) return std::hypot(x, y) / unit_;
        constexpr float kCorner = 0.12f, kLower = 0.04f;  // a little less high than wide
        float inner = glass_.radius - kCorner;
        float across = std::fabs(x) / unit_ - inner, down = std::fabs(y) / unit_ + kLower - inner;
        float corner = std::hypot(std::max(across, 0.0f), std::max(down, 0.0f));
        return inner + (corner > 0 ? corner : std::max(across, down));
    }

    float X(float units) const { return float(extent_) / 2 + units * unit_; }

    // inside tells how many pixels within the shape a point is
    template <class Inside>
    void Each(float x0, float y0, float x1, float y1, Inside inside) {
        int left = std::max(int(std::floor(x0)), 0), right = std::min(int(std::ceil(x1)), extent_);
        int top = std::max(int(std::floor(y0)), 0), low = std::min(int(std::ceil(y1)), extent_);
        for (int y = top; y < low; y++) {
            for (int x = left; x < right; x++) {
                float& v = (*to_)[size_t(y) * size_t(extent_) + size_t(x)];
                v = std::max(v, std::clamp(inside(float(x) + 0.5f, float(y) + 0.5f) + 0.5f, 0.0f, 1.0f) * strong_);
            }
        }
    }

    Glass glass_;
    int extent_;
    float unit_;
    std::vector<float> dark_, lit_;
    std::vector<float>* to_ = &dark_;
    float strong_ = 1;
};

// dots an even step apart on a fine cross, posts but at the top, and lines a man's height fits under by his distance
void DrawWinter(Canvas& c) {
    constexpr float kStep = 0.11f, kLow = 0.5f;
    constexpr float kFineTo = 0.3f;
    float line = c.Pixels(2);
    c.Line(-kFineTo, 0, kFineTo, 0, c.Fine()), c.Line(0, -kFineTo, 0, kFineTo, c.Fine());
    for (float s : {-1.0f, 1.0f}) c.Line(s, 0, s * kFineTo, 0, line), c.Line(0, s, 0, s * kFineTo, line);
    for (int i = 1; i <= 5; i++) {
        float at = float(i) * kStep;
        float size = i <= 2 ? 0.7f : 1.0f;
        for (float x : {-at, at}) c.Dot(x, 0, 0.0115f * size, 0.0085f * size);
        for (float y : {-at, at}) c.Dot(0, y, 0.0085f * size, 0.0115f * size);
    }
    c.Post(-1, 0, 0.6f, 0.023f), c.Post(1, 0, 0.6f, 0.023f), c.Post(0, 1, 0.6f, 0.023f);
    float x = -0.5f;
    for (float tall : {0.17f, 0.125f, 0.09f, 0.065f}) c.Line(x, kLow - tall, x + 0.06f, kLow - tall, line), x += 0.085f;
    c.Line(-0.52f, kLow, -0.16f, kLow, line);
}

// a mark below the middle: how far, its half width and its number
struct Rung {
    float y, half;
    std::string_view number;
};

void DrawCrossbow(Canvas& c) {
    constexpr Rung kRungs[] = {
        {0.13f, 0.17f, "20"}, {0.26f, 0.125f, "30"}, {0.4f, 0.09f, "40"}, {0.55f, 0.06f, "50"}};
    constexpr float kRung = 0.022f;
    float line = c.Pixels(2);
    for (float s : {-1.0f, 1.0f}) c.Line(s, 0, s * 0.3f, 0, 0.03f), c.Line(s * 0.3f, 0, s * 0.07f, 0, c.Fine());
    c.Line(0, 0.065f, 0, 0.26f, c.Fine()), c.Line(0, 0.26f, 0, 0.66f, line), c.Line(0, 0.66f, 0, 1, 0.03f);
    for (const Rung& r : kRungs) {
        float thin = r.y < 0.2f ? c.Fine() : line;
        for (float s : {-1.0f, 1.0f}) c.Line(s * r.half, r.y, s * kRung, r.y, thin);
        c.Ring(0, r.y, kRung, thin);
        c.Number(r.number, r.half + 0.035f, r.y - 0.022f, 0.044f);
    }
    c.Light(true);
    c.Chevron(0.026f, 1.25f, 0.009f);
}

void DrawRifle(Canvas& c) {
    constexpr Rung kRungs[] = {
        {0.235f, 0.1f, "4"}, {0.32f, 0.075f, "5"}, {0.395f, 0.058f, "6"}, {0.46f, 0.045f, "7"}};
    constexpr float kRim = 0.89f;  // what is round the glass lets the scene through: the posts end with the glass
    float line = c.Pixels(2);
    for (const Rung& r : kRungs) {
        c.Line(-r.half, r.y, r.half, r.y, line);
        c.Number(r.number, r.half + 0.03f, r.y - 0.018f, 0.036f);
    }
    c.Line(0, 0.13f, 0, 0.5f, line), c.Line(0, 0.5f, 0, kRim, 0.022f);
    for (float s : {-1.0f, 1.0f}) {
        c.Line(s * kRim, 0, s * 0.52f, 0, 0.022f), c.Line(s * 0.52f, 0, s * 0.14f, 0, c.Fine());
        for (int i = 1; i <= 4; i++) {
            float x = s * (0.14f + float(i) * 0.075f);
            c.Line(x, -0.016f, x, 0.016f, line);
        }
    }
    c.Light(true);
    constexpr float kFrom = 0.028f, kTo = 0.06f, kThin = 0.0032f, kDot = 0.0024f;
    for (float s : {-1.0f, 1.0f}) c.Line(s * kFrom, 0, s * kTo, 0, kThin);
    c.Line(0, kFrom, 0, kTo, kThin);
    c.Dot(0, 0, kDot, kDot);
}

void DrawGrenade(Canvas& c) {
    constexpr float kArc = 0.66f, kFirst = 212, kStep = 9.67f, kDegree = 1 / 57.29578f;
    float line = c.Pixels(2);
    for (int i = 0; i <= 12; i++) {
        auto at = [&](int step, float r) {
            float a = (kFirst + float(step) * kStep) * kDegree;
            return std::pair{std::sin(a) * r, -std::cos(a) * r};
        };
        auto [x, y] = at(i, kArc);
        auto [in_x, in_y] = at(i, i % 3 ? 0.63f : 0.6f);
        c.Line(x, y, in_x, in_y, line);
        for (int part = 0; i < 12 && part < 8; part++) {
            float a = (kFirst + (float(i) + float(part) / 8) * kStep) * kDegree, b = a + kStep / 8 * kDegree;
            c.Line(std::sin(a) * kArc, -std::cos(a) * kArc, std::sin(b) * kArc, -std::cos(b) * kArc, line);
        }
    }
    constexpr float kRing = 0.085f, kThin = 0.005f;
    c.Light(true);
    c.Ring(0, 0, kRing, kThin);
    for (float s : {-1.0f, 1.0f}) c.Line(s * kRing, 0, s * (kRing + 0.045f), 0, kThin);
    c.Line(0, -kRing, 0, -kRing - 0.045f, kThin);
}

void DrawRocket(Canvas& c, bool ring) {
    c.Rows();
    c.Light(true);
    constexpr float kThin = 0.005f, kThick = 0.009f;
    for (float sx : {-1.0f, 1.0f}) {
        for (float sy : {-1.0f, 1.0f}) {
            c.Line(sx * 0.3f, sy * 0.3f, sx * 0.2f, sy * 0.3f, kThick);
            c.Line(sx * 0.3f, sy * 0.3f, sx * 0.3f, sy * 0.2f, kThick);
            c.Line(sx * 0.76f, sy * 0.72f, sx * 0.68f, sy * 0.72f, kThin);
            c.Line(sx * 0.76f, sy * 0.72f, sx * 0.76f, sy * 0.64f, kThin);
        }
        if (!ring) c.Line(sx * 0.06f, 0, sx * 0.15f, 0, 0.004f), c.Line(0, sx * 0.06f, 0, sx * 0.15f, 0.004f);
        c.Line(sx * 0.36f, 0, sx * 0.66f, 0, kThin);
        for (int i = 0; i < 4; i++) {
            float x = sx * (0.36f + float(i) * 0.1f), tall = i % 3 ? 0.025f : 0.04f;
            c.Line(x, -tall, x, tall, kThin);
        }
    }
    constexpr float kMissileRing = 0.209f, kMissileLine = 0.0085f;  // flight_view.cpp's
    if (ring) c.Ring(0, 0, kMissileRing, kMissileLine);
    else c.Dot(0, 0, 0.0065f, 0.0065f);
    c.Line(0, 0.36f, 0, 0.62f, kThin);
    constexpr Rung kRungs[] = {{0.4f, 0.06f, "100"}, {0.5f, 0.045f, "200"}, {0.6f, 0.03f, "300"}};
    for (const Rung& r : kRungs) {
        c.Line(-r.half, r.y, r.half, r.y, kThin);
        c.Number(r.number, r.half + 0.025f, r.y - 0.018f, 0.036f);
    }
}

// the console's sight in the middle, smaller and fainter: a disc of light with a dark ring in it, a level line across
// the ring and upright ones out from it. Round it what the gun's computer shows: a broken ring with ticks, brackets,
// and scales to the sides
void DrawAims(Canvas& c) {
    constexpr float kCross = 0.3f, kOuter = 0.5f, kThin = 0.004f, kThick = 0.008f, kDark = 0.003f;
    constexpr float kDegree = 1 / 57.29578f;
    c.Rows();
    constexpr float kDisc = 0.2f, kRing = 0.124f, kMark = 0.014f;
    c.Light(false, 0.6f);
    c.Ring(0, 0, kRing, kDark);
    c.Line(-kRing, 0, kRing, 0, kDark), c.Line(0, -kMark, 0, kMark, kDark);
    for (float s : {-1.0f, 1.0f}) {
        c.Line(0, s * kRing, 0, s * kDisc, kDark);
        c.Line(s * kDisc, 0, s * kCross, 0, c.Fine()), c.Line(0, s * kDisc, 0, s * kCross, c.Fine());
    }
    c.Disc(kDisc, 0.16f);
    c.Light(true);
    for (int i = 0; i < 72; i++) {
        float a = float(i) * 5;
        bool tall = i % 6 == 0;
        // open to the sides, above and below, and at the brackets
        float off = std::fabs(std::remainder(a, 90.0f));
        if (off < 18 || off > 37) continue;
        float in = tall ? 0.465f : 0.485f, x = std::sin(a * kDegree), y = std::cos(a * kDegree);
        c.Line(x * in, y * in, x * kOuter, y * kOuter, kThin);
    }
    for (float sx : {-1.0f, 1.0f}) {
        for (float sy : {-1.0f, 1.0f}) {
            constexpr float kAt = 0.375f, kArm = 0.055f;
            c.Line(sx * kAt, sy * kAt, sx * (kAt - kArm), sy * kAt, kThick);
            c.Line(sx * kAt, sy * kAt, sx * kAt, sy * (kAt - kArm), kThick);
        }
        c.Line(sx * kCross, 0, sx * 0.4f, 0, kThick);
        c.Line(sx * 0.47f, 0, sx * 0.77f, 0, kThin);
        for (int i = 0; i <= 6; i++) {
            float x = sx * (0.47f + float(i) * 0.05f), tall = i % 3 ? 0.014f : 0.028f;
            c.Line(x, -tall, x, tall, kThin);
        }
        c.Line(0, sx * kCross, 0, sx * 0.4f, kThick);
    }
    constexpr Rung kRungs[] = {{0.5f, 0.055f, "100"}, {0.6f, 0.042f, "200"}, {0.7f, 0.03f, "300"}};
    c.Line(0, 0.46f, 0, 0.72f, kThin);
    for (const Rung& r : kRungs) {
        c.Line(-r.half, r.y, r.half, r.y, kThin);
        c.Number(r.number, r.half + 0.025f, r.y - 0.018f, 0.036f);
    }
}

// a long gun's: hairlines with a tick each step and a longer one each second, heavy bars out from them, and the drop of its
// slow rounds under a lit point
void DrawAw50f(Canvas& c) {
    constexpr float kStep = 0.055f, kFineTo = 0.55f, kGap = 0.016f, kBar = 0.017f;
    float line = c.Pixels(2);
    for (float s : {-1.0f, 1.0f}) {
        c.Line(s, 0, s * kFineTo, 0, kBar), c.Line(s * kFineTo, 0, s * kGap, 0, c.Fine());
        c.Line(0, s * kFineTo, 0, s * kGap, c.Fine());
        for (int i = 1; i < 10; i++) {
            float at = s * float(i) * kStep, tall = i % 2 ? 0.009f : 0.018f;
            c.Line(at, -tall, at, tall, c.Fine());
            if (s < 0) c.Line(-tall, at, tall, at, c.Fine());
        }
    }
    c.Line(0, kFineTo, 0, 1, kBar);
    constexpr Rung kRungs[] = {{0.11f, 0.1f, "6"}, {0.22f, 0.085f, "8"}, {0.33f, 0.07f, "10"}, {0.44f, 0.055f, "12"}};
    for (const Rung& r : kRungs) {
        c.Line(-r.half, r.y, r.half, r.y, line);
        for (float s : {-1.0f, 1.0f}) c.Line(s * r.half, r.y - 0.01f, s * r.half, r.y + 0.01f, line);
        c.Number(r.number, r.half + 0.025f, r.y - 0.015f, 0.03f);
    }
    // a man's height by his distance, on the left
    constexpr float kLow = 0.42f;
    float x = -0.62f;
    c.Line(-0.64f, kLow, -0.3f, kLow, line);
    for (float tall : {0.15f, 0.115f, 0.09f, 0.07f}) c.Line(x, kLow - tall, x + 0.055f, kLow - tall, line), x += 0.08f;
    c.Light(true);
    c.Dot(0, 0, 0.0026f, 0.0026f);
}

// the Russian PSO-1's: a chevron to aim by and three under it for further off, ticks to the sides, and a curve a man fits
// under by his distance
void DrawDragunov(Canvas& c) {
    float line = c.Pixels(2);
    constexpr float kStep = 0.034f;
    for (float s : {-1.0f, 1.0f}) {
        for (int i = 2; i <= 10; i++) {
            float x = s * (0.02f + float(i) * kStep), tall = i % 5 ? 0.02f : 0.036f;
            c.Line(x, 0, x, tall, line);
        }
        c.Line(s * (0.02f + 2 * kStep), 0, s * (0.02f + 10 * kStep), 0, c.Fine());
        c.Number("10", s * (0.02f + 10 * kStep) - 0.026f, 0.052f, 0.034f);
    }
    // the curve: half as high at twice the distance
    constexpr float kLow = 0.5f, kLeft = -0.62f, kWide = 0.36f;
    constexpr std::string_view kFar[] = {"2", "4", "6", "8", "10"};
    auto high = [](float far) { return 0.36f / far; };  // far in units of 200 m, from 1 to 5
    auto across = [&](float far) { return kLeft + kWide * (far - 1) / 4; };
    c.Line(kLeft - 0.03f, kLow, kLeft + kWide + 0.03f, kLow, line);
    for (int i = 0; i < 48; i++) {
        float a = 1 + float(i) / 12, b = a + 1.0f / 12;
        c.Line(across(a), kLow - high(a), across(b), kLow - high(b), line);
    }
    for (int i = 0; i < 5; i++) {
        float far = float(i + 1), x = across(far), y = kLow - high(far);
        c.Line(x, y, x, y - 0.018f, line);
        c.Number(kFar[i], x - (i == 4 ? 0.022f : 0.008f), y - 0.058f, 0.03f);
    }
    c.Light(true);
    c.Chevron(0.0145f, 1.15f, 0.0042f);
    for (float y : {0.1f, 0.17f, 0.25f}) c.ChevronAt(y, 0.011f, 1.15f, 0.0033f);
}

// the AUG's own ring round the one it is on, thin, with a point in it, and bars in from the edge
void DrawAug(Canvas& c) {
    constexpr float kRing = 0.075f;
    float line = c.Pixels(2);
    c.Ring(0, 0, kRing, line);
    for (float s : {-1.0f, 1.0f}) {
        c.Tick(s, 0, kRing, 0.13f, line), c.Tick(0, s, kRing, 0.13f, line);
        c.Tick(s, 0, 0.45f, 1, 0.011f), c.Tick(0, s, 0.45f, 1, 0.011f);
    }
    c.Dot(0, 0, 0.0032f, 0.0032f);
    c.MeetTheEdge();
}

// the L85A1's SUSAT: no lines, but a pointer from below whose tip is where the round goes, lit along its middle
void DrawL85a1(Canvas& c) {
    c.Obelisk(0.034f, 0.86f);
    for (float s : {-1.0f, 1.0f}) {
        c.Tick(s, 0, 0.66f, 1, 0.016f);
        for (int i = 0; i < 3; i++) {
            float x = s * (0.3f + float(i) * 0.1f);
            c.Line(x, -0.014f, x, 0.014f, c.Pixels(2));
        }
    }
    c.MeetTheEdge();
    c.Light(true);
    c.Tick(0, 1, 0.05f, 0.3f, 0.005f);
    c.Dot(0, 0.004f, 0.0045f, 0.0045f);
}

// the TAR-21's, which only lights its marks up: a small ring with four ticks out of it and a dot
void DrawTar21(Canvas& c) {
    constexpr float kRing = 0.085f, kThick = 0.004f;
    c.Light(true);
    c.Ring(0, 0, kRing, kThick);
    for (float s : {-1.0f, 1.0f}) c.Tick(s, 0, kRing, kRing + 0.022f, kThick), c.Tick(0, s, kRing, kRing + 0.022f, kThick);
    c.Dot(0, 0, 0.0045f, 0.0045f);
}

// the XM8's own: a thin dark ring, and lit in its middle a small one in four parts round a dot
void DrawXm8(Canvas& c) {
    constexpr float kRing = 0.435f, kOut = 0.5f, kSmall = 0.0635f, kSmallOut = 0.081f, kThick = 0.0026f;
    constexpr float kSides[][2] = {{-1, 0}, {1, 0}, {0, 1}, {0, -1}};
    const float line = c.Pixels(2);
    c.Ring(0, 0, kRing, line);
    for (int i = 0; i < 3; i++) c.Tick(kSides[i][0], kSides[i][1], kRing, kOut, c.Pixels(3));
    c.Light(true);
    for (auto [x, y] : kSides) {
        c.Ring(0, 0, kSmall, kThick, 32, x, y);
        c.Tick(x, y, kSmall, kSmallOut, kThick);
    }
    c.Dot(0, 0, 0.0032f, 0.0032f);
}

// the RPG-7's PGO-7: a net of ranges, 200 to 500 m, by the wind's ticks to the sides, and the curve for a tank's height
void DrawRpg7(Canvas& c) {
    float line = c.Pixels(2);
    constexpr float kDown = 0.095f, kAcross = 0.075f;
    constexpr std::string_view kFar[] = {"2", "3", "4", "5"};
    for (int row = 0; row < 4; row++) {
        float y = float(row) * kDown, half = kAcross * float(row < 3 ? 5 : 3);
        for (float s : {-1.0f, 1.0f}) c.Line(s * 0.035f, y, s * half, y, row ? line : c.Fine());
        c.Number(kFar[row], half + 0.03f, y - 0.018f, 0.036f);
    }
    for (float s : {-1.0f, 1.0f}) {
        for (int i = 1; i <= 5; i++) {
            float x = s * float(i) * kAcross;
            c.Line(x, i % 5 ? -0.014f : -0.03f, x, (i <= 3 ? 3 : 2) * kDown, c.Fine());
        }
    }
    c.Line(0, 0.045f, 0, 3 * kDown + 0.12f, line);
    constexpr float kLow = 0.62f, kLeft = 0.16f, kWide = 0.36f;
    c.Line(kLeft, kLow, kLeft + kWide, kLow, line);
    for (int i = 0; i < 36; i++) {
        auto at = [&](int n) { return std::pair{kLeft + kWide * float(n) / 36, kLow - 0.36f / (2 + float(n) / 6)}; };
        auto [x0, y0] = at(i);
        auto [x1, y1] = at(i + 1);
        c.Line(x0, y0, x1, y1, line);
        if (i % 9 == 0) c.Line(x0, y0, x0, y0 - 0.02f, line);
    }
    c.Light(true);
    constexpr float kThin = 0.005f;
    for (float s : {-1.0f, 1.0f}) c.Line(s * 0.012f, 0, s * 0.032f, 0, kThin), c.Line(0, s * 0.012f, 0, s * 0.032f, kThin);
}

}  // namespace

ScopeStyle game::StyleOfScope(uint32_t weapon) {
    weapon = LikeBow(weapon);
    if (int gun = PcGunAt(weapon); gun >= 0) return PcGunScope(size_t(gun));
    if (weapon >= kWinterFirst && weapon <= kWinterLast) return ScopeStyle::Winter;
    if (weapon == kCrossbow) return ScopeStyle::Crossbow;
    if (std::ranges::find(kScopedSg552, weapon) != std::end(kScopedSg552)) return ScopeStyle::Rifle;
    if (std::ranges::find(kGrenadeLaunchers, weapon) != std::end(kGrenadeLaunchers)) return ScopeStyle::Grenade;
    if (std::ranges::find(kSentinel, weapon) != std::end(kSentinel)) return ScopeStyle::Sentinel;
    if (weapon >= kRocketFirst && weapon <= kRocketLast) return ScopeStyle::Rocket;
    if (weapon == kAims[0] || weapon == kAims[1]) return ScopeStyle::Aims;
    return ScopeStyle::Sniper;
}

uint32_t game::ScopeColour(ScopeStyle style) { return GlassOf(style).colour; }

std::pair<float, float> game::ScopeSurround(ScopeStyle style) { return {GlassOf(style).dark, GlassOf(style).glow}; }

uint32_t game::ScopeExtent(ScopeStyle style, uint32_t side) {
    Glass glass = GlassOf(style);
    return 2 * uint32_t(std::ceil((glass.radius + glass.soft) * float(side)));
}

float game::ScopeGlassSize(ScopeStyle style) {
    constexpr float kSnipers = 0.831f;  // the radius of the game's own sniper scope, which DrawGlass's sizes count in
    Glass glass = GlassOf(style);
    if (glass.screen) return 0;
    return (glass.radius + glass.soft / 2) / kSnipers;  // the sniper rifle's as large as the covert one's now
}

float game::ScopeZoomRadius(ScopeStyle style) {
    constexpr float kOutside = 0.11f;
    return GlassOf(style).radius + kOutside;
}

Picture game::DrawStyledScope(ScopeStyle style, uint32_t side) {
    Canvas canvas(GlassOf(style), ScopeExtent(style, side), side);
    if (style == ScopeStyle::Winter) DrawWinter(canvas);
    if (style == ScopeStyle::Crossbow) DrawCrossbow(canvas);
    if (style == ScopeStyle::Rifle) DrawRifle(canvas);
    if (style == ScopeStyle::Grenade) DrawGrenade(canvas);
    if (style == ScopeStyle::Rocket || style == ScopeStyle::Sentinel) DrawRocket(canvas, style == ScopeStyle::Sentinel);
    if (style == ScopeStyle::Aims) DrawAims(canvas);
    if (style == ScopeStyle::Aw50f) DrawAw50f(canvas);
    if (style == ScopeStyle::Dragunov) DrawDragunov(canvas);
    if (style == ScopeStyle::Aug) DrawAug(canvas);
    if (style == ScopeStyle::L85a1) DrawL85a1(canvas);
    if (style == ScopeStyle::Tar21) DrawTar21(canvas);
    if (style == ScopeStyle::Rpg7) DrawRpg7(canvas);
    if (style == ScopeStyle::Xm8) DrawXm8(canvas);
    return canvas.Finish();
}

bool game::HasScope(uint32_t weapon) { return (Flags(weapon) & kAimsThroughScope) != 0; }

bool game::LooksThroughScope(uint32_t player) {
    constexpr uint32_t kWeapon = 0xB8, kAims = 0x50, kRecord = 0x52;
    uint32_t weapon = kernel::R32(player + kWeapon);
    return weapon && (G<uint8_t>(weapon + kAims) & 1) && (Flags(G<uint8_t>(weapon + kRecord)) & kAimsThroughScope);
}

void game::LeaveMissileView(uint32_t controller) {
    constexpr uint32_t kHud = 0x770, kPanels = 0x20, kPanelSize = 0x20, kShown = 4;
    constexpr uint32_t kScope = 6, kMissile = 9;
    uint32_t hud = kernel::R32(controller + kHud);
    if (!hud) return;
    auto shown = [&](uint32_t panel) -> uint8_t& { return G<uint8_t>(hud + kPanels + panel * kPanelSize + kShown); };
    if (!shown(kMissile)) return;
    shown(kScope) = 0;
    StopAiming(controller);  // nor any zoom: aim pressed while guiding the Sentinel's missile zoomed its camera
}

void game::StopAiming(uint32_t controller) {
    constexpr uint32_t kObjects = 0x1F6654, kPlayerIndex = 0x8DE, kWeapon = 0xB8, kAimBits = 0x50;
    constexpr uint32_t kZoom = 0x860, kZoomTo = 0x864;
    uint32_t player = kernel::R32(kObjects + G<int8_t>(controller + kPlayerIndex) * 4);
    uint32_t weapon = player ? kernel::R32(player + kWeapon) : 0;
    if (!weapon || !(G<uint8_t>(weapon + kAimBits) & 1)) return;
    G<uint8_t>(weapon + kAimBits) &= uint8_t(~1);
    G<float>(controller + kZoom) = G<float>(controller + kZoomTo) = 1;
}

void game::GiveScopes() {
    constexpr float kRocketZoom = 4;  // twice as near; the console's has none
    constexpr uint32_t kHeldForward[] = {0xE8, 0xF4};  // where the gun is before the eyes
    constexpr uint32_t kRaising = 0xB8;  // the gun's way up to the eye: none, as the other scoped guns
    constexpr float kAimsForward = -0.49f;             // the console's, -0.552, has it close and large
    for (uint32_t weapon : kAims)
        for (uint32_t at : kHeldForward) G<float>(Record(weapon) + at) = kAimsForward;
    for (uint32_t weapon : kAims) kernel::W32(Record(weapon) + kRaising, 0);
    for (uint32_t weapon : kGrenadeLaunchers) Flags(weapon) |= kAimsThroughScope;
    for (uint32_t weapon = kRocketFirst; weapon <= kRocketLast; weapon++) {
        if (PcGunAt(weapon) >= 0) continue;
        Flags(weapon) |= kAimsThroughScope;
        G<float>(Record(weapon) + kRecordZoom) = kRocketZoom;
    }
    for (uint32_t weapon : kScopedSg552) {
        if (PcGunAt(weapon) >= 0) continue;
        Flags(weapon) |= kAimsThroughScope;
    }
}
