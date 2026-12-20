// The game modes' HUD icons, drawn anew at any size in their own colours and layouts: Protection's shield, Demolition's
// bomb, Capture the Flag's flag, Assassination's target and rifle, Uplink's dish and GoldenEye Strike's two halves. Each
// is known by its bytes, the same in every map, so the game's memory stays as it is.
#include "d3d/mode_art.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <utility>

namespace gpu::sharp {
namespace {

struct Rgb {
    float r, g, b;
};

Rgb Mix(Rgb a, Rgb b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }

struct P {
    float x, y;
};

// signed distances in texels, below 0 inside

float Box(float x, float y, float x0, float y0, float x1, float y1, float round) {
    float qx = std::fabs(x - (x0 + x1) / 2) - ((x1 - x0) / 2 - round);
    float qy = std::fabs(y - (y0 + y1) / 2) - ((y1 - y0) / 2 - round);
    return std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - round;
}

float Circle(float x, float y, float cx, float cy, float r) { return std::hypot(x - cx, y - cy) - r; }

float Ellipse(float x, float y, float cx, float cy, float rx, float ry) {
    return (std::hypot((x - cx) / rx, (y - cy) / ry) - 1) * std::min(rx, ry);
}

// a stroke from a to b, its half width going from ra to rb
float Limb(float x, float y, P a, P b, float ra, float rb) {
    float px = x - a.x, py = y - a.y, dx = b.x - a.x, dy = b.y - a.y;
    float t = std::clamp((px * dx + py * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
    return std::hypot(px - dx * t, py - dy * t) - (ra + (rb - ra) * t);
}

float Seg(float x, float y, P a, P b, float r) { return Limb(x, y, a, b, r, r); }

float Path(float x, float y, std::initializer_list<P> points, float r) {
    float d = 1e9f;
    for (const P* p = points.begin(); p + 1 < points.end(); p++) d = std::min(d, Seg(x, y, p[0], p[1], r));
    return d;
}

// any outline without crossings
float Poly(float x, float y, std::initializer_list<P> corners) {
    float nearest = 1e9f;
    bool in = false;
    const P* c = corners.begin();
    size_t n = corners.size();
    for (size_t i = 0, j = n - 1; i < n; j = i++) {
        P a = c[i], b = c[j];
        float ex = b.x - a.x, ey = b.y - a.y, px = x - a.x, py = y - a.y;
        float t = std::clamp((px * ex + py * ey) / (ex * ex + ey * ey), 0.0f, 1.0f);
        nearest = std::min(nearest, std::hypot(px - ex * t, py - ey * t));
        if ((a.y > y) != (b.y > y) && x < ex * (y - a.y) / ey + a.x) in = !in;
    }
    return in ? -nearest : nearest;
}

// two shapes run softly into each other
float Smooth(float a, float b, float k) {
    float h = std::clamp(0.5f + 0.5f * (b - a) / k, 0.0f, 1.0f);
    return b * (1 - h) + a * h - k * h * (1 - h);
}

// a texel's colour, laid on in coats: each a shape's distance, its colour and how much of it shows
struct Pen {
    float x, y, scale;
    float c[3] = {0, 0, 0}, a = 0;  // premultiplied

    void Put(float out, Rgb col, float alpha = 1) {
        float k = std::clamp(0.5f - out * scale, 0.0f, 1.0f) * alpha;
        c[0] = c[0] * (1 - k) + col.r / 255 * k;
        c[1] = c[1] * (1 - k) + col.g / 255 * k;
        c[2] = c[2] * (1 - k) + col.b / 255 * k;
        a = a * (1 - k) + k;
    }
    // lit from the top left: hi there, lo at the far side
    Rgb Shade(float cx, float cy, float r, Rgb lo, Rgb hi) const {
        return Mix(hi, lo, std::clamp(((x - cx) * 0.6f + (y - cy) * 0.8f) / r * 0.5f + 0.5f, 0.0f, 1.0f));
    }
    uint32_t Texel() const {
        auto byte = [](float v) { return uint32_t(std::clamp(v, 0.0f, 1.0f) * 255 + 0.5f); };
        if (a <= 1e-4f) return 0;
        return byte(a) << 24 | byte(c[0] / a) << 16 | byte(c[1] / a) << 8 | byte(c[2] / a);
    }
};

void Shield(Pen& p) {
    float x = p.x, y = p.y;
    // a heater shield: straight sides down to the middle, then arcs to the point; a soft rise at the top; round corners
    float rise = std::clamp(1 - std::fabs(x - 8) / 3.6f, 0.0f, 1.0f);
    float top = 2.5f - 1.5f * rise * rise;
    constexpr float r = 0.9f;
    float left = y < 7 ? (1.4f + r) - x : Circle(x, y, 9.8f, 7, 8.4f - r);
    float right = y < 7 ? x - (14.6f - r) : Circle(x, y, 6.2f, 7, 8.4f - r);
    float body = std::max({left, right, (top + r) - y}) - r;
    float lit = std::clamp(((x - 8) * 0.55f + (y - 8) * 0.85f) / 9 * 0.5f + 0.5f, 0.0f, 1.0f);
    p.Put(body, {96, 98, 96});
    p.Put(body + 0.35f, Mix({176, 178, 176}, {112, 114, 112}, lit));
    p.Put(body + 1.25f, Mix({150, 152, 150}, {102, 104, 102}, lit));
}

void Bomb(Pen& p) {
    float x = p.x, y = p.y;
    // an iron ball lit from the top left, its fuse one arc over to the right and three sparks at its end
    float fuse = std::max(std::fabs(Circle(x, y, 18.4f, 9.2f, 5.4f)) - 0.6f, y - 9.4f);
    p.Put(std::max(fuse, x - 23.9f), {92, 90, 88});
    for (auto [a, b] : {std::pair<P, P>{{25.4f, 6.2f}, {28.8f, 3.6f}}, {{26.0f, 8.6f}, {30.0f, 8.8f}}, {{25.0f, 10.6f}, {27.6f, 13.2f}}})
        p.Put(Seg(x, y, a, b, 0.4f), {180, 180, 176}, 0.85f);
    p.Put(Box(x, y, 10.2f, 9.0f, 15.8f, 13.2f, 0.5f), p.Shade(13, 11, 4, {84, 84, 86}, {146, 146, 148}));
    p.Put(Box(x, y, 9.8f, 11.6f, 16.2f, 13.4f, 0.4f), {70, 70, 72});
    float ball = Circle(x, y, 13, 21, 9.4f);
    float lit = std::pow(1 - std::clamp(std::hypot(x - 9.6f, y - 17.2f) / 15.5f, 0.0f, 1.0f), 1.4f);
    p.Put(ball, Mix({62, 62, 66}, {178, 176, 180}, lit));
    p.Put(std::max(ball + 0.2f, -Circle(x, y, 12.2f, 20.2f, 9.2f)), {140, 140, 146}, 0.35f);  // light bounced back below
    p.Put(Ellipse(x, y, 9.8f, 16.6f, 2.4f, 1.5f), {255, 255, 255}, 0.18f);
}

void Flag(Pen& p) {
    float x = p.x, y = p.y;
    // a plain pole and black cloth in one gentle wave, the emblem's two crescents flat on it
    constexpr Rgb kBlack{14, 14, 14};
    p.Put(Box(x, y, 2.2f, 2.6f, 3.8f, 30.4f, 0), kBlack);
    float t = std::clamp((x - 3.6f) / 22, 0.0f, 1.0f);
    float wave = 0.9f * std::sin(t * 6.2831853f);
    float cloth = std::max({(3.6f + wave) - y, y - (18.0f + wave), 3.0f - x, x - 25.6f});
    p.Put(cloth, kBlack);
    float left = std::max({Circle(x, y, 12.9f, 11.0f, 4.9f), -Circle(x, y, 14.7f, 10.6f, 4.0f), x - 13.7f});
    float right = std::max({Circle(x, y, 14.1f, 11.2f, 4.5f), -Circle(x, y, 12.5f, 11.5f, 3.9f), 12.9f - x});
    p.Put(std::max(std::min(left, right), cloth + 1.0f), {156, 153, 156});
}

void Target(Pen& p) {
    float x = p.x, y = p.y;
    constexpr float cx = 18.5f, cy = 20.5f;
    float ring = std::min({std::fabs(Circle(x, y, cx, cy, 15.4f)) - 0.9f, Seg(x, y, {cx, 0.2f}, {cx, 9.5f}, 0.55f),
                           Seg(x, y, {cx, 31.5f}, {cx, 40.8f}, 0.55f), Seg(x, y, {0.2f, cy}, {9.5f, cy}, 0.55f),
                           Seg(x, y, {27.5f, cy}, {36.8f, cy}, 0.55f)});
    p.Put(ring, {16, 150, 96}, 0.62f);
    // a running man in the round: limbs that taper, joined softly, a pistol held out ahead
    float torso = Poly(x, y, {{17.0f, 12.0f}, {21.6f, 11.4f}, {22.5f, 14.4f}, {21.2f, 19.4f}, {21.4f, 21.8f}, {16.2f, 22.0f},
                              {16.0f, 18.6f}, {16.2f, 14.8f}});
    const float parts[] = {
        Limb(x, y, {21.2f, 10.6f}, {20.6f, 12.2f}, 0.9f, 1.1f),  torso - 0.2f,
        Limb(x, y, {17.6f, 20.8f}, {15.2f, 25.2f}, 1.9f, 1.35f), Limb(x, y, {15.2f, 25.2f}, {12.4f, 29.2f}, 1.25f, 0.85f),
        Limb(x, y, {12.4f, 29.4f}, {10.4f, 30.6f}, 0.75f, 0.55f), Limb(x, y, {20.0f, 20.8f}, {23.0f, 24.2f}, 1.9f, 1.35f),
        Limb(x, y, {23.0f, 24.2f}, {21.8f, 29.4f}, 1.25f, 0.85f), Limb(x, y, {21.8f, 30.0f}, {24.0f, 30.6f}, 0.75f, 0.55f),
        Limb(x, y, {17.8f, 12.8f}, {15.8f, 16.2f}, 1.15f, 0.9f), Limb(x, y, {15.8f, 16.2f}, {17.4f, 18.6f}, 0.9f, 0.7f),
        Limb(x, y, {21.0f, 12.8f}, {23.8f, 14.8f}, 1.2f, 0.95f), Limb(x, y, {23.8f, 14.8f}, {26.2f, 13.0f}, 0.95f, 0.75f)};
    float man = Circle(x, y, 21.8f, 9.3f, 1.95f);
    for (float part : parts) man = Smooth(man, part, 0.7f);
    constexpr Rgb kMan{16, 170, 106};
    p.Put(man, kMan);
    float gun = std::min(Limb(x, y, {25.8f, 13.2f}, {30.8f, 9.8f}, 0.75f, 0.6f),
                         Poly(x, y, {{25.4f, 12.6f}, {27.2f, 11.6f}, {28.2f, 14.2f}, {26.6f, 15.0f}}));
    p.Put(gun, kMan);
}

void Rifle(Pen& p) {
    float x = p.x, y = p.y;
    float stock = Poly(x, y, {{0.3f, 6.2f}, {2.2f, 4.4f}, {10.2f, 4.3f}, {12.6f, 5.8f}, {13.2f, 9.6f}, {9.6f, 10.2f},
                              {5.8f, 10.2f}, {5.4f, 12.0f}, {0.3f, 12.0f}});
    float grip = Poly(x, y, {{9.2f, 9.4f}, {13.0f, 9.0f}, {15.6f, 11.9f}, {10.6f, 12.0f}});
    float forend = Poly(x, y, {{32.4f, 8.2f}, {43.2f, 8.2f}, {43.2f, 9.1f}, {33.4f, 9.1f}});
    float gun = std::min({stock, grip, Box(x, y, 12, 5.7f, 43.2f, 8.3f, 0.3f), Box(x, y, 16.6f, 3.9f, 63.8f, 6.0f, 0.4f),
                          std::fabs(Circle(x, y, 14.3f, 8.9f, 1.35f)) - 0.45f, Box(x, y, 19.6f, 7.6f, 24.4f, 9.9f, 0.4f),
                          Box(x, y, 25, 7.6f, 26.6f, 8.8f, 0.2f), forend, Box(x, y, 15, 0.9f, 34.6f, 3.1f, 1.0f),
                          Box(x, y, 28.8f, -0.1f, 34.8f, 3.1f, 0.9f), Box(x, y, 19, 2.6f, 21, 4.2f, 0),
                          Box(x, y, 27, 2.6f, 29, 4.2f, 0)});
    p.Put(gun, {16, 170, 106});
    p.Put(Box(x, y, 16, 1.4f, 33.6f, 1.9f, 0.25f), {120, 235, 180}, 0.7f);  // the scope's shine
}

void Uplink(Pen& p) {
    float x = p.x, y = p.y;
    constexpr Rgb kGrey{123, 125, 123};
    // a dish on a short mast, its bowl open to the upper right with its feed before it, its back on a mount. The game
    // sets the icons side by side with no room between, so the bowl keeps 1.5 texels clear of each side
    constexpr float k = 0.78f;  // the dish's size, of the 16 texels across it once filled
    float base = Poly(x, y, {{3.8f, 58}, {12.2f, 58}, {10.8f, 55.8f}, {5.2f, 55.8f}});
    p.Put(std::min(base, Box(x, y, 7.0f, 47.5f, 9.0f, 56.2f, 0.4f)), kGrey);
    constexpr float cx = 8.0f, cy = 37.6f, dx = 0.819152f, dy = -0.573576f;  // 35 degrees up and to the right
    auto at = [&](float u, float v) { return P{cx + (u * dx - v * dy) * k, cy + (u * dy + v * dx) * k}; };
    float u = ((x - cx) * dx + (y - cy) * dy) / k, v = (-(x - cx) * dy + (y - cy) * dx) / k;
    float shell = Ellipse(u, v, 0, 0, 5.8f, 12.0f) * k;
    p.Put(Path(x, y, {at(-5.6f, 0), {7.0f, 44.0f}, {8.0f, 48.0f}}, 1.1f), kGrey);
    float back = std::clamp(-u / 5.8f, 0.0f, 1.0f) * 48;
    p.Put(std::max(shell, u * k), {150 - back, 152 - back, 150 - back});
    p.Put(std::max((std::fabs(u + 0.35f) - 0.35f) * k, shell), {186, 188, 186}, 0.8f);  // its rim, lit
    P feed = at(6.4f, 0);
    for (float side : {11.2f, -11.2f}) p.Put(Seg(x, y, at(0, side), feed, 0.35f), kGrey);
    p.Put(Circle(x, y, feed.x, feed.y, 1.0f), kGrey);
}

// a half with its round corners on the outer side only, square at the seam
float Half(float x, float y, float x0, float x1, bool round_left) {
    bool seam = round_left ? x > (x0 + x1) / 2 : x < (x0 + x1) / 2;
    return Box(x, y, x0, 5.2f, x1, 25.8f, seam ? 0 : 2.4f);
}

void GoldenEye(Pen& p, bool right) {
    float x = p.x, y = p.y;
    constexpr Rgb kGrey{123, 121, 123};
    Rgb gold = p.Shade(22, 15, 10, {208, 160, 18}, {240, 196, 40});
    float hollow = std::max(Half(x, y, 3.2f, 12.9f, true), -Circle(x, y, 15.5f, 15.5f, 6.6f));
    float sphere = Circle(x, y, 18.2f, 15.5f, 5.1f);
    float ball = std::min(Half(x, y, 17.1f, 27.7f, false), sphere);
    float lit = std::clamp(std::hypot(x - 16.4f, y - 13.6f) / 6.6f, 0.0f, 1.0f);
    if (right) {
        p.Put(hollow, kGrey, 0.51f);
        p.Put(ball, gold);
        p.Put(sphere, Mix({255, 240, 120}, {196, 140, 10}, lit));  // bevelled: lit at the top left, a darker rim below
        p.Put(std::max(sphere, -Circle(x, y, 17.6f, 14.9f, 4.3f)), {170, 118, 8}, 0.55f);
    } else {
        p.Put(hollow, gold);
        p.Put(ball, kGrey, 0.51f);
        p.Put(sphere, Mix({176, 174, 176}, {92, 90, 92}, lit), 0.6f);
    }
}

struct Mode {
    uint64_t bytes;  // FNV-1a of its top level
    uint32_t width, height;
    void (*draw)(Pen&);
};
constexpr Mode kModes[] = {
    {0xCA7C92E554783AEAull, 16, 16, Shield},  // MP_icon_protect
    {0x248B2BAFBCDFD5D1ull, 32, 32, Bomb},    // MP_icon_bomb
    {0x9226D75D04D7B24Dull, 32, 32, Flag},    // MP_icon_flag
    {0xFCCB4A442B9F954Bull, 64, 64, Target},  // MP_icon_target2
    {0xD2F58F8A598D512Bull, 64, 16, Rifle},   // MP_icon_assassin
    {0xA699669F360741DFull, 16, 64, Uplink},  // MP_icon_uplink
    {0x55DF7BFF643C3732ull, 32, 32, [](Pen& p) { GoldenEye(p, false); }},  // MP_icon_goldeneye_left
    {0x2023EC252909BB45ull, 32, 32, [](Pen& p) { GoldenEye(p, true); }},   // MP_icon_goldeneye_right
};

}  // namespace

bool DrawModeIcon(const TextureDesc& d, const std::vector<uint8_t>& guest, uint32_t scale, std::vector<uint32_t>& picture) {
    const size_t size = size_t(d.width) * d.height;  // DXT5: a byte a texel
    if (guest.size() != size) return false;
    uint64_t bytes = 0xCBF29CE484222325ull;
    for (uint8_t b : guest) bytes = (bytes ^ b) * 0x100000001B3ull;
    const Mode* mode = std::find_if(std::begin(kModes), std::end(kModes), [&](const Mode& m) {
        return m.bytes == bytes && m.width == d.width && m.height == d.height;
    });
    if (mode == std::end(kModes)) return false;
    const size_t w = size_t(d.width) * scale, h = size_t(d.height) * scale;
    for (size_t y = 0; y < h; y++)
        for (size_t x = 0; x < w; x++) {
            Pen p{(float(x) + 0.5f) / float(scale), (float(y) + 0.5f) / float(scale), float(scale)};
            mode->draw(p);
            picture[y * w + x] = p.Texel();
        }
    return true;
}

}  // namespace gpu::sharp
