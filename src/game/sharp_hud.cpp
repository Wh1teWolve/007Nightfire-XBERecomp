// The crosshair's lines are one texel of a 64x64 picture wide and the scope is a 256x256 quarter drawn over half the
// screen's height, so both came out soft at any resolution past the console's. Here each gets a picture of its own with
// one texel for every pixel it covers, placed on whole pixels: lines are a whole number of pixels wide, and curves and
// slopes are smooth over a single pixel. The shapes and their sizes are the game's. Where the crosshair becomes an icon
// (a door, a friend, the camera) that icon's picture is enlarged with its edges kept.
#include "game/sharp_hud.h"
#include "game/radar_arrows.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <numbers>
#include <cstdio>
#include <cstring>
#include <future>
#include <map>
#include <mutex>
#include <optional>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "app/app.h"
#include "common/aspect.h"
#include "common/crosshair.h"
#include "common/guest_call.h"
#include "common/options.h"
#include "common/save_keep.h"
#include "core/log.h"
#include "d3d/d3d8.h"
#include "game/bar_art.h"
#include "game/blood_texture.h"
#include "game/camera_frame.h"
#include "game/ammo_rounds.h"
#include "game/breath_bar.h"
#include "game/energy_bar.h"
#include "game/flight_view.h"
#include "game/level_start.h"
#include "game/hud_marks.h"
#include "game/name_colours.h"
#include "game/scope_light.h"
#include "game/scope_pictures.h"
#include "game/scope_recoil.h"
#include "game/silo_panel.h"
#include "game/space_suit.h"
#include "gpu/fsr.h"
#include "gpu/texture.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using game::Picture;
using kernel::G;
using kernel::R32;

constexpr uint32_t kDeviceSetTexture = 0x103EB0;  // D3DDevice_SetTexture (stage, texture)
constexpr uint32_t kSprite = 0xE6790;   // cdecl (x, y, w, h, u, v, uw, vh, colour)
constexpr uint32_t kBlend = 0xE5060;    // cdecl (mode): 0 over what is there, 1 added to it; each flush sets its own
constexpr uint32_t kFlush = 0xE6030, kBlendNow = 0x2C6F90;  // draws the queue; how it blends
constexpr uint32_t kTextureSet = 0x2C6F84;  // the number of the texture last set
constexpr uint32_t kTextures = 0x2CC400;    // by number, 0x24 each: its D3DTexture
constexpr uint32_t kTextureSize = 0x24;
constexpr uint32_t kNone = 0xFFFFFFFF;
constexpr float kFrameWidth = 640;
constexpr float kFrameHeight = 480;

// 2D item
constexpr uint32_t kItemTextureW = 0x28;  // ushort
constexpr uint32_t kItemTextureH = 0x2A;
constexpr uint32_t kItemU = 0x30;  // shorts, texels
constexpr uint32_t kItemV = 0x32;
constexpr uint32_t kItemUw = 0x34;
constexpr uint32_t kItemVh = 0x36;

std::mutex g_lock;
std::unordered_map<uint32_t, game::Sharp> g_items;
std::unordered_map<uint32_t, game::BarLevels> g_bars;  // by item
std::array<uint32_t, 4> g_crosshairs{};  // each view's item
std::array<uint32_t, 4> g_scope_items{}, g_sights{}, g_left_sides{}, g_right_sides{};
uint32_t g_glass = 0;  // the marker's texture
uint32_t g_black = 0;  // a black one
std::map<std::pair<float, float>, uint32_t> g_surrounds;  // what goes round the scopes, by how dark and lit it is

using game::Screen;
Screen TheScreen() {
    float scale = app::RenderScale(uint32_t(kFrameHeight));
    // with FSR the scene alone is smaller
    if (game::Opt().fsr && fsr::Upscaling()) scale *= 100.0f / float(app::Get().render_percent);
    return {std::round(kFrameWidth * scale * game::WideStretch()), std::round(kFrameHeight * scale)};
}

uint8_t Byte(float v) { return uint8_t(std::lround(std::clamp(v, 0.0f, 1.0f) * 255)); }

// how much of a pixel is within a shape whose edge passes its middle at distance 0 and is in by d pixels
float In(float d) { return std::clamp(d + 0.5f, 0.0f, 1.0f); }

Picture Blank(uint32_t side) {
    Picture p;
    p.width = p.height = std::bit_ceil(std::max(side, 1u));
    p.alpha.assign(size_t(p.width) * p.height, 0);
    p.grey.assign(size_t(p.width) * p.height, 255);
    return p;
}

Picture DrawCross(const game::CrossShape& s) {
    Picture p = Blank(uint32_t(s.side));
    for (int y = 0; y < s.side; y++) {
        for (int x = 0; x < s.side; x++) p.alpha[size_t(y) * p.width + size_t(x)] = Byte(game::CrossAlpha(s, x, y));
    }
    return p;
}

// The scope's quarter, its middle at the last pixel's corner; k pixels per texel of the game's 256x256 one. It is
// taken away from the scene: white is black on the screen.
Picture DrawScope(uint32_t side) {
    Picture p = Blank(side);
    float k = float(side) / 256;
    // The dark past the glass: the game's goes from 207 texels off the middle to 240. Here it begins and ends where the
    // covert sniper rifle's does (scope_pictures.cpp, 0.885 of the quarter and 0.05 more), which showed more of the
    // scene than this one: its fall into the dark the game's, made steeper.
    static constexpr uint8_t kRim[] = {0,   0,   1,   2,   5,   8,   13,  19,  27,  38,  51,  65,
                                       81,  99,  118, 137, 155, 173, 189, 203, 215, 225, 234, 240,
                                       245, 248, 250, 252, 253, 254, 254, 254, 255, 255};
    constexpr float kRimStart = 0.885f * 256, kRimSteeper = (240 - 207.5f) / (0.05f * 256);
    constexpr int kRimSteps = int(std::size(kRim)) - 1;
    auto whole = [](float v) { return std::max(1.0f, std::round(v)); };
    float line = whole(0.6f * k);  // half a line's width: the other quarters have the other halves
    float fine = 0.3f * k, fine_to = 80 * k;  // and round the middle, where one aims
    float bar = whole(9.6f * k);   // and a bar's
    float point = 151 * k, slope = (158.4f - 9.6f) * k;
    float tick0 = std::round(89.5f * k - whole(k) / 2), tick1 = tick0 + whole(k), tick = whole(16 * k);
    for (uint32_t y = 0; y < side; y++) {
        for (uint32_t x = 0; x < side; x++) {
            float dx = float(side - x) - 0.5f, dy = float(side - y) - 0.5f;
            float r = std::hypot(dx, dy);
            float at = (r / k - kRimStart) * kRimSteeper;
            float v = 0;
            if (at > 0) {
                int i = std::min(int(at), kRimSteps);
                int next = std::min(i + 1, kRimSteps);
                v = std::lerp(float(kRim[i]), float(kRim[next]), std::min(at - float(i), 1.0f)) / 255;
            }
            v = std::max(v, In(1.06f * k - std::fabs(r - 124 * k)));
            float along = std::max(dx, dy), across = std::min(dx, dy);
            if (across < line) v = std::max(v, along > fine_to ? 1.0f : std::min(In(fine - across), 0.9f));
            if (across < bar && along > point) v = std::max(v, In((along - slope - across) * 0.7071f));
            if (dy < tick && dx > tick0 && dx < tick1) v = 1;
            p.grey[size_t(y) * p.width + x] = Byte(v);
        }
    }
    std::fill(p.alpha.begin(), p.alpha.end(), uint8_t(255));
    return p;
}

// The mark on a grapple point: a ring open at its top, bottom and sides, a bracket at each corner and a tick at either
// side. It is added to the scene: black is clear. Lengths are in texels of the game's 64x64 picture, from its middle.
constexpr float kGrappleReach = 29;

uint32_t GrappleTick(float k) { return uint32_t(std::max(1L, std::lround(2 * k))); }  // a tick's height
// as even or odd as the ticks so that they lie on whole pixels
uint32_t GrappleSide(float k) { return 2 * uint32_t(std::ceil(kGrappleReach * k)) + (GrappleTick(k) & 1); }

Picture DrawGrapplePoint(float k) {
    constexpr float kRing = 89.0f / 255, kTick = 84.0f / 255, kBracket = 34.0f / 255;
    constexpr float kRadius = 14, kRingHalf = 1.35f, kGapX = 5, kGapY = 5.5f;
    constexpr float kTickStart = 21.2f, kTickEnd = 26.4f;
    // a bracket's long side runs at a slope between two corners, and a short one goes inwards from each
    constexpr float kLineAt = 39.15f * 0.7071f;        // from the middle to the long side
    constexpr float kCorner = 14.7f * 0.7071f;         // along it, from its middle to a corner
    constexpr float kShort = 5.1f, kLineHalf = 1.38f;
    uint32_t side = GrappleSide(k);
    Picture p = Blank(side);
    std::fill(p.grey.begin(), p.grey.end(), uint8_t(0));
    std::fill(p.alpha.begin(), p.alpha.end(), uint8_t(255));
    float middle = float(side) / 2, tick = float(GrappleTick(k)) / 2;
    for (uint32_t y = 0; y < side; y++) {
        for (uint32_t x = 0; x < side; x++) {
            float dx = std::fabs(float(x) + 0.5f - middle), dy = std::fabs(float(y) + 0.5f - middle);
            float ring = In(kRingHalf * k - std::fabs(std::hypot(dx, dy) - kRadius * k));
            ring *= In(dx - kGapX * k) * In(dy - kGapY * k);
            float out = (dx + dy) * 0.7071f - kLineAt * k, along = std::fabs(dx - dy) * 0.7071f;
            float half = kLineHalf * k;
            float line = std::min(In(half - std::fabs(out)), In(kCorner * k + half - along));
            float end = std::min(In(half - std::fabs(along - kCorner * k)), std::min(In(half - out), In(out + kShort * k)));
            float mark = dy < tick ? In(dx - kTickStart * k) * In(kTickEnd * k - dx) : 0;
            float v = std::max({ring * kRing, mark * kTick, std::max(line, end) * kBracket});
            p.grey[size_t(y) * p.width + x] = Byte(v);
        }
    }
    return p;
}

// The hand beside the bar of the grip: a shape of our own that stands as the game's small picture does, in 768ths of its
// box: a palm with round corners and five fingers, each narrower at its tip, all run into one another.
Picture DrawHand(uint32_t side) {
    struct Point {
        float x, y;
    };
    struct Finger {
        Point tip, base;
        float at_tip, at_base;  // half its width
    };
    constexpr float kBox = 768, kMelt = 34, kCorners = 40;
    constexpr Finger kFingers[] = {{{40, 250}, {207, 498}, 36, 50}, {{224, 114}, {272, 488}, 36, 46}, {{356, 84}, {364, 488}, 40, 48},
                                   {{524, 84}, {457, 488}, 40, 48}, {{728, 384}, {577, 613}, 30, 74}};
    constexpr Point kPalm[] = {{222, 488}, {462, 488}, {572, 603}, {572, 633}, {484, 728}, {297, 728}, {244, 648}};
    // from a line between two points, and how far along it the nearest is
    auto off = [](Point p, Point a, Point b, float& along) {
        float x = b.x - a.x, y = b.y - a.y;
        along = std::clamp(((p.x - a.x) * x + (p.y - a.y) * y) / (x * x + y * y), 0.0f, 1.0f);
        return std::hypot(p.x - a.x - along * x, p.y - a.y - along * y);
    };
    Picture p = Blank(side);
    for (uint32_t y = 0; y < side; y++) {
        for (uint32_t x = 0; x < side; x++) {
            const Point at{(float(x) + 0.5f) * kBox / float(side), (float(y) + 0.5f) * kBox / float(side)};
            float out = kBox, along = 0;
            bool within = true;
            for (size_t i = 0; i < std::size(kPalm); i++) {
                const Point a = kPalm[i], b = kPalm[(i + 1) % std::size(kPalm)];
                out = std::min(out, off(at, a, b, along));
                within &= (at.x - a.x) * (b.y - a.y) <= (at.y - a.y) * (b.x - a.x);
            }
            out = (within ? -out : out) - kCorners;
            for (const Finger& f : kFingers) {
                const float away = off(at, f.tip, f.base, along);
                const float finger = away - std::lerp(f.at_tip, f.at_base, along);
                const float mix = std::clamp(0.5f + 0.5f * (out - finger) / kMelt, 0.0f, 1.0f);
                out = std::lerp(out, finger, mix) - kMelt * mix * (1 - mix);
            }
            p.alpha[size_t(y) * p.width + x] = Byte(In(-out * float(side) / kBox));
        }
    }
    return p;
}

// The modern radars, see-through discs with a beam a quarter wide ahead: the first has a thin rim with ticks and two circles;
// the second has four arcs for a rim, the one ahead brighter, over a dial of ticks, a circle and a cross. The picture has four
// parts: the disc, to its right the lines, below it the mark of the player, which points ahead, and right of that the rim's
// ticks, which turn with the camera. Others are drawn up to 0.45 of the side off the middle.
Picture DrawRadar(uint32_t side, bool arcs) {
    constexpr float kReach = 0.49f;  // the rim's outer side, in sides; the rest in that
    constexpr float kCircles[] = {0.33f, 0.66f};
    constexpr int kTicks = 48, kLongTicks = 8;
    constexpr float kTick = 0.045f, kLongTick = 0.10f;
    constexpr float kBeamIn = 0.12f, kBeamOut = 0.97f;
    constexpr float kTwoPi = 6.2831853f;
    constexpr float kBeamHalf = kTwoPi / 8;  // to either side of straight ahead
    constexpr int kArcs = 4, kDialTicks = 36;
    constexpr float kArcGap = 0.26f, kDial = 0.91f, kDialTick = 0.05f, kDialCircle = 0.45f;
    constexpr float kCrossIn = 0.20f, kCrossOut = 0.84f;
    // how much of each shows
    constexpr float kDisc = 0.38f, kRim = 0.95f, kCircle = 0.38f, kTickMark = 0.45f, kLongMark = 0.9f, kBeam = 0.3f;
    constexpr float kArc = 0.75f, kDialMark = 0.55f, kThin = 0.3f, kCross = 0.24f;
    Picture p = Blank(side * 2);
    float middle = float(side) / 2, reach = float(side) * kReach;
    float line = std::max(1.0f, float(side) / 110);
    float tall = float(side) * 0.05f, half = float(side) * 0.04f;  // the mark's, from the middle
    for (uint32_t y = 0; y < side; y++) {
        for (uint32_t x = 0; x < side; x++) {
            float dx = float(x) + 0.5f - middle, dy = float(y) + 0.5f - middle;
            float r = std::hypot(dx, dy), angle = std::atan2(dx, -dy);
            float lines = 0, marks_shown = 0;
            auto circle = [&](float at, float shows) {
                lines = std::max(lines, shows * In(line / 2 - std::fabs(r - at)));
            };
            // off the nearest of a circle's even marks, the first at the top, along the circle there
            auto off = [&](int marks) {
                float step = kTwoPi / float(marks);
                return std::fabs(angle - std::round(angle / step) * step) * r;
            };
            auto ticks = [&](float& to, int marks, float in, float out, float shows) {
                float tick = std::min({In(line / 2 - off(marks)), In(out * reach - r), In(r - in * reach)});
                to = std::max(to, shows * tick);
            };
            if (arcs) {
                float within = In(kTwoPi / (2 * kArcs) * r - off(kArcs) - kArcGap / 2 * reach);
                bool ahead = std::fabs(angle) < kTwoPi / (2 * kArcs);
                circle(reach - line / 2, (ahead ? kRim : kArc) * within);
                ticks(marks_shown, kDialTicks, kDial - kDialTick, kDial, kDialMark);
                circle(kDialCircle * reach, kThin);
                ticks(lines, 4, kCrossIn, kCrossOut, kCross);
            } else {
                circle(reach - line / 2, kRim);
                for (float at : kCircles) circle(at * reach, kCircle);
                ticks(marks_shown, kTicks, 1 - kTick, 1, kTickMark);
                ticks(marks_shown, kLongTicks, 1 - kLongTick, 1, kLongMark);
            }
            // brighter away from the player
            float beam = std::min(In((kBeamHalf - std::fabs(angle)) * r), In(kBeamOut * reach - r));
            if (r > kBeamIn * reach) lines = std::max(lines, kBeam * r / (kBeamOut * reach) * beam);
            // an arrowhead notched at its back
            float side_edge = (dy + tall) * half / (2 * tall) - std::fabs(dx);
            float back = tall - dy - (half - std::fabs(dx)) * 0.6f;
            uint8_t* top = p.alpha.data() + size_t(y) * p.width + x;
            top[0] = Byte(kDisc * In(reach - r));
            top[side] = Byte(lines);
            top[size_t(side) * p.width] = Byte(std::min(In(side_edge), In(back)));
            top[size_t(side) * p.width + side] = Byte(marks_shown);
        }
    }
    return p;
}

// how much of the pixel at x, y (its middle at +0.5) a chevron pointing up covers, its middle at 0, 0, in a dot of
// radius r: by samples, as its sides are slanted
float ChevronCover(float x, float y, float r) {
    constexpr int kSamples = 8;
    // its outline, as designed: two arms meeting at the top
    const float points[][2] = {{-0.66f, 0.32f}, {0, -0.45f}, {0.66f, 0.32f}, {0.40f, 0.5f}, {0, 0.05f}, {-0.40f, 0.5f}};
    constexpr int kPoints = int(std::size(points));
    int in = 0;
    for (int i = 0; i < kSamples; i++) {
        for (int j = 0; j < kSamples; j++) {
            float px = x + (float(i) + 0.5f) / kSamples, py = y + (float(j) + 0.5f) / kSamples;
            bool inside = false;
            for (int k = 0, l = kPoints - 1; k < kPoints; l = k++) {
                float x1 = points[k][0] * r, y1 = points[k][1] * r, x2 = points[l][0] * r, y2 = points[l][1] * r;
                if ((y1 > py) != (y2 > py) && px < (x2 - x1) * (py - y1) / (y2 - y1) + x1) inside = !inside;
            }
            in += inside;
        }
    }
    return float(in) / (kSamples * kSamples);
}

// someone on the modern radar: a dot, and to its right the dark behind it, which shows around it; below them the
// chevrons for one above and one below (radar_arrows.h)
Picture DrawRadarDot(uint32_t side) {
    Picture p = Blank(side * 2);
    float middle = float(side) / 2, edge = std::max(1.0f, float(side) / 8), dot = middle - edge;
    for (uint32_t y = 0; y < side; y++) {
        for (uint32_t x = 0; x < side; x++) {
            float r = std::hypot(float(x) + 0.5f - middle, float(y) + 0.5f - middle);
            p.alpha[size_t(y) * p.width + x] = Byte(In(dot - r));
            p.alpha[size_t(y) * p.width + side + x] = Byte(std::max(0.6f * In(middle - r), In(dot - r)));
            float up = ChevronCover(float(x) - middle, float(y) - middle, dot);
            float down = ChevronCover(float(x) - middle, middle - float(y) - 1, dot);
            p.alpha[size_t(side + y) * p.width + x] = Byte(up);
            p.alpha[size_t(side + y) * p.width + side + x] = Byte(down);
        }
    }
    return p;
}

// Bomb Defusal's marks: a disc with a site's letter cut out of it, or the bomb's, a disc with a ring round it; to its
// right the dark behind, which shows round it and through the letter
Picture DrawRadarMark(uint32_t side, int what) {
    Picture p = Blank(side * 2);
    const float middle = float(side) / 2, edge = std::max(1.0f, float(side) / 14), disc = middle - edge, unit = disc / 10;
    struct Line { float x1, y1, x2, y2; };
    static constexpr Line kA[] = {{-3.7f, 5, 0, -5.4f}, {0, -5.4f, 3.7f, 5}, {-2.4f, 1.7f, 2.4f, 1.7f}};
    static constexpr Line kStem[] = {{-2.8f, -5, -2.8f, 5}, {-2.8f, -5, 0.4f, -5}, {-2.8f, -0.2f, 0.7f, -0.2f}, {-2.8f, 5, 0.7f, 5}};
    auto line = [](float x, float y, const Line& l) {
        const float dx = l.x2 - l.x1, dy = l.y2 - l.y1;
        const float t = std::clamp(((x - l.x1) * dx + (y - l.y1) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
        return std::hypot(x - l.x1 - dx * t, y - l.y1 - dy * t);
    };
    auto letter = [&](float x, float y) {  // how far from its lines
        float far = 1e9f;
        if (what == 0) {
            for (const Line& l : kA) far = std::min(far, line(x, y, l));
            return far;
        }
        for (const Line& l : kStem) far = std::min(far, line(x, y, l));
        if (x >= 0.4f) far = std::min({far, std::abs(std::hypot(x - 0.4f, y + 2.6f) - 2.4f), std::abs(std::hypot(x - 0.7f, y - 2.4f) - 2.6f)});
        return far;
    };
    for (uint32_t y = 0; y < side; y++) {
        for (uint32_t x = 0; x < side; x++) {
            const float dx = float(x) + 0.5f - middle, dy = float(y) + 0.5f - middle, r = std::hypot(dx, dy);
            const float whole = In(disc - r);
            const float cut = what < 2 ? In(1.25f * unit - letter(dx / unit, dy / unit) * unit) : In(1.4f * unit - std::abs(r - 6.6f * unit));
            p.alpha[size_t(y) * p.width + x] = Byte(whole * (1 - cut));
            p.alpha[size_t(y) * p.width + side + x] = Byte(std::max(0.7f * In(middle - r), whole));
        }
    }
    return p;
}

// The modern health bar, the armour's over the health's, each in four pieces. Lengths are pixels, all from the left and
// the top.
struct BarShape {
    int w, h;       // of the whole
    int edge;       // round the pieces, soft and dark
    int piece, gap;
    int armour_h, health_y, health_h;
    float corner;
};

BarShape ShapeBar(float k) {  // pixels per unit of the 640x480 frame
    constexpr int kPieces = 4;
    auto px = [k](float units) { return std::max(1, int(std::lround(units * k))); };
    BarShape s{};
    s.edge = px(0.6f), s.corner = 0.6f * k;
    s.gap = px(1.6f);
    s.piece = std::max(1, (px(float(game::kBarArtWidth)) - 2 * s.edge - (kPieces - 1) * s.gap) / kPieces);
    s.w = 2 * s.edge + kPieces * s.piece + (kPieces - 1) * s.gap;
    s.armour_h = px(4.2f);
    s.health_y = s.edge + s.armour_h + s.gap, s.health_h = px(7.2f);
    s.h = s.health_y + s.health_h + s.edge;
    return s;
}

// how far in a box with round corners a pixel's middle is
float InBox(float x, float y, float x0, float y0, float x1, float y1, float round) {
    float dx = std::fabs(x - (x0 + x1) / 2) - (x1 - x0) / 2 + round;
    float dy = std::fabs(y - (y0 + y1) / 2) - (y1 - y0) / 2 + round;
    return round - std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) - std::min(std::max(dx, dy), 0.0f);
}

// two parts under each other, each with a colour of its own: the dark behind and the full pieces. Only as large as
// they are: a square round them was 1024 texels on a side at 200% render resolution.
Picture DrawBar(const BarShape& s) {
    constexpr float kDark = 0.45f, kSoft = 0.16f, kFull = 0.95f;
    Picture p;
    p.width = std::bit_ceil(uint32_t(std::max(s.w, 1)));
    p.height = std::bit_ceil(uint32_t(std::max(2 * s.h, 1)));
    p.alpha.assign(size_t(p.width) * p.height, 0);
    p.grey.assign(size_t(p.width) * p.height, 255);
    int step = s.piece + s.gap;
    for (int y = 0; y < s.h; y++) {
        // the gap between the bars is halved between them
        bool in_health = 2 * y >= s.edge + s.armour_h + s.health_y;
        int top = in_health ? s.health_y : s.edge, tall = in_health ? s.health_h : s.armour_h;
        for (int x = 0; x < s.w; x++) {
            int left = s.edge + std::clamp((2 * (x - s.edge) + s.gap) / (2 * step), 0, 3) * step;
            float in = InBox(float(x) + 0.5f, float(y) + 0.5f, float(left), float(top), float(left + s.piece),
                             float(top + tall), s.corner);
            uint8_t* at = p.alpha.data() + size_t(y) * p.width + x;
            at[0] = Byte(std::max(kDark * In(in), kSoft * In(in + float(s.edge))));
            at[size_t(s.h) * p.width] = Byte(kFull * In(in));
        }
    }
    return p;
}

// the game's picture of the texture set, as alpha; empty when it is in another form
Picture GamePicture() {
    constexpr uint32_t kA8R8G8B8 = 0x06;  // swizzled
    uint32_t number = R32(kTextureSet);
    uint32_t texture = number == kNone ? 0 : R32(kTextures + number * kTextureSize);
    Picture p;
    if (!texture) return p;
    uint32_t format = R32(texture + 12);
    if ((format >> 8 & 0xFF) != kA8R8G8B8) return p;
    p.width = 1u << (format >> 20 & 0xF);
    p.height = 1u << (format >> 24 & 0xF);
    uint32_t at = mem::VirtualFromPhysical(R32(texture + 4));
    p.alpha.resize(size_t(p.width) * p.height);
    for (uint32_t y = 0; y < p.height; y++) {
        for (uint32_t x = 0; x < p.width; x++) {
            p.alpha[size_t(y) * p.width + x] = G<uint8_t>(at + game::Swizzled(x, y, p.width, p.height) * 4 + 3);
        }
    }
    return p;
}

struct Part {
    int x, y, w, h;  // texels
};

// Part of a picture enlarged to w x h: between texels the alpha changes over one pixel, halfway, and where the texels
// around are alike it stays as it is.
// The sign that the crosshair is on someone not to shoot, a ring with a slash, is a picture of 14 by 13 texels from
// (31, 1) of the game's: drawn here in its own pixels instead of enlarged.
constexpr float kForbiddenX = 38, kForbiddenY = 7.5f;  // its middle, in texels of the game's picture
constexpr float kForbiddenRadius = 5.5f, kForbiddenHalf = 1;  // the ring's and the slash's middle and half width
bool ForbiddenPart(const Part& part) {
    return part.x >= 28 && part.x <= 32 && part.y <= 1 && part.x + part.w >= 45 && part.y + part.h >= 14 &&
           part.w <= 18 && part.h <= 17;
}

Picture DrawForbidden(const Part& part, uint32_t w, uint32_t h, float scale) {
    Picture out = Blank(std::max(w, h));
    float mx = (kForbiddenX - float(part.x)) * scale, my = (kForbiddenY - float(part.y)) * scale;
    float radius = kForbiddenRadius * scale, half = std::max(kForbiddenHalf * scale, 0.75f);
    for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) {
            float dx = float(x) + 0.5f - mx, dy = float(y) + 0.5f - my, r = std::hypot(dx, dy);
            float ring = In(half - std::fabs(r - radius));
            float slash = In(half - std::fabs(dx + dy) / std::numbers::sqrt2_v<float>) * In(radius - r);  // lower left to upper right
            out.alpha[size_t(y) * out.width + x] = Byte(std::max(ring, slash));
        }
    }
    return out;
}

Picture Enlarge(const Picture& from, const Part& part, uint32_t w, uint32_t h) {
    Picture out = Blank(std::max(w, h));
    auto texel = [&](int x, int y) {
        x = std::clamp(x, 0, part.w - 1) + part.x, y = std::clamp(y, 0, part.h - 1) + part.y;
        return float(from.alpha[size_t(y) * from.width + size_t(x)]) / 255;
    };
    float step = float(part.w) / float(w);
    for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) {
            float u = (float(x) + 0.5f) * float(part.w) / float(w) - 0.5f;
            float v = (float(y) + 0.5f) * float(part.h) / float(h) - 0.5f;
            int x0 = int(std::floor(u)), y0 = int(std::floor(v));
            float fx = u - float(x0), fy = v - float(y0);
            // Catmull-Rom across the sixteen texels around
            auto weights = [](float t, float* o) {
                o[0] = t * (-0.5f + t * (1 - 0.5f * t));
                o[1] = 1 + t * t * (-2.5f + 1.5f * t);
                o[2] = t * (0.5f + t * (2 - 1.5f * t));
                o[3] = t * t * (-0.5f + 0.5f * t);
            };
            float wx[4], wy[4];
            weights(fx, wx), weights(fy, wy);
            float sum = 0, low = 1, high = 0;
            for (int j = 0; j < 4; j++) {
                for (int i = 0; i < 4; i++) {
                    float t = texel(x0 + i - 1, y0 + j - 1);
                    sum += t * wx[i] * wy[j];
                    if ((i == 1 || i == 2) && (j == 1 || j == 2)) low = std::min(low, t), high = std::max(high, t);
                }
            }
            float range = high - low;
            float a = std::clamp(sum, low, high);
            if (range > 0.02f) a = low + range * std::clamp(((a - low) / range - 0.5f) / step + 0.5f, 0.0f, 1.0f);
            out.alpha[size_t(y) * out.width + x] = Byte(a);
        }
    }
    return out;
}

// A picture w x h with its stroke to its right, one pixel larger on every side: the stroke has what the picture leaves
// of each pixel, so the two cover the pixel between them. Corners are filled where the picture's are square.
Picture WithStroke(const Picture& from, uint32_t w, uint32_t h, bool square) {
    if (!from.width) return {};
    Picture out = Blank(std::max(2 * w + 4, h + 2));
    auto at = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= int(w) || y >= int(h)) return 0.0f;
        return float(from.alpha[size_t(y) * from.width + size_t(x)]) / 255;
    };
    for (int y = -1; y <= int(h); y++) {
        for (int x = -1; x <= int(w); x++) {
            float own = at(x, y);
            float stroke = game::StrokeAlpha(at, x, y, square);
            out.alpha[size_t(y + 1) * out.width + w + 2 + size_t(x + 1)] = Byte(stroke);
            if (x >= 0 && y >= 0 && x < int(w) && y < int(h)) out.alpha[size_t(y) * out.width + size_t(x)] = Byte(own);
        }
    }
    return out;
}

// textures made, by what they show; a size's oldest is drawn over once there are many of it
struct Made {
    uint32_t texture = 0;
    uint32_t side = 0;  // of the texture: across, and down where high is 0 (square)
    uint64_t used = 0;
    uint32_t high = 0;
    uint32_t Down() const { return high ? high : side; }
};
using Key = std::tuple<int, int, int, int, bool>;
std::map<Key, Made> g_made;
std::vector<Made> g_all_made;  // the host's own, which stay whatever state is put back
uint64_t g_uses = 0;

template <class Draw>
Made* Find(const Key& key, Draw draw) {
    constexpr int kOfOneSize = 24;
    constexpr auto kRetry = std::chrono::seconds(1);  // after no room for a texture
    // by picture: one that found no room is tried again a moment later, and the others are drawn meanwhile (a failure
    // used to hold every one back, the health bar among them)
    static std::map<Key, std::chrono::steady_clock::time_point> failed_at;
    auto it = g_made.find(key);
    if (it == g_made.end()) {
        auto failed = failed_at.find(key);
        if (failed != failed_at.end() && std::chrono::steady_clock::now() - failed->second < kRetry) return nullptr;
        Picture picture = draw();
        if (!picture.width) return nullptr;
        Made made{0, picture.width, 0, picture.height == picture.width ? 0 : picture.height};
        auto oldest = g_made.end();
        int alike = 0;
        for (auto i = g_made.begin(); i != g_made.end(); ++i) {
            if (i->second.side != made.side || i->second.Down() != made.Down() || !i->second.texture) continue;
            alike++;
            if (oldest == g_made.end() || i->second.used < oldest->second.used) oldest = i;
        }
        if (alike >= kOfOneSize) {
            made.texture = oldest->second.texture;
            g_made.erase(oldest);
            game::FillGreyTexture(made.texture, std::move(picture));
        } else {
            // one made since a save that was then loaded shows nothing any more
            auto spare = std::ranges::find_if(g_all_made, [&](const Made& m) {
                return m.side == made.side && m.Down() == made.Down() &&
                       std::ranges::none_of(g_made, [&](const auto& used) { return used.second.texture == m.texture; });
            });
            if (spare != g_all_made.end()) {
                made.texture = spare->texture;
                game::FillGreyTexture(made.texture, std::move(picture));
            } else {
                made.texture = game::MakeGreyTexture(std::move(picture));
                if (made.texture) g_all_made.push_back(made);
            }
        }
        // no room: none kept, so it is tried again a moment later rather than never
        if (!made.texture) {
            failed_at[key] = std::chrono::steady_clock::now();
            return nullptr;
        }
        failed_at.erase(key);
        it = g_made.emplace(key, made).first;
    }
    it->second.used = ++g_uses;
    return it->second.texture ? &it->second : nullptr;
}

// the scope's picture being made, or made
struct ScopeToCome {
    uint32_t side = 0;
    game::ScopeStyle style{};
    std::shared_future<uint32_t> texture;
};
std::vector<ScopeToCome> g_scopes;  // by size: two players' are half as high
save::Keep g_keep{g_items, g_bars, g_crosshairs, g_scope_items, g_sights, g_left_sides, g_right_sides, g_made, g_uses};

void FreeScope(const ScopeToCome& s) {
    uint32_t texture = s.texture.get();
    if (!texture) return;
    gpu::MarkDirty(texture);  // a picture made later in the same place is sent to the GPU again
    mem::FreeSystem(mem::VirtualFromPhysical(R32(texture + 4)));
    mem::FreeSystem(texture);
}

// A load gives back the pictures there were at the save, which a level's start since may have let go. Those made since
// stay too, or each load would make them again beside the ones before; but not a second one of the same scope.
const bool g_keep_scopes = [] {
    using Scopes = std::vector<ScopeToCome>;
    save::Register([]() -> save::Copy { return std::make_shared<Scopes>(g_scopes); },
                   [](const void* kept) {
                       Scopes since = std::exchange(g_scopes, *static_cast<const Scopes*>(kept));
                       for (const ScopeToCome& s : since) {
                           auto same = std::ranges::find_if(g_scopes, [&](const ScopeToCome& o) { return o.side == s.side && o.style == s.style; });
                           if (same == g_scopes.end()) g_scopes.push_back(s);
                           else if (same->texture.get() != s.texture.get()) FreeScope(s);
                       }
                   });
    return true;
}();

const std::shared_future<uint32_t>& ScopeTexture(uint32_t side, game::ScopeStyle style) {
    for (const ScopeToCome& s : g_scopes) {
        if (s.side == side && s.style == style) return s.texture;
    }
    auto make = [side, style] {
        bool own = style != game::ScopeStyle::Sniper;
        uint32_t texture = game::KeepOutOfSaves(game::MakeGreyTexture(own ? game::DrawStyledScope(style, side) : DrawScope(side)));
        // the game's own scope is drawn then, soft and without the glass
        if (!texture) LOGE("scope: no room for the picture of scope %d at %u pixels", int(style), side);
        else LOGR("scope: the picture of scope %d made at %u pixels", int(style), side);
        return texture;
    };
    g_scopes.push_back({side, style, std::async(std::launch::async, make).share()});
    return g_scopes.back().texture;
}

// the scope's picture once made, else 0 while it is being made: drawing never waits for it, the game's own scope is
// drawn till then
uint32_t ScopeIfMade(uint32_t side, game::ScopeStyle style) {
    const std::shared_future<uint32_t>& texture = ScopeTexture(side, style);
    return texture.wait_for(std::chrono::seconds(0)) == std::future_status::ready ? texture.get() : 0;
}

// of a quarter that high on the frame
uint32_t ScopeSide(float height, const Screen& screen) {
    return uint32_t(std::lround(height * screen.h / kFrameHeight));
}

// pixels of the screen showing texels of a texture, one each, from its corner; a mirrored side runs back to it
struct Pixels {
    float x, y;
    float w, h;
    bool mirror_x = false, mirror_y = false;
    float from = 0;  // the texel its left side starts at
    float from_y = 0;
};

// less what is above top: a shot lifts the scope, and in split screen another player's view may be there
Pixels Below(Pixels p, float top) {
    float over = std::clamp(top - p.y, 0.0f, p.h);
    p.y += over, p.h -= over;
    if (!p.mirror_y) p.from_y += over;
    return p;
}

constexpr float kQueueShift = 0.03125f;  // what the sprite queue takes from positions (0xE6030)

void Queue(X86Context& ctx, const Pixels& p, const Screen& screen, float texture_side, uint32_t item,
           uint32_t colour, float texture_high = 0) {
    // the queue divides by the size of the game's texture
    float su = float(G<uint16_t>(item + kItemTextureW)) / texture_side;
    float sv = float(G<uint16_t>(item + kItemTextureH)) / (texture_high > 0 ? texture_high : texture_side);
    float across = kFrameWidth / screen.w, down = kFrameHeight / screen.h;
    float values[8] = {p.x * across + kQueueShift,
                       p.y * down + kQueueShift,
                       p.w * across,
                       p.h * down,
                       (p.from + (p.mirror_x ? p.w : 0)) * su,
                       (p.from_y + (p.mirror_y ? p.h : 0)) * sv,
                       (p.mirror_x ? -p.w : p.w) * su,
                       (p.mirror_y ? -p.h : p.h) * sv};
    uint32_t args[9];
    for (int i = 0; i < 8; i++) args[i] = std::bit_cast<uint32_t>(values[i]);
    args[8] = colour;
    kernel::CallGuest(ctx, kSprite, args, 9);
}

// the number of the player whose scope it is, or kNobody
constexpr uint32_t kNobody = 4;
uint32_t ScopeOwner(uint32_t item) {
    std::lock_guard<std::mutex> lock(g_lock);
    for (uint32_t i = 0; i < g_scope_items.size(); i++) {
        if (g_scope_items[i] == item || g_sights[i] == item) return i;
        if (g_left_sides[i] == item || g_right_sides[i] == item) return i;
    }
    return kNobody;
}

uint32_t ScopePlayer(uint32_t item) {
    constexpr uint32_t kPlayers = 0x1F6654, kObjectType = 0xDB, kLivingPlayer = 3;
    uint32_t i = ScopeOwner(item), player = i < kNobody ? R32(kPlayers + i * 4) : 0;
    // a level that goes frees the character some frames before its pointer is cleared: the freed one has no type
    return player && G<uint8_t>(player + kObjectType) == kLivingPlayer ? player : 0;
}

// What the glass reflects, under the marks and the dark round it: four quarters of a texture the renderer knows and
// gives a shader of its own (src/d3d/glass.h). Its grey is the glass's radius in the quarter, and its alpha how far the
// view goes on over the glass's middle, in halves of that radius. top: where the view starts.
void DrawGlass(X86Context& ctx, float middle_x, float middle_y, float q, float top, const Screen& screen, uint32_t item) {
    constexpr uint32_t kSide = 32, kRadius = 212;
    if (!g_glass) {
        Picture marker = Blank(kSide);
        std::fill(marker.grey.begin(), marker.grey.end(), uint8_t(kRadius));
        for (size_t i = 0; i < marker.alpha.size(); i++) marker.alpha[i] = i % 3 ? 255 : 254;
        g_glass = game::KeepOutOfSaves(game::MakeGreyTexture(std::move(marker)));
        if (!g_glass) return;
    }
    uint32_t blend = R32(kBlendNow);
    kernel::CallGuest(ctx, kFlush, {});
    kernel::CallGuest(ctx, kBlend, {1});
    kernel::CallGuest(ctx, kDeviceSetTexture, {0, g_glass});
    uint32_t above = uint32_t(std::clamp((middle_y - top) / q * 127.5f, 1.0f, 255.0f));
    uint32_t colour = above << 24 | game::ScopeLight(ScopeOwner(item));
    for (int i = 0; i < 4; i++) {
        bool right = i & 1, low = i & 2;
        Pixels p{right ? middle_x : middle_x - q, low ? middle_y : middle_y - q, q, q, right, low};
        p = Below(p, top);
        if (p.h > 0) Queue(ctx, p, screen, q, item, colour);
    }
    kernel::CallGuest(ctx, kFlush, {});
    kernel::CallGuest(ctx, kBlend, {blend});
}

game::ScopeStyle StyleInHand(uint32_t item) {
    constexpr uint32_t kWeapon = 0xB8, kRecord = 0x52;
    uint32_t player = ScopePlayer(item), weapon = player ? R32(player + kWeapon) : 0;
    return weapon ? game::StyleOfScope(G<uint8_t>(weapon + kRecord)) : game::ScopeStyle::Sniper;
}

uint32_t BlackTexture() {
    if (!g_black) {
        Picture black = Blank(4);
        std::fill(black.alpha.begin(), black.alpha.end(), uint8_t(255));
        g_black = game::KeepOutOfSaves(game::MakeGreyTexture(std::move(black)));
    }
    return g_black;
}

// what goes round a scope's glass: black, or as dark as the AIMS-20's, which the scene shows through
uint32_t SurroundTexture(game::ScopeStyle style) {
    auto [dark, glow] = game::ScopeSurround(style);
    auto [it, fresh] = g_surrounds.try_emplace({dark, glow}, 0);
    if (fresh) {
        Picture picture = Blank(4);
        std::fill(picture.alpha.begin(), picture.alpha.end(), uint8_t(std::lround(dark * 255)));
        std::fill(picture.grey.begin(), picture.grey.end(), uint8_t(std::lround(glow * 255)));
        it->second = game::MakeGreyTexture(std::move(picture));
    }
    return it->second;
}

// one of our own, laid over the scene, with black round it to the edges of the game's; up: how far a shot has kicked it
void DrawOwnScope(X86Context& ctx, float middle_x, float middle_y, float up, uint32_t side, const Screen& screen, uint32_t item,
                  game::ScopeStyle style, uint32_t texture) {
    constexpr uint32_t kSide = 4, kOver = 0;
    uint32_t blend = R32(kBlendNow), extent = game::ScopeExtent(style, side);
    kernel::CallGuest(ctx, kFlush, {});
    kernel::CallGuest(ctx, kBlend, {kOver});
    kernel::CallGuest(ctx, kDeviceSetTexture, {0, texture});
    float q = float(side), e = float(extent), rest = q - e / 2;
    Pixels glass = Below({middle_x - e / 2, middle_y - up - e / 2, e, e}, middle_y - q);
    Queue(ctx, glass, screen, float(std::bit_ceil(extent)), item, game::ScopeColour(style));
    if (uint32_t surround = SurroundTexture(style)) {
        kernel::CallGuest(ctx, kFlush, {});
        kernel::CallGuest(ctx, kDeviceSetTexture, {0, surround});
        for (const Pixels& p : {Pixels{middle_x - q, middle_y - q, 2 * q, rest - up},
                                Pixels{middle_x - q, middle_y - up + e / 2, 2 * q, rest + up},
                                Below({middle_x - q, middle_y - up - e / 2, rest, e}, middle_y - q),
                                Below({middle_x + e / 2, middle_y - up - e / 2, rest, e}, middle_y - q)}) {
            if (p.h > 0) Queue(ctx, p, screen, float(kSide), item, game::ScopeColour(style));
        }
    }
    kernel::CallGuest(ctx, kFlush, {});
    kernel::CallGuest(ctx, kBlend, {blend});
}

// How far in the scope is zoomed, between not at all and as far as the gun goes: dots on an arc round the glass's lower
// right, lit up to where it is, with the zoom beside the last of them. Each turn of the wheel multiplies the zoom, so
// the dots do too. They are on the black outside the glass, where bright snow cannot hide them.
// x, y: the sight's middle on the frame, half: half the view's height there; radius: the arc's, in those halves;
// upright: beside a square screen, a column as far to the right
void DrawZoom(X86Context& ctx, uint32_t item, float x, float y, float half, float radius, uint32_t colour,
              bool upright = false) {
    constexpr uint32_t kControl = 0xBC, kZoom = 0x860, kMostZoom = 0x868, kPlayerViews = 0x1F661C, kIndex = 0x8DE;
    constexpr int kDots = 25;
    constexpr float kLeast = 64, kMost = 24;  // degrees below level, at no zoom and at all of it
    constexpr float kRadians = 1 / 57.29578f;
    constexpr float kAtEnd = 0.985f, kColumn = 0.4f;  // the column's reach, up and down
    uint32_t player = ScopePlayer(item), control = player ? R32(player + kControl) : 0;
    uint32_t view = control ? R32(kPlayerViews + uint32_t(G<int8_t>(control + kIndex)) * 4) : 0;
    float zoom = control ? G<float>(control + kZoom) : 0, most = control ? G<float>(control + kMostZoom) : 0;
    if (!view || !(zoom >= 1) || !(most > 1.05f)) return;
    game::hud::Painter p(ctx, item, view, colour);
    if (!p.Ready()) return;
    float share = std::clamp(std::log(zoom) / std::log(most), 0.0f, 1.0f);
    float size = p.Units(half);
    x = p.X(x), y = p.Y(y);
    auto at = [&](float part, float r) {
        if (upright) return std::pair{x + r * size, y + kColumn * (1 - 2 * part) * size};
        float a = (kLeast + (kMost - kLeast) * part) * kRadians;
        return std::pair{x + std::cos(a) * r * size, y + std::sin(a) * r * size};
    };
    p.UseMarks();
    for (int i = 0; i < kDots; i++) {
        float part = float(i) / (kDots - 1);
        auto [dot_x, dot_y] = at(part, radius);
        p.Draw(i % 6 ? game::hud::kPoint : game::hud::kLamp, dot_x, dot_y, part <= share + 0.001f ? 1.0f : 0.3f);
    }
    auto [mark_x, mark_y] = at(share, radius);
    p.Draw(game::hud::kRing, mark_x, mark_y);
    // the zoom beside the mark, outward; but the black beside the scope's square (DrawScopeSide) covers what passes its
    // edge, which cut "1.6X" down to "1": then it goes on the inner side. At the end MAX goes under it, so that the
    // number stays where it was
    char text[16];
    std::snprintf(text, sizeof text, "%.1fX", double(zoom));
    constexpr float kGap = 0.045f;
    float step = p.Small() * 0.95f, wide = float(std::strlen(text)) * step - step * 0.3f;
    auto [text_x, text_y] = at(share, radius + kGap);
    int side = -1;
    if (text_x + wide > x + size) std::tie(text_x, text_y) = at(share, radius - kGap), side = 1;
    float top = text_y - p.Small() / 2;
    p.Text(text, text_x, top, side);
    if (share > kAtEnd) p.Text("MAX", text_x, top + p.Small() * 1.3f, side);
}

// Where the grenade comes down to at each distance, as the launcher is held now: the farther, the lower. x, y and half
// as DrawZoom's.
void DrawGrenadeFall(X86Context& ctx, uint32_t item, float x, float y, float half) {
    constexpr uint32_t kControl = 0xBC, kZoom = 0x860, kPlayerViews = 0x1F661C, kIndex = 0x8DE;
    constexpr uint32_t kViewAngle = 0x104, kViewMatrix = 0x144;  // radians; the world's axes to the view's
    constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C, kLauncher = 0x2A, kSpeed = 0x20;  // meters a step
    constexpr uint32_t kGravity = 0x1F664C;
    constexpr float kSteps = 60;  // a second
    constexpr int kMeters[] = {5, 10, 15, 20, 25, 30, 40, 50, 60, 80};
    constexpr float kFirst = 0.15f, kLast = 0.8f, kApart = 0.055f;
    constexpr uint32_t kDark = 0, kLit = 0x7F4F0A;
    uint32_t player = ScopePlayer(item), control = player ? R32(player + kControl) : 0;
    uint32_t view = control ? R32(kPlayerViews + uint32_t(G<int8_t>(control + kIndex)) * 4) : 0;
    float speed = G<float>(kRecords + kLauncher * kRecordSize + kSpeed) * kSteps, fall = -G<float>(kGravity);
    if (!view || !(speed > 1) || !(fall > 0)) return;
    game::hud::Painter p(ctx, item, view, kLit);
    if (!p.Ready()) return;
    p.UseMarks();
    float size = p.Units(half), slope = std::tan(G<float>(view + kViewAngle) / 2 / std::max(G<float>(control + kZoom), 1.0f));
    float up = std::clamp(G<float>(view + kViewMatrix + 16 + 8), -1.0f, 1.0f), level = std::sqrt(1 - up * up);
    x = p.X(x), y = p.Y(y);
    float line = std::max(1.0f, std::round(p.Unit() / 540)) / p.Unit(), last = 0;
    auto mark = [&](float left, float right, float at, float high) {
        p.Colour(kDark);
        p.Bar(x + left * size - line, x + right * size + line, y + at * size - line, high * size + 2 * line, 0.35f);
        p.Colour(kLit);
        p.Bar(x + left * size, x + right * size, y + at * size, high * size, 1);
    };
    for (int meters : kMeters) {
        // along the aim, and down from it
        float time = float(meters) / speed, drop = fall * time * time / 2;
        float along = float(meters) - drop * up, off = drop * level;
        float at = along > 0 ? off / along / slope : kLast + 1;
        if (at > kLast) break;
        if (at < std::max(kFirst, last + kApart)) continue;
        float wide = std::max(0.02f, 0.085f - 0.0012f * float(meters));
        mark(-wide, wide, at, line / size);
        char text[8];
        std::snprintf(text, sizeof text, last == 0 ? "%dM" : "%d", meters);
        p.Text(text, x + (wide + 0.025f) * size, y + at * size - p.Small() / 2, -1);
        last = at;
    }
    if (last > 0) mark(-line / size / 2, line / size / 2, kFirst - 0.03f, last - kFirst + 0.03f);
}

void DrawScopeZoom(X86Context& ctx, const game::SharpSprite& s, game::ScopeStyle style) {
    bool lit = style == game::ScopeStyle::Grenade || style == game::ScopeStyle::Crossbow;
    uint32_t colour = lit ? 0x7F5A1C : 0x7F7F7F;
    bool screen = style == game::ScopeStyle::Rocket || style == game::ScopeStyle::Sentinel;
    if (screen) colour = style == game::ScopeStyle::Rocket ? 0x2C7F39 : 0x7F2A28;
    float middle = s.y + s.h * (1 - game::ScopeKick(ScopeOwner(s.item)));
    DrawZoom(ctx, s.item, s.x + s.w, middle, s.h, game::ScopeZoomRadius(style), colour, screen);
    if (style == game::ScopeStyle::Grenade) DrawGrenadeFall(ctx, s.item, s.x + s.w, middle, s.h);
}

// The AIMS-20's: the console lays red over the whole view, with a small sight in the middle. The red stays, and tints
// what the glass reflects too; the sight is our own scope, with the scene
// showing darkly through what is round it, to the sides of the view.
bool DrawAimsScope(X86Context& ctx, const game::SharpSprite& s) {
    using game::Bits;
    constexpr game::ScopeStyle kStyle = game::ScopeStyle::Aims;
    Screen screen = TheScreen();
    float half = s.h / 2, x = s.x + s.w / 2, y = s.y + half;
    uint32_t side = ScopeSide(half, screen), texture = side < 64 ? 0 : ScopeIfMade(side, kStyle);
    float middle_x = std::round(x * screen.w / kFrameWidth), middle_y = std::round(y * screen.h / kFrameHeight);
    float kick = game::ScopeKick(ScopeOwner(s.item)), up = std::round(kick * float(side));
    uint32_t blend = R32(kBlendNow);
    if (texture && game::Opt().scope_glass) {
        float glass = std::round(float(side) * game::ScopeGlassSize(kStyle));
        DrawGlass(ctx, middle_x, middle_y - up, glass, middle_y - float(side), screen, s.item);
        kernel::CallGuest(ctx, kDeviceSetTexture, {0, BlackTexture()});
    }
    uint32_t one = Bits(1.0f);
    // it takes away all green and blue, which leaves little of a night: with ours some of them stays, full being at half
    constexpr uint32_t kTaken = 0xFF005560;
    uint32_t taken = texture ? kTaken : s.colour;
    kernel::CallGuest(ctx, kSprite, {Bits(s.x), Bits(s.y), Bits(s.w), Bits(s.h), 0, 0, one, one, taken});
    if (!texture) return true;
    DrawOwnScope(ctx, middle_x, middle_y, up, side, screen, s.item, kStyle, texture);
    float from = s.x * screen.w / kFrameWidth, to = (s.x + s.w) * screen.w / kFrameWidth, q = float(side);
    kernel::CallGuest(ctx, kBlend, {0});
    kernel::CallGuest(ctx, kDeviceSetTexture, {0, SurroundTexture(kStyle)});
    for (const Pixels& p : {Pixels{from, middle_y - q, middle_x - q - from, 2 * q},
                            Pixels{middle_x + q, middle_y - q, to - middle_x - q, 2 * q}}) {
        if (p.w > 0) Queue(ctx, p, screen, 4, s.item, game::ScopeColour(kStyle));
    }
    kernel::CallGuest(ctx, kFlush, {});
    kernel::CallGuest(ctx, kBlend, {blend});
    DrawZoom(ctx, s.item, x, y - kick * half, half, game::ScopeZoomRadius(kStyle), 0x7F4A40);
    return true;
}

// the 2D layer draws a mirrored item in quarters, the top left one first: all four go here
bool DrawScopeSprite(X86Context& ctx, const game::SharpSprite& s) {
    Screen screen = TheScreen();
    uint32_t side = ScopeSide(s.h, screen);
    if (side < 64) return false;
    game::ScopeStyle style = StyleInHand(s.item);
    uint32_t texture = ScopeIfMade(side, style);
    if (!texture) return false;
    float middle_x = std::round((s.x + s.w) * screen.w / kFrameWidth);
    float middle_y = std::round((s.y + s.h) * screen.h / kFrameHeight);
    float q = float(side);
    float up = std::round(q * game::ScopeKick(ScopeOwner(s.item)));
    float glass = std::round(q * game::ScopeGlassSize(style));
    if (game::Opt().scope_glass && glass > 0) DrawGlass(ctx, middle_x, middle_y - up, glass, middle_y - q, screen, s.item);
    if (style != game::ScopeStyle::Sniper) {
        DrawOwnScope(ctx, middle_x, middle_y, up, side, screen, s.item, style, texture);
        DrawScopeZoom(ctx, s, style);
        return true;
    }
    kernel::CallGuest(ctx, kDeviceSetTexture, {0, texture});
    for (int i = 0; i < 4; i++) {
        bool right = i & 1, low = i & 2;
        Pixels p{right ? middle_x : middle_x - q, low ? middle_y - up : middle_y - q, q, low ? q : q - up, right, low};
        if (!low) p.from_y = up;
        Queue(ctx, p, screen, float(std::bit_ceil(side)), s.item, s.colour);
        // what the kick leaves open below: the texture's outermost row, all dark
        if (low && up > 0) Queue(ctx, {p.x, middle_y + q - up, q, up, right, true, 0, -up + 1}, screen, float(std::bit_ceil(side)), s.item, s.colour);
    }
    DrawScopeZoom(ctx, s, style);
    return true;
}

// The black from a side of the view to the scope's square, where the scene shows through what is round the glass: as
// dark as that, and only up to the square, which the game's goes one of its pixels into.
bool DrawScopeSide(X86Context& ctx, const game::SharpSprite& s) {
    constexpr uint32_t kSide = 4, kOver = 0;
    Screen screen = TheScreen();
    float half = s.h / 2, q = float(ScopeSide(half, screen)), across = screen.w / kFrameWidth;
    game::ScopeStyle style = StyleInHand(s.item);
    if (q < 64 || half <= 1 || game::ScopeSurround(style).first >= 1 || !ScopeIfMade(uint32_t(q), style)) return false;
    uint32_t surround = SurroundTexture(style);
    if (!surround) return false;
    bool left;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        left = std::ranges::find(g_left_sides, s.item) != g_left_sides.end();
    }
    float from = s.x * across, to = (s.x + s.w) * across, middle_y = std::round((s.y + half) * screen.h / kFrameHeight);
    float in = q * (1 - 1 / half);  // the scope's middle from there
    if (left) to = std::round(to + in) - q;
    else from = std::round(from - in) + q;
    if (to <= from) return true;
    uint32_t blend = R32(kBlendNow);
    kernel::CallGuest(ctx, kFlush, {});
    kernel::CallGuest(ctx, kBlend, {kOver});
    kernel::CallGuest(ctx, kDeviceSetTexture, {0, surround});
    Queue(ctx, {from, middle_y - q, to - from, 2 * q}, screen, float(kSide), s.item, game::ScopeColour(style));
    kernel::CallGuest(ctx, kFlush, {});
    kernel::CallGuest(ctx, kBlend, {blend});
    return true;
}

// the game's own picture as multiplayer shows it, smooth: single player has no number for its texture
bool DrawBarSprite(X86Context& ctx, game::Sharp what, const game::SharpSprite& s) {
    using enum game::BarPart;
    uint32_t texture = game::BarTexture(what == game::Sharp::BarFrame    ? Frame
                                        : what == game::Sharp::BarHealth ? Health
                                                                         : Armour);
    if (!texture) return false;
    kernel::CallGuest(ctx, kDeviceSetTexture, {0, texture});
    // the queue divides by the size of the game's texture
    float uw = G<int16_t>(s.item + kItemUw), vh = G<int16_t>(s.item + kItemVh);
    uw *= float(G<uint16_t>(s.item + kItemTextureW)) / float(game::kBarArtWidth);
    vh *= float(G<uint16_t>(s.item + kItemTextureH)) / float(game::kBarArtHeight);
    using game::Bits;
    kernel::CallGuest(ctx, kSprite, {Bits(s.x), Bits(s.y), Bits(s.w), Bits(s.h), 0, 0, Bits(uw), Bits(vh), s.colour});
    return true;
}

bool DrawCrosshairSprite(X86Context& ctx, game::SharpSprite& s) {
    const game::Options& options = game::Opt();
    // CROSSHAIR COLOUR holds in team matches too: the team's colour is for names, the radar and the score
    if (uint32_t c; game::CrosshairColour(c)) {
        // a sprite's colour is full at half
        s.colour = 0xFF000000 | (c >> 1 & 0x7F7F7F);
    }
    float size = game::CrosshairSize();
    Screen screen = TheScreen();
    float down = screen.h / kFrameHeight;
    Part part{G<int16_t>(s.item + kItemU), G<int16_t>(s.item + kItemV), G<int16_t>(s.item + kItemUw),
              G<int16_t>(s.item + kItemVh)};
    if (part.w <= 0 || part.h <= 0) return false;
    // two players' views have their items at the size they are on a whole one
    float scale = s.h / float(part.h) * down * size;
    float middle_x = (s.x + s.w / 2) * screen.w / kFrameWidth, middle_y = (s.y + s.h / 2) * down;
    uint32_t w, h;
    Made* made;
    int steps = int(std::lround(scale * 100));
    bool stroke = options.crosshair_stroke;
    if (part.x < 14 && part.y < 14) {
        // free aim's ring and long arms at 0.7 of the game's, which looked too large, whatever the crosshair's size
        constexpr float kFreeAimRing = 0.7f;
        game::CrossShape shape = game::ShapeCross(scale, part.w > 11, options.crosshair_type, options.crosshair_width,
                                                  scale / size * kFreeAimRing);
        w = h = uint32_t(shape.side);
        int ring = shape.ring ? 1000 + int(std::lround(shape.game_scale * 100)) : 2;  // the ring's own size too
        made = Find({ring, steps, int(shape.type), int(options.crosshair_width), stroke}, [&] {
            Picture cross = DrawCross(shape);
            return stroke ? WithStroke(cross, w, h, shape.Square()) : cross;
        });
    } else if (ForbiddenPart(part)) {
        // no sign on Double Cross's civilians nor The Exchange's guests: the crosshair goes away on them
        constexpr uint32_t kLevel = 0x1F658C, kMultiplayer = 0x260018, kDoubleCross = 0x07000001, kExchangeEnd = 0x07000008;
        uint32_t level = R32(kLevel);
        if (!R32(kMultiplayer) && level >= kDoubleCross && level <= kExchangeEnd) return true;
        w = std::max(1u, uint32_t(std::lround(float(part.w) * scale)));
        h = std::max(1u, uint32_t(std::lround(float(part.h) * scale)));
        made = Find({9, steps, part.x, part.y, stroke}, [&] {
            Picture icon = DrawForbidden(part, w, h, scale);
            return stroke ? WithStroke(icon, w, h, false) : icon;
        });
    } else {
        w = std::max(1u, uint32_t(std::lround(float(part.w) * scale)));
        h = std::max(1u, uint32_t(std::lround(float(part.h) * scale)));
        made = Find({3, steps, part.x, part.y, stroke}, [&] {
            Picture from = GamePicture();
            bool within = part.x >= 0 && part.y >= 0 && uint32_t(part.x + part.w) <= from.width &&
                          uint32_t(part.y + part.h) <= from.height;
            if (!within) return Picture{};
            Picture icon = Enlarge(from, part, w, h);
            return stroke ? WithStroke(icon, w, h, false) : icon;
        });
    }
    if (!made) {
        s.x += s.w * (1 - size) / 2, s.y += s.h * (1 - size) / 2;
        s.w *= size, s.h *= size;
        return false;
    }
    kernel::CallGuest(ctx, kDeviceSetTexture, {0, made->texture});
    Pixels p{std::round(middle_x - float(w) / 2), std::round(middle_y - float(h) / 2), float(w), float(h)};
    if (stroke) {
        uint32_t colour = game::CrosshairStrokeColour();
        Pixels around{p.x - 1, p.y - 1, p.w + 2, p.h + 2, false, false, float(w + 2)};
        Queue(ctx, around, screen, float(made->side), s.item, 0xFF000000 | (colour >> 1 & 0x7F7F7F));
    }
    Queue(ctx, p, screen, float(made->side), s.item, s.colour);
    return true;
}

bool DrawGrappleSprite(X86Context& ctx, const game::SharpSprite& s) {
    float texels = G<int16_t>(s.item + kItemVh) + 1;
    if (texels < 2) return false;
    Screen screen = TheScreen();
    float scale = s.h / texels * screen.h / kFrameHeight;
    Made* made = Find({4, int(std::lround(scale * 100)), 0, 0, false}, [&] { return DrawGrapplePoint(scale); });
    if (!made) return false;
    kernel::CallGuest(ctx, kDeviceSetTexture, {0, made->texture});
    float side = float(GrappleSide(scale));
    float middle_x = (s.x + s.w / 2) * screen.w / kFrameWidth, middle_y = (s.y + s.h / 2) * screen.h / kFrameHeight;
    Pixels p{std::round(middle_x - side / 2), std::round(middle_y - side / 2), side, side};
    Queue(ctx, p, screen, float(made->side), s.item, s.colour);
    return true;
}

bool DrawHandSprite(X86Context& ctx, const game::SharpSprite& s) {
    Screen screen = TheScreen();
    const float side = std::round(s.h * screen.h / kFrameHeight);
    if (side < 4) return false;
    Made* made = Find({10, int(side), 0, 0, false}, [&] { return DrawHand(uint32_t(side)); });
    if (!made) return false;
    kernel::CallGuest(ctx, kDeviceSetTexture, {0, made->texture});
    Pixels p{std::round((s.x + s.w / 2) * screen.w / kFrameWidth - side / 2), std::round(s.y * screen.h / kFrameHeight), side, side};
    Queue(ctx, p, screen, float(made->side), s.item, s.colour);
    return true;
}

// a piece of Equinox's panel of missiles
bool DrawSiloSprite(X86Context& ctx, const game::SharpSprite& s) {
    Screen screen = TheScreen();
    game::SiloPiece piece = game::SiloPieceOf(s.item);
    float texels = game::SiloTexels(piece), scale = screen.h / kFrameHeight;
    Made* made = Find({5, int(std::lround(scale * 100)), int(piece), 0, false},
                      [&] { return game::DrawSiloPiece(piece, scale); });
    if (!made) return false;
    // the game adds its panel's light to the scene, which shows nothing before white: ours lies over it
    uint32_t blend = R32(kBlendNow);
    kernel::CallGuest(ctx, kFlush, {});
    kernel::CallGuest(ctx, kBlend, {0});
    kernel::CallGuest(ctx, kDeviceSetTexture, {0, made->texture});
    float side = std::ceil((texels + 2 * game::kSiloMargin) * scale), margin = game::kSiloMargin * scale;
    Pixels p{std::round(s.x * screen.w / kFrameWidth - margin), std::round(s.y * screen.h / kFrameHeight - margin), side,
             side};
    bool plate = piece == game::SiloPiece::Station || piece == game::SiloPiece::Door;
    Queue(ctx, p, screen, float(made->side), s.item, plate ? s.colour | 0xFF000000 : s.colour);
    kernel::CallGuest(ctx, kFlush, {});
    kernel::CallGuest(ctx, kBlend, {blend});
    return true;
}

// by game::Options::radar_colour: the modern radar's lines and the mark in the middle, full at half; and how the
// game's red one is coloured, what is red in it and what is white, full at 255
struct RadarColour {
    uint32_t lines, mark;
    uint32_t red, white;
};
constexpr RadarColour kRadarColours[] = {{0xFF781E18, 0xFF7F6A66, 0xFF0000, 0xFFFFFF},
                                         {0xFF246E30, 0xFF687F6A, 0x00D840, 0xFFFFFF},
                                         {0xFF28527C, 0xFF66767F, 0x2080FF, 0xFFFFFF},
                                         {0xFF4A4A4A, 0xFF7F7F7F, 0x505050, 0xC0C0C0},
                                         {0xFF765630, 0xFF7F6E4A, 0xF0A030, 0xFFF4D8}};

const RadarColour& TheRadarColour() {
    uint32_t colour = game::Opt().radar_colour;
    return kRadarColours[colour < std::size(kRadarColours) ? colour : 0];
}

std::unordered_map<uint32_t, float> g_radar_turns;  // by item, radians clockwise
float g_turn_cos = 1, g_turn_sin = 0;

// the one sprite being drawn, turned about its middle
void TurnVertices(uint32_t, uint32_t count, uint32_t vertices, uint32_t stride) {
    if (count != 4) return;
    auto at = [&](uint32_t i, uint32_t axis) -> float& { return G<float>(vertices + i * stride + axis * 4); };
    const float middle_x = (at(0, 0) + at(2, 0)) / 2, middle_y = (at(0, 1) + at(2, 1)) / 2;
    const float half_x = std::fabs(at(2, 0) - at(0, 0)) / 2, half_y = std::fabs(at(2, 1) - at(0, 1)) / 2;
    if (half_x <= 0 || half_y <= 0) return;
    for (uint32_t i = 0; i < 4; i++) {
        const float x = (at(i, 0) - middle_x) / half_x, y = (at(i, 1) - middle_y) / half_y;
        at(i, 0) = middle_x + half_x * (x * g_turn_cos - y * g_turn_sin);
        at(i, 1) = middle_y + half_y * (x * g_turn_sin + y * g_turn_cos);
    }
}

bool DrawRadarSprite(X86Context& ctx, const game::SharpSprite& s) {
    constexpr uint32_t kDisc = 0xFF060606;
    Screen screen = TheScreen();
    float down = screen.h / kFrameHeight;
    uint32_t side = uint32_t(std::lround(s.h * down));
    if (side < 16) return false;
    bool arcs = game::Opt().radar == 2;
    Made* made = Find({5, int(side), 0, 0, arcs}, [&] { return DrawRadar(side, arcs); });
    if (!made) return false;
    kernel::CallGuest(ctx, kDeviceSetTexture, {0, made->texture});
    float middle_x = (s.x + s.w / 2) * screen.w / kFrameWidth;
    float q = float(side);
    const RadarColour& c = TheRadarColour();
    uint32_t colours[] = {kDisc, c.lines, c.mark};
    for (int i = 0; i < 3; i++) {
        Pixels p{std::round(middle_x - q / 2), std::round(s.y * down), q, q, false, false, i & 1 ? q : 0, i & 2 ? q : 0};
        Queue(ctx, p, screen, float(made->side), s.item, colours[i]);
    }
    float turn = 0;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        if (auto it = g_radar_turns.find(s.item); it != g_radar_turns.end()) turn = it->second;
    }
    kernel::CallGuest(ctx, kFlush, {});
    kernel::CallGuest(ctx, kDeviceSetTexture, {0, made->texture});
    Queue(ctx, {std::round(middle_x - q / 2), std::round(s.y * down), q, q, false, false, q, q}, screen, float(made->side), s.item, c.lines);
    g_turn_cos = std::cos(turn), g_turn_sin = std::sin(turn);
    d3d::EditUpVertices(TurnVertices);
    kernel::CallGuest(ctx, kFlush, {});
    d3d::EditUpVertices(nullptr);
    return true;
}

// the game's red radar in another colour: a copy of its picture in the same form, so that what sharpens the game's
// pictures sharpens it too
bool DrawRadarTinted(X86Context& ctx, const game::SharpSprite& s) {
    static std::map<std::pair<uint32_t, uint32_t>, uint32_t> made;  // by the game's texture and the colour
    uint32_t number = R32(kTextureSet);
    uint32_t from = number == kNone ? 0 : R32(kTextures + number * kTextureSize);
    if (!from) return false;
    const RadarColour& c = TheRadarColour();
    auto [it, fresh] = made.try_emplace({R32(from + 4), c.red}, 0);
    if (fresh) {
        it->second = game::CopyTexture(from, [&](uint32_t texel) {
            uint32_t most = std::max({texel >> 16 & 0xFF, texel >> 8 & 0xFF, texel & 0xFF});
            uint32_t least = std::min({texel >> 16 & 0xFF, texel >> 8 & 0xFF, texel & 0xFF});
            uint32_t out = texel & 0xFF000000;
            for (int shift : {0, 8, 16}) {
                uint32_t v = ((most - least) * (c.red >> shift & 0xFF) + least * (c.white >> shift & 0xFF)) / 255;
                out |= std::min(v, 255u) << shift;
            }
            return out;
        });
    }
    if (!it->second) return false;
    kernel::CallGuest(ctx, kDeviceSetTexture, {0, it->second});
    float u = G<int16_t>(s.item + kItemU), v = G<int16_t>(s.item + kItemV);
    float uw = G<int16_t>(s.item + kItemUw), vh = G<int16_t>(s.item + kItemVh);
    using game::Bits;
    kernel::CallGuest(ctx, kSprite,
                      {Bits(s.x), Bits(s.y), Bits(s.w), Bits(s.h), Bits(u), Bits(v), Bits(uw), Bits(vh), s.colour});
    return true;
}

// the game puts the corner of its square where the other player is; the dot has its middle there
bool DrawRadarDotSprite(X86Context& ctx, const game::SharpSprite& s) {
    constexpr float kSize = 1.25f;  // of the square, its edge included
    constexpr uint32_t kEdge = 0xFF080706;
    Screen screen = TheScreen();
    float down = screen.h / kFrameHeight;
    uint32_t side = std::max(4u, uint32_t(std::lround(s.h * kSize * down)));
    Made* made = Find({6, int(side), 0, 0, false}, [&] { return DrawRadarDot(side); });
    if (!made) return false;
    kernel::CallGuest(ctx, kDeviceSetTexture, {0, made->texture});
    kernel::CallGuest(ctx, kBlend, {0});  // the game's squares are added to the radar, which would pale the dot
    float q = float(side);
    Pixels p{std::round(s.x * screen.w / kFrameWidth - q / 2), std::round(s.y * down - q / 2), q, q, false, false, q};
    Queue(ctx, p, screen, float(made->side), s.item, kEdge);
    p.from = 0;
    Queue(ctx, p, screen, float(made->side), s.item, s.colour);
    if (int height = game::RadarArrow(s.item)) {
        p.from = height > 0 ? 0 : q;
        p.from_y = q;
        Queue(ctx, p, screen, float(made->side), s.item, kEdge);
    }
    return true;
}

bool DrawRadarMarkSprite(X86Context& ctx, const game::SharpSprite& s, int what) {
    constexpr float kSize = 1.5f;  // of the game's icon
    constexpr uint32_t kEdge = 0xFF080706, kSite = 0xFFF0B838, kBomb = 0xFFFF4030;
    Screen screen = TheScreen();
    const float down = screen.h / kFrameHeight;
    const uint32_t side = std::max(9u, uint32_t(std::lround(s.h * (what == 2 ? kSize * 0.8f : kSize) * down)));
    Made* made = Find({40, int(side), what, 0, false}, [&] { return DrawRadarMark(side, what); });
    if (!made) return false;
    kernel::CallGuest(ctx, kDeviceSetTexture, {0, made->texture});
    kernel::CallGuest(ctx, kBlend, {0});
    const float q = float(side);
    Pixels p{std::round((s.x + s.w / 2) * screen.w / kFrameWidth - q / 2), std::round((s.y + s.h / 2) * down - q / 2), q, q, false, false, q};
    Queue(ctx, p, screen, float(made->side), s.item, kEdge);
    p.from = 0;
    Queue(ctx, p, screen, float(made->side), s.item, what == 2 ? kBomb : kSite);
    return true;
}

// the game's own pip on its red radar, drawn as it is, then the chevron of one above or below over it (AfterSharp):
// the dot's, made as large as fills the pip
game::SharpSprite g_square;
bool g_square_waits = false;

bool DrawRadarSquare(const game::SharpSprite& s) {
    g_square = s;
    g_square_waits = true;
    return false;
}

void DrawSquareChevron(X86Context& ctx, const game::SharpSprite& s) {
    constexpr float kChevron = 1.4f;  // the dot's side for one that fills the pip
    constexpr uint32_t kEdge = 0xFF080706;
    int height = game::RadarArrow(s.item);
    Screen screen = TheScreen();
    float down = screen.h / kFrameHeight;
    uint32_t side = uint32_t(std::lround(s.h * kChevron * down));
    Made* made = height && side >= 6 ? Find({6, int(side), 0, 0, false}, [&] { return DrawRadarDot(side); }) : nullptr;
    if (!made) return;
    // the pip was added to the radar; the chevron lies over it
    uint32_t blend = R32(kBlendNow);
    kernel::CallGuest(ctx, kBlend, {0});
    kernel::CallGuest(ctx, kDeviceSetTexture, {0, made->texture});
    float q = float(side);
    float middle_x = (s.x + s.w / 2) * screen.w / kFrameWidth, middle_y = (s.y + s.h / 2) * down;
    Pixels p{std::round(middle_x - q / 2), std::round(middle_y - q / 2), q, q, false, false, height > 0 ? 0 : q, q};
    Queue(ctx, p, screen, float(made->side), s.item, kEdge);
    kernel::CallGuest(ctx, kFlush, {});
    kernel::CallGuest(ctx, kBlend, {blend});
}

bool DrawModernBar(X86Context& ctx, const game::SharpSprite& s) {
    constexpr uint32_t kDark = 0xFF060606, kArmour = 0xFF53381D;  // full at half
    constexpr uint32_t kGood = 0xFF385D50, kHalf = 0xFF6F5830, kLow = 0xFF671D17;
    constexpr float kHalfBelow = 0.5f, kLowBelow = 0.2f;  // as the game's line changes colour
    game::BarLevels levels;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        auto it = g_bars.find(s.item);
        if (it == g_bars.end()) return false;
        levels = it->second;
    }
    Screen screen = TheScreen();
    float down = screen.h / kFrameHeight;
    float k = s.h * down / float(game::kBarArtHeight);
    BarShape shape = ShapeBar(k);
    Made* made = Find({8, int(std::lround(k * 100)), 0, 0, false}, [&] { return DrawBar(shape); });
    if (!made) return false;
    kernel::CallGuest(ctx, kDeviceSetTexture, {0, made->texture});
    // the bottom left where the game's has it
    float left = std::round(s.x * screen.w / kFrameWidth), top = std::round((s.y + s.h) * down) - float(shape.h);
    auto part = [&](int which, int y, int w, int h, uint32_t colour) {
        Pixels p{left, top + float(y), float(w), float(h)};
        p.from_y = float(which * shape.h + y);
        Queue(ctx, p, screen, float(made->side), s.item, colour, float(made->Down()));
    };
    auto bar = [&](float level, int y, int h, uint32_t colour) {
        if (!(level > 0)) return;
        float pieces = std::min(level, 1.0f) * 4;
        int whole = std::min(int(pieces), 3);
        int reach = int(std::lround((pieces - float(whole)) * float(shape.piece)));
        if (!reach && whole) whole--, reach = shape.piece;  // full up to the gap
        reach = std::max(reach, 1);
        part(1, y, shape.edge + whole * (shape.piece + shape.gap) + reach, h, colour);
    };
    part(0, 0, shape.w, shape.h, kDark);
    bar(levels.armour, shape.edge, shape.armour_h, kArmour);
    uint32_t health = levels.health < kLowBelow ? kLow : levels.health < kHalfBelow ? kHalf : kGood;
    bar(levels.health, shape.health_y, shape.health_h, health);
    return true;
}

}  // namespace

void game::MarkSharp(uint32_t item, Sharp what) {
    std::lock_guard<std::mutex> lock(g_lock);
    g_items[item] = what;
}

void game::MarkModernBar(uint32_t item, const BarLevels& levels) {
    std::lock_guard<std::mutex> lock(g_lock);
    g_items[item] = Sharp::ModernBar;
    g_bars[item] = levels;
}

void game::OwnCrosshair(uint32_t item, uint32_t player) {
    std::lock_guard<std::mutex> lock(g_lock);
    if (player < g_crosshairs.size()) g_crosshairs[player] = item;
}

void game::OwnScope(uint32_t item, uint32_t player) {
    std::lock_guard<std::mutex> lock(g_lock);
    if (player < g_scope_items.size()) g_scope_items[player] = item;
}

void game::OwnScopeSides(uint32_t left, uint32_t right, uint32_t player) {
    std::lock_guard<std::mutex> lock(g_lock);
    if (player >= g_left_sides.size()) return;
    g_left_sides[player] = left;
    g_right_sides[player] = right;
}

void game::OwnSight(uint32_t item, uint32_t player) {
    std::lock_guard<std::mutex> lock(g_lock);
    if (player < g_sights.size()) g_sights[player] = item;
}

void game::TurnRadar(uint32_t item, float turn) {
    std::lock_guard<std::mutex> lock(g_lock);
    g_radar_turns[item] = turn;
}

void game::ForgetSharp(uint32_t item) {
    std::lock_guard<std::mutex> lock(g_lock);
    g_items.erase(item);
    g_bars.erase(item);
    g_radar_turns.erase(item);
}

game::Sharp game::SharpItem(uint32_t item) {
    std::lock_guard<std::mutex> lock(g_lock);
    auto it = g_items.find(item);
    return it == g_items.end() ? Sharp::No : it->second;
}

void game::DrawWheelRim(X86Context& ctx, uint32_t item, float x, float y, float radius, uint32_t rgba) {
    constexpr uint32_t kFlush = 0xE6030, kBlend = 0xE5060, kBlendNow = 0x2C6F90;  // (mode), 0 over what is there
    // the wheel's own colour, a little lighter than its pieces show it, as its soft edge was
    constexpr float kLighter = 1.3f;
    constexpr uint32_t kOpaque = 0xE0;
    auto part = [&](int shift) { return uint32_t(std::min(255.0f, float((rgba >> shift) & 0xFF) * kLighter / 2)); };
    uint32_t colour = kOpaque << 24 | part(24) << 16 | part(16) << 8 | part(8);  // the sprite's ARGB, 0x80 whole
    constexpr float kLine = 0.02f;  // of the radius, and at least a pixel and a quarter
    constexpr float kFit = 0.96f;   // the pieces' box is wider than the wheel's picture: the ring's outer edge on its rim
    Screen screen = TheScreen();
    float down = screen.h / kFrameHeight, r = radius * down * kFit, line = std::max(r * kLine, 1.25f);
    int side = int(std::ceil(2 * r)) + 4;
    Made* made = Find({9, int(std::lround(r * 8)), 0, 0, false}, [&] {
        Picture p = Blank(uint32_t(side));
        float mid = float(side) / 2;
        for (int v = 0; v < side; v++) {
            for (int u = 0; u < side; u++) {
                float d = std::hypot(float(u) + 0.5f - mid, float(v) + 0.5f - mid);
                p.alpha[size_t(v) * p.width + size_t(u)] = Byte(In(r - d) - In(r - line - d));
            }
        }
        return p;
    });
    if (!made) return;
    uint32_t blend = R32(kBlendNow);
    kernel::CallGuest(ctx, kFlush, {});
    kernel::CallGuest(ctx, kBlend, {0});
    kernel::CallGuest(ctx, kDeviceSetTexture, {0, made->texture});
    // the ring's middle on the middle of a pixel's corner, as the wheel's own is drawn
    // the wheel's picture sits a little higher than its pieces' box says: the ring touched its top and left a gap below
    constexpr float kRaise = 0.015f;  // of the radius
    Pixels p{std::round(x * screen.w / kFrameWidth) - float(side) / 2, std::round(y * down - r * kRaise) - float(side) / 2, float(side),
             float(side)};
    // the queue divides by the size of the texture bound last: the 007 a Bond Move shows goes after the wheel's own
    constexpr uint32_t kBound = 0x2C6F84, kSizes = 0x2CC404, kSizesStride = 0x24;
    float side_w = float(made->side), side_h = side_w;
    if (int32_t bound = int32_t(R32(kBound)); bound >= 0) {
        float w = G<uint16_t>(kSizes + uint32_t(bound) * kSizesStride), h = G<uint16_t>(kSizes + 2 + uint32_t(bound) * kSizesStride);
        if (w > 0 && h > 0) side_w *= G<uint16_t>(item + kItemTextureW) / w, side_h *= G<uint16_t>(item + kItemTextureH) / h;
    }
    Queue(ctx, p, screen, side_w, item, colour, side_h);
    kernel::CallGuest(ctx, kFlush, {});
    kernel::CallGuest(ctx, kBlend, {blend});
    EndSharp();
}

bool game::DrawSharp(X86Context& ctx, Sharp what, SharpSprite& sprite) {
    switch (what) {
        case Sharp::Crosshair: return DrawCrosshairSprite(ctx, sprite);
        case Sharp::Scope: return DrawScopeSprite(ctx, sprite);
        case Sharp::ScopeSide: return DrawScopeSide(ctx, sprite);
        case Sharp::GrapplePoint: return DrawGrappleSprite(ctx, sprite);
        case Sharp::Radar: return DrawRadarSprite(ctx, sprite);
        case Sharp::RadarTinted: return DrawRadarTinted(ctx, sprite);
        case Sharp::RadarDot: return DrawRadarDotSprite(ctx, sprite);
        case Sharp::RadarSquare: return DrawRadarSquare(sprite);
        case Sharp::RadarSiteA:
        case Sharp::RadarSiteB:
        case Sharp::RadarBomb: return DrawRadarMarkSprite(ctx, sprite, int(what) - int(Sharp::RadarSiteA));
        case Sharp::ModernBar: return DrawModernBar(ctx, sprite);
        case Sharp::Flight: return DrawFlightView(ctx, sprite);
        case Sharp::FlightTarget: return DrawFlightTarget(ctx, sprite);
        case Sharp::Samurai: return DrawSamuraiSight(ctx, sprite);
        case Sharp::Sight: return DrawAimsScope(ctx, sprite);
        case Sharp::CameraFrame: return DrawCameraFrame(ctx, sprite);
        case Sharp::GlassesBattery: return DrawGlassesBattery(ctx, sprite);
        case Sharp::CameraSight: return DrawCameraSight(ctx, sprite);
        case Sharp::Silo: return DrawSiloSprite(ctx, sprite);
        case Sharp::SuitHud: return DrawSuitHud(ctx, sprite);
        case Sharp::EnergyBar: return DrawEnergyBar(ctx, sprite);
        case Sharp::AmmoRounds: return DrawAmmoRounds(ctx, sprite);
        case Sharp::BreathBar: return DrawBreathBar(ctx, sprite);
        case Sharp::BreathHand: PlaceBreathHand(sprite); return DrawHandSprite(ctx, sprite);
        case Sharp::Hidden: return true;
        default: return DrawBarSprite(ctx, what, sprite);
    }
}

game::Screen game::HudScreen() { return TheScreen(); }

void game::PaintGrapplePoint(X86Context& ctx, uint32_t like, float x, float y, uint32_t colour) {
    constexpr uint32_t kAdd = 1;
    Screen screen = TheScreen();
    float scale = screen.h / kFrameHeight;
    Made* made = Find({4, int(std::lround(scale * 100)), 0, 0, false}, [&] { return DrawGrapplePoint(scale); });
    if (!made) return;
    uint32_t blend = R32(kBlendNow);
    kernel::CallGuest(ctx, kFlush, {});
    kernel::CallGuest(ctx, kBlend, {kAdd});
    kernel::CallGuest(ctx, kDeviceSetTexture, {0, made->texture});
    float side = float(GrappleSide(scale));
    Pixels p{std::round(x * screen.w / kFrameWidth - side / 2), std::round(y * scale - side / 2), side, side};
    Queue(ctx, p, screen, float(made->side), like, colour);
    kernel::CallGuest(ctx, kFlush, {});
    kernel::CallGuest(ctx, kBlend, {blend});
    EndSharp();
}

void game::EndSharp() { kernel::W32(kTextureSet, kNone); }

void game::AfterSharp(X86Context& ctx) {
    if (!g_square_waits) return;
    g_square_waits = false;
    DrawSquareChevron(ctx, g_square);
    EndSharp();
}

void game::PrepareScope() {
    // A level's start (a restart too) lets the last one's go, as its guns may not be this one's. A quick save that holds
    // one keeps it from being given back until that save is gone (kernel/memory.cpp).
    static uint32_t level = 0;
    if (LevelStarts() == level) return;
    level = LevelStarts();
    for (const ScopeToCome& s : g_scopes) FreeScope(s);
    g_scopes.clear();
}

void game::PrepareCarriedScopes(uint32_t controller) {
    constexpr uint32_t kSlots = 0x15C, kSlotSize = 12, kCarried = 2;  // by weapon record; the byte is 1 for one he has
    constexpr uint32_t kLastRecord = 0x5E;
    constexpr uint32_t kViews = 0x1F661C, kPlayerView = 0x8DE, kViewHeight = 0xFC;  // a view's height on the 640x480 frame
    uint32_t view = R32(kViews + uint32_t(G<int8_t>(controller + kPlayerView)) * 4);
    float high = view ? G<float>(view + kViewHeight) : 0;
    if (high <= 0) return;
    // the size its scope is drawn at: the quarter of the scope's item, half the view's height (DrawScopeSprite)
    uint32_t side = ScopeSide(high / 2, TheScreen());
    for (uint32_t record = 1; record <= kLastRecord; record++) {
        if (!G<uint8_t>(controller + kSlots + record * kSlotSize + kCarried) || !HasScope(record)) continue;
        ScopeTexture(side, StyleOfScope(record));
    }
}
