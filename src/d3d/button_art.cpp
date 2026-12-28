// The button pictures as today's Xbox controller has them: A B X Y as coloured letters on dark discs, White and Black as
// LB and RB, the triggers as LT and RT, Start and Back as Menu and View, the d-pads with the arms meant lit white. The
// codename keyboard keeps its look, its marks drawn anew. Each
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
enum class Art { A, B, X, Y, Lb, Rb, Lt, Rt, Menu, View, Stick, DPad, Left, Right, Tick, Dot, Corner, Frame };
struct Picture {
    Box box;
    Art art;
    int lit = 0;  // a d-pad's arms: up 1, down 2, left 4, right 8
    float wide = 1;  // how much wider than tall the game shows a texel of it: drawn that much narrower, it looks true
};

struct Atlas {
    uint32_t format;
    uint32_t w, h;
    uint64_t bytes;  // FNV-1a of them
    std::vector<Picture> pictures;
    Box green;  // a texel of the A button's, green in the palette the pictures are drawn with; empty without palettes
};

const Atlas kAtlases[] = {
    // default.xbe's, its help lines, hints and CONTROLS tab. The game shows each at its own size (its table of
    // pictures, 0x17BDC0), 20 tall: `wide` is that size over the box's. Menu and View take boxes as A's, and the
    // triggers are shown wider, as the buttons' table has them (src/game/prompts.cpp)
    {0x06, 256, 128, 0xF0D6752BB8C56E3Bull,
     {{{1, 0, 17, 22}, Art::A, 0, 1.1f}, {{25, 0, 41, 22}, Art::B, 0, 1.1f}, {{49, 0, 65, 22}, Art::X, 0, 1.1f},
      {{71, 0, 87, 22}, Art::Y, 0, 1.1f}, {{92, 0, 108, 21}, Art::Lb, 0, 1.1f}, {{116, 0, 132, 21}, Art::Rb, 0, 1.1f},
      {{5, 23, 21, 44}, Art::Menu, 0, 1.1f}, {{32, 23, 48, 44}, Art::View, 0, 1.1f},
      {{52, 48, 65, 70}, Art::Lt, 0, 17.0f / 14 * 23 / 20}, {{70, 48, 83, 70}, Art::Rt, 0, 17.0f / 14 * 23 / 20},
      {{54, 25, 74, 45}, Art::Stick, 0, 17.0f / 20}, {{77, 25, 97, 45}, Art::Stick, 0, 17.0f / 20},
      {{210, 1, 231, 22}, Art::DPad, 15, 17.0f / 20}, {{1, 48, 22, 69}, Art::DPad, 3, 17.0f / 20},
      {{26, 48, 47, 69}, Art::DPad, 12, 17.0f / 20},
      // the codename keyboard's: its arrows, tick and full stop, its name bar's round corner and its frame
      {{102, 50, 119, 66}, Art::Left}, {{135, 50, 165, 66}, Art::Right}, {{176, 57, 191, 68}, Art::Tick},
      {{198, 59, 205, 65}, Art::Dot}, {{102, 25, 130, 47}, Art::Corner}, {{122, 51, 129, 58}, Art::Frame}},
     {}},
    // Driving.xbe's, its HUD and menus: each box is the part of the sheet the game shows, as data\gfx\data\hudNTSC.gal
    // gives it (pauseN2.fsh's pictures, by their names), so none of the console's picture is left round ours
    {0x0B, 256, 256, 0x96C6096C3CB2BF53ull,
     {{{223, 97, 238, 116}, Art::A},                        // selectButXBOX, controlsXBOXA
      {{230, 20, 245, 39}, Art::B},                         // backButXBOX
      {{230, 0, 245, 19}, Art::X},                          // invertButXBOX
      {{234, 195, 249, 214}, Art::Y},                       // controlsXBOXY
      {{234, 215, 249, 234}, Art::Rb},                      // controlsXBOXBlack
      {{235, 235, 249, 254}, Art::Lb},                      // controlsXBOXWhite
      {{162, 58, 184, 77}, Art::Menu},                      // continueButXBOX
      {{162, 139, 184, 158}, Art::View},                    // the sheet's Back, which no page names
      {{242, 111, 254, 130}, Art::Lt},                      // controlsXBOXLT
      {{242, 152, 254, 171}, Art::Rt},                      // controlsXBOXRT
      {{211, 20, 229, 38}, Art::Stick},                     // controlsXBOXLA
      {{211, 0, 229, 18}, Art::Stick},                      // controlsXBOXRA
      {{220, 118, 238, 136}, Art::DPad, 3},                 // scrollButXBOX
      {{222, 137, 240, 156}, Art::DPad, 3},                 // scrollButPS2
      {{221, 159, 239, 177}, Art::DPad, 12},                // changepageButXBOX
      {{162, 159, 181, 176}, Art::DPad, 12}},               // changepageButPS2
     {228, 103, 230, 105}},
    // Driving.xbe's, its hints over the HUD, each taller than wide: hudNTSC.gal's pictures of UF2_HUD2.fsh
    {0x0B, 256, 256, 0x2577328A04D8168Full,
     {{{128, 47, 170, 101}, Art::A},     // XBOXA
      {{171, 47, 213, 101}, Art::X},     // XBOXX
      {{172, 156, 205, 207}, Art::Rt},   // XBOXRT, and as French and Swedish name it
      {{178, 102, 211, 153}, Art::Rt},
      {{215, 102, 248, 153}, Art::Rt}},
     {}},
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

// the codename keyboard's marks, in texels of the picture they take the place of
constexpr Colour kSand{250, 219, 179, 224}, kMint{218, 242, 218, 240}, kBlack{0, 0, 0, 255}, kGlass{0, 0, 0, 163};

// to the left with its tip at the area's left edge, to the right with it at the right one
void Arrow(Canvas& c, Area a, bool left) {
    constexpr float kHead = 9.2f, kHalf = 4.4f;
    const float middle = (a.y0 + a.y1) / 2, tall = (a.y1 - a.y0) / 2 - 0.2f;
    const float tip = left ? a.x0 + 0.3f : a.x1 - 0.3f, back = left ? tip + kHead : tip - kHead, end = left ? a.x1 - 0.3f : a.x0 + 1.3f;
    const std::vector<Pt> head = left ? std::vector<Pt>{{tip, middle}, {back, middle - tall}, {back, middle + tall}}
                                      : std::vector<Pt>{{tip, middle}, {back, middle + tall}, {back, middle - tall}};
    const Area shaft{std::min(back, end), middle - kHalf, std::max(back, end), middle + kHalf};
    Fill(c, a, kSand, [&](float x, float y) { return std::min(PolygonDistance(x, y, head), BoxDistance(x, y, shaft, 0, 0)); });
}

// heavy at its foot and running out to a point
void Tick(Canvas& c, Area a) {
    const auto at = [&](float x, float y) { return Pt{a.x0 + x, a.y0 + y}; };
    const std::vector<Pt> down = {at(0.1f, 5.0f), at(4.4f, 8.2f), at(4.3f, 11.9f), at(0.1f, 7.7f)};
    const std::vector<Pt> up = {at(4.4f, 8.2f), at(15.8f, 0.2f), at(11.2f, 5.6f), at(4.3f, 11.9f)};
    Fill(c, a, kMint, [&](float x, float y) { return std::min(PolygonDistance(x, y, down), PolygonDistance(x, y, up)); });
}

void KeyboardCorner(Canvas& c, Area a) {
    const float w = a.x1 - a.x0, h = a.y1 - a.y0;
    Fill(c, a, kBlack, [&](float x, float y) { return EllipseDistance(x, y, {a.x0 - w, a.y0, a.x1, a.y1 + h}); });
}

void KeyboardFrame(Canvas& c, Area a) {
    constexpr float kLine = 2, kRight = 1.75f;  // the game stretches the middle right up to the line
    Fill(c, a, kBlack, [&](float x, float y) {
        const Area in{a.x0 + kLine, a.y0 + kLine, a.x1 - kRight, a.y1 - kLine};
        return -BoxDistance(x, y, in, 0, 0);
    });
    Fill(c, {a.x0 + kLine, a.y0 + kLine, a.x1 - kRight, a.y1 - kLine}, kGlass, [](float, float) { return -1.0f; });
}

Area Inset(const Box& b) { return {float(b.x0), float(b.y0), float(b.x1 + 1), float(b.y1 + 1)}; }

void Draw(Canvas& c, Area a, const Picture& p) {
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
        case Art::Left: return Arrow(c, a, true);
        case Art::Right: return Arrow(c, a, false);
        case Art::Tick: return Tick(c, a);
        case Art::Dot: return Fill(c, a, kSand, [&](float x, float y) { return CircleDistance(x, y, a.x0 + 4.5f, (a.y0 + a.y1) / 2, 3.2f); });
        case Art::Corner: return KeyboardCorner(c, a);
        case Art::Frame: return KeyboardFrame(c, a);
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
        size_t width = size_t(a.w) * scale;
        for (const Picture& p : a.pictures) {
            Area box = Inset(p.box);
            // drawn as the game shows it, in a box of its own, then narrowed (or widened) into the atlas's
            Canvas own;
            own.scale = int(scale);
            own.size = int(std::ceil(std::max((box.x1 - box.x0) * p.wide, box.y1 - box.y0) + 1)) * int(scale);
            own.px.assign(size_t(own.size) * size_t(own.size), {0, 0, 0, 0});
            Draw(own, {0, 0, (box.x1 - box.x0) * p.wide, box.y1 - box.y0}, p);
            for (size_t y = size_t(p.box.y0) * scale; y < size_t(p.box.y1 + 1) * scale; y++) {
                size_t from_y = y - size_t(p.box.y0) * scale;
                for (size_t x = size_t(p.box.x0) * scale; x < size_t(p.box.x1 + 1) * scale; x++) {
                    float from_x = (float(x - size_t(p.box.x0) * scale) + 0.5f) * p.wide - 0.5f;
                    int x0 = std::clamp(int(std::floor(from_x)), 0, own.size - 1), x1 = std::min(x0 + 1, own.size - 1);
                    float t = std::clamp(from_x - float(x0), 0.0f, 1.0f);
                    const auto& l = own.px[from_y * size_t(own.size) + size_t(x0)];
                    const auto& r = own.px[from_y * size_t(own.size) + size_t(x1)];
                    std::array<float, 4> mixed;
                    for (int k = 0; k < 4; k++) mixed[k] = l[k] + (r[k] - l[k]) * t;
                    picture[y * width + x] = Straight(mixed);
                }
            }
        }
        return true;
    }
    return false;
}

std::vector<uint32_t> ButtonPicture(std::string_view name, int side) {
    struct Named {
        std::string_view name;
        Art art;
        int lit;
    };
    static constexpr Named kNamed[] = {
        {"A", Art::A, 0},         {"B", Art::B, 0},          {"X", Art::X, 0},       {"Y", Art::Y, 0},
        {"LB", Art::Lb, 0},       {"RB", Art::Rb, 0},        {"LT", Art::Lt, 0},     {"RT", Art::Rt, 0},
        {"START", Art::Menu, 0},  {"BACK", Art::View, 0},    {"LS", Art::Stick, 0},  {"RS", Art::Stick, 0},
        {"D-PAD", Art::DPad, 15}, {"D-PAD UP DOWN", Art::DPad, 3}, {"D-PAD LEFT RIGHT", Art::DPad, 12},
        {"D-PAD UP", Art::DPad, 1}, {"D-PAD DOWN", Art::DPad, 2}, {"D-PAD LEFT", Art::DPad, 4}, {"D-PAD RIGHT", Art::DPad, 8},
    };
    const Named* found = nullptr;
    for (const Named& n : kNamed)
        if (n.name == name) found = &n;
    if (!found || side < 4) return {};
    Canvas c;
    c.scale = 4;
    c.size = side;
    c.px.assign(size_t(side) * size_t(side), {0, 0, 0, 0});
    float units = float(side) / float(c.scale);
    Draw(c, {0, 0, units, units}, Picture{{}, found->art, found->lit});
    std::vector<uint32_t> out(c.px.size());
    for (size_t i = 0; i < out.size(); i++) out[i] = Straight(c.px[i]);
    return out;
}

}  // namespace gpu::sharp
