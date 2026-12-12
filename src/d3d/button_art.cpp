// The button pictures as today's Xbox controller has them: A B X Y as coloured letters on dark discs, White and Black as
// LB and RB, the triggers as LT and RT, Start and Back as Menu and View, the d-pads with the arms meant lit white. Each
// exe keeps all its pictures in one atlas, known by its bytes; the pictures are drawn into their own boxes of its
// enlarged copy (sharp_art.cpp), so the game's memory stays as it is. The atlases' layout and the pictures are from 007
// Nightfire Remastered (MIT, third_party/nightfire_remastered).
#include "d3d/button_art.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "d3d/strokes.h"

namespace gpu::sharp {
namespace {

using namespace strokes;

constexpr Colour kDark{30, 30, 30, 255}, kWhite{255, 255, 255, 255}, kEdge{150, 150, 150, 255};

struct Box {
    int x0, y0, x1, y1;  // texels, inclusive
};
enum class Art { A, B, X, Y, Lb, Rb, Lt, Rt, Menu, View, Stick, DPad };
struct Picture {
    Box box;
    Art art;
    int lit = 0;  // a d-pad's arms: up 1, down 2, left 4, right 8
};

struct Atlas {
    uint32_t format;
    uint32_t w, h;
    uint64_t bytes;  // FNV-1a of them
    std::vector<Picture> pictures;
    Box green;  // a texel of the A button's, green in the palette the pictures are drawn with; empty without palettes
};

const Atlas kAtlases[] = {
    // default.xbe's, its help lines, hints and CONTROLS tab
    {0x06, 256, 128, 0xF0D6752BB8C56E3Bull,
     {{{1, 0, 17, 22}, Art::A}, {{25, 0, 41, 22}, Art::B}, {{49, 0, 65, 22}, Art::X}, {{71, 0, 87, 22}, Art::Y},
      {{92, 0, 108, 21}, Art::Lb}, {{116, 0, 132, 21}, Art::Rb}, {{0, 23, 25, 45}, Art::Menu},
      {{28, 23, 51, 45}, Art::View}, {{52, 48, 65, 69}, Art::Lt}, {{70, 48, 83, 69}, Art::Rt},
      {{54, 25, 74, 46}, Art::Stick}, {{77, 25, 97, 45}, Art::Stick}, {{210, 1, 231, 22}, Art::DPad, 15},
      {{1, 48, 22, 69}, Art::DPad, 3}, {{26, 48, 47, 69}, Art::DPad, 12}},
     {}},
    // Driving.xbe's, its HUD and menus
    {0x0B, 256, 256, 0x96C6096C3CB2BF53ull,
     {{{224, 97, 238, 114}, Art::A}, {{232, 20, 245, 40}, Art::B}, {{232, 1, 245, 19}, Art::X},
      {{235, 195, 249, 214}, Art::Y}, {{235, 215, 249, 234}, Art::Rb}, {{235, 235, 249, 254}, Art::Lb},
      {{162, 58, 184, 75}, Art::Menu}, {{162, 138, 184, 157}, Art::View}, {{242, 111, 255, 130}, Art::Lt},
      {{242, 152, 255, 172}, Art::Rt}, {{211, 19, 229, 36}, Art::Stick}, {{211, 0, 229, 15}, Art::Stick},
      {{220, 117, 239, 136}, Art::DPad, 3}, {{222, 137, 241, 156}, Art::DPad, 3}, {{221, 160, 240, 178}, Art::DPad, 12},
      {{160, 158, 182, 178}, Art::DPad, 12}},
     {228, 103, 230, 105}},
};

// the box's middle and the side of the square inside it
struct Square {
    float cx, cy, side;
};
Square Middle(Area a) { return {(a.x0 + a.x1) / 2, (a.y0 + a.y1) / 2, std::min(a.x1 - a.x0, a.y1 - a.y0)}; }
Area Around(Square q, float side) { return {q.cx - side / 2, q.cy - side / 2, q.cx + side / 2, q.cy + side / 2}; }

// a dark disc with a lighter rim
void Disc(Canvas& c, float cx, float cy, float r) {
    float rim = std::max(0.5f, r * 0.1f);
    Area a{cx - r - 1, cy - r - 1, cx + r + 1, cy + r + 1};
    Fill(c, a, kEdge, [&](float x, float y) { return CircleDistance(x, y, cx, cy, r); });
    Fill(c, a, kDark, [&](float x, float y) { return CircleDistance(x, y, cx, cy, r - rim); });
}

// A B X Y: the letter in the button's colour on a dark disc
void FaceButton(Canvas& c, Area a, const char* letter, Colour colour) {
    Square q = Middle(a);
    float r = q.side / 2 - 0.5f;
    Disc(c, q.cx, q.cy, r);
    Text(c, letter, q.cx, q.cy, r * 1.1f, std::max(0.6f, r * 0.24f), colour);
}

// LT RT LB RB: a plate with the label, a trigger rounder at the top than a bumper
void Shoulder(Canvas& c, Area plate, bool trigger, const char* label) {
    float w = plate.x1 - plate.x0, h = plate.y1 - plate.y0;
    float top = trigger ? w * 0.3f : h * 0.25f, bottom = trigger ? w * 0.1f : h * 0.25f, rim = std::max(0.5f, w * 0.06f);
    Fill(c, plate, kEdge, [&](float x, float y) { return BoxDistance(x, y, plate, top, bottom); });
    Fill(c, plate, kDark, [&](float x, float y) { return BoxDistance(x, y, plate, top, bottom) + rim; });
    float height = std::min(h * 0.45f, (w - 2 * rim) * 0.8f / TextWidth(label, 1));
    Text(c, label, (plate.x0 + plate.x1) / 2, (plate.y0 + plate.y1) / 2, height, std::max(0.45f, height * 0.19f), kWhite);
}

// Menu (three lines) and View (two overlapping squares) on a dark disc
void Menu(Canvas& c, Area a) {
    Square q = Middle(a);
    float r = q.side / 2 - 0.5f, k = r / 7;
    Disc(c, q.cx, q.cy, r);
    std::vector<Segment> lines;
    for (int i = -1; i <= 1; i++) lines.push_back({{q.cx - 2.6f * k, q.cy + i * 2.8f * k}, {q.cx + 2.6f * k, q.cy + i * 2.8f * k}});
    Fill(c, Around(q, r * 1.5f), kWhite, [&](float x, float y) { return StrokeDistance(x, y, lines, std::max(0.4f, 0.6f * k)); });
}

void View(Canvas& c, Area a) {
    Square q = Middle(a);
    float r = q.side / 2 - 0.5f, k = r / 7;
    Disc(c, q.cx, q.cy, r);
    auto square = [&](float x0, float y0, bool front) {
        Area s{x0, y0, x0 + 4.4f * k, y0 + 4.4f * k};
        std::vector<Segment> edges = {{{s.x0, s.y0}, {s.x1, s.y0}}, {{s.x1, s.y0}, {s.x1, s.y1}},
                                      {{s.x1, s.y1}, {s.x0, s.y1}}, {{s.x0, s.y1}, {s.x0, s.y0}}};
        Area around{s.x0 - 1, s.y0 - 1, s.x1 + 1, s.y1 + 1};
        if (front) Fill(c, around, kDark, [&](float x, float y) { return BoxDistance(x, y, s, 0.5f * k, 0.5f * k); });
        Fill(c, around, kWhite, [&](float x, float y) { return StrokeDistance(x, y, edges, std::max(0.4f, 0.55f * k)); });
    };
    square(q.cx - 3.6f * k, q.cy - 3.6f * k, false);
    square(q.cx - 0.8f * k, q.cy - 0.8f * k, true);
}

// a d-pad: a dark disc with the cross, the arms named lit (up 1, down 2, left 4, right 8) white
void DPad(Canvas& c, Area box, int lit) {
    Square q = Middle(box);
    Area a = Around(q, q.side);
    float k = q.side / 20, rim = std::max(0.5f, 0.8f * k);
    Fill(c, a, kEdge, [&](float x, float y) { return EllipseDistance(x, y, a); });
    Area in{a.x0 + rim, a.y0 + rim, a.x1 - rim, a.y1 - rim};
    Fill(c, a, kDark, [&](float x, float y) { return EllipseDistance(x, y, in); });
    float w = 2.6f * k, l = q.side / 2 - 3.0f * k, round = 0.8f * k;
    Area arms[4] = {{q.cx - w, q.cy - l, q.cx + w, q.cy}, {q.cx - w, q.cy, q.cx + w, q.cy + l},
                    {q.cx - l, q.cy - w, q.cx, q.cy + w}, {q.cx, q.cy - w, q.cx + l, q.cy + w}};
    constexpr Colour kArm{110, 110, 110, 255};
    for (int i = 0; i < 4; i++)
        Fill(c, arms[i], kArm, [&](float x, float y) { return BoxDistance(x, y, arms[i], round, round); });
    for (int i = 0; i < 4; i++) {
        if (!(lit >> i & 1)) continue;
        Area arm = arms[i];  // its outer part, the middle left grey
        if (i == 0) arm.y1 -= w;
        if (i == 1) arm.y0 += w;
        if (i == 2) arm.x1 -= w;
        if (i == 3) arm.x0 += w;
        Fill(c, arm, kWhite, [&](float x, float y) { return BoxDistance(x, y, arm, round, round); });
    }
}

// a thumbstick from above: a dark cap, its dished top a ring lighter
void Stick(Canvas& c, Area box) {
    Square q = Middle(box);
    Area a = Around(q, q.side);
    float rim = std::max(0.5f, q.side * 0.04f);
    Fill(c, a, kEdge, [&](float x, float y) { return EllipseDistance(x, y, a); });
    Area in{a.x0 + rim, a.y0 + rim, a.x1 - rim, a.y1 - rim};
    Fill(c, a, kDark, [&](float x, float y) { return EllipseDistance(x, y, in); });
    float d = q.side * 0.2f;
    Area dish{a.x0 + d, a.y0 + d, a.x1 - d, a.y1 - d};
    constexpr Colour kRing{80, 80, 80, 255};
    Fill(c, a, kRing, [&](float x, float y) { return std::abs(EllipseDistance(x, y, dish)) - rim * 0.75f; });
}

Area Inset(const Box& b) { return {float(b.x0), float(b.y0), float(b.x1 + 1), float(b.y1 + 1)}; }

void Draw(Canvas& c, const Picture& p) {
    Area a = Inset(p.box);
    float w = a.x1 - a.x0;
    float h = a.y1 - a.y0;
    Area trigger{a.x0 + w * 0.08f, a.y0 + h * 0.12f, a.x1 - w * 0.08f, a.y1 - h * 0.12f};
    float bumper_h = std::min(h * 0.6f, w * 0.75f);
    float middle = (a.y0 + a.y1) / 2;
    Area bumper{a.x0 + 0.5f, middle - bumper_h / 2, a.x1 - 0.5f, middle + bumper_h / 2};
    switch (p.art) {
        case Art::A: return FaceButton(c, a, "A", {100, 200, 60, 255});
        case Art::B: return FaceButton(c, a, "B", {235, 60, 60, 255});
        case Art::X: return FaceButton(c, a, "X", {50, 140, 245, 255});
        case Art::Y: return FaceButton(c, a, "Y", {250, 200, 40, 255});
        case Art::Lb: return Shoulder(c, bumper, false, "LB");
        case Art::Rb: return Shoulder(c, bumper, false, "RB");
        case Art::Lt: return Shoulder(c, trigger, true, "LT");
        case Art::Rt: return Shoulder(c, trigger, true, "RT");
        case Art::Menu: return Menu(c, a);
        case Art::View: return View(c, a);
        case Art::Stick: return Stick(c, a);
        case Art::DPad: return DPad(c, a, p.lit);
    }
}

uint64_t Fnv(const std::vector<uint8_t>& bytes) {
    uint64_t h = 0xCBF29CE484222325ull;
    for (uint8_t b : bytes) h = (h ^ b) * 0x100000001B3ull;
    return h;
}

uint32_t Straight(const std::array<float, 4>& p) {
    if (p[3] <= 0) return 0;
    auto channel = [&](float v) { return uint32_t(std::clamp(v * 255 + 0.5f, 0.0f, 255.0f)); };
    return channel(p[2] / p[3]) | channel(p[1] / p[3]) << 8 | channel(p[0] / p[3]) << 16 | channel(p[3]) << 24;
}

bool Green(uint32_t bgra) {
    constexpr uint32_t kMargin = 24;
    uint32_t b = bgra & 0xFF;
    uint32_t g = bgra >> 8 & 0xFF;
    uint32_t r = bgra >> 16 & 0xFF;
    return g > r + kMargin && g > b + kMargin;
}

}  // namespace

bool ButtonAtlasSize(const TextureDesc& d) {
    return std::any_of(std::begin(kAtlases), std::end(kAtlases), [&](const Atlas& a) {
        return a.format == d.format && a.w == d.width && a.h == d.height;
    });
}

bool ButtonAtlas(const TextureDesc& d, const std::vector<uint8_t>& guest) {
    if (!ButtonAtlasSize(d)) return false;
    uint64_t bytes = Fnv(guest);
    return std::any_of(std::begin(kAtlases), std::end(kAtlases),
                       [&](const Atlas& a) { return a.bytes == bytes && a.format == d.format; });
}

bool DrawButtons(const TextureDesc& d, const std::vector<uint8_t>& guest, const std::vector<uint32_t>& texels,
                 uint32_t scale, std::vector<uint32_t>& picture) {
    if (!ButtonAtlasSize(d)) return false;
    uint64_t bytes = Fnv(guest);
    for (const Atlas& a : kAtlases) {
        if (a.bytes != bytes || a.format != d.format) continue;
        if (a.green.x1 && !Green(texels[size_t(a.green.y0) * a.w + size_t(a.green.x0)])) return false;
        Canvas c;
        c.scale = int(scale);
        c.size = int(std::max(a.w, a.h) * scale);
        c.px.assign(size_t(c.size) * size_t(c.size), {0, 0, 0, 0});
        for (const Picture& p : a.pictures) Draw(c, p);
        size_t width = size_t(a.w) * scale;
        for (const Picture& p : a.pictures) {
            for (size_t y = size_t(p.box.y0) * scale; y < size_t(p.box.y1 + 1) * scale; y++) {
                for (size_t x = size_t(p.box.x0) * scale; x < size_t(p.box.x1 + 1) * scale; x++) {
                    picture[y * width + x] = Straight(c.px[y * size_t(c.size) + x]);
                }
            }
        }
        return true;
    }
    return false;
}

}  // namespace gpu::sharp
