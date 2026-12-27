#include "game/flight_view.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <string>
#include <string_view>

#include "common/mission_notice.h"
#include "common/options.h"
#include "common/save_keep.h"
#include "game/blood_texture.h"
#include "game/bones.h"
#include "game/hud_marks.h"
#include "game/sharp_hud.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using namespace game::hud;
using game::Picture;
using kernel::G;
using kernel::R32;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kPlayers = 4;
constexpr float kDegrees = 57.29578f;

struct Vec {
    float x = 0, y = 0, z = 0;
};

float Apart(const Vec& a, const Vec& b) {
    float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}

enum class Craft : uint8_t { Missile, Helicopter, Tank, Ronin };

// what a player's craft does, eased where a raw number would flicker
struct Flight {
    uint32_t object = 0;
    Craft craft{};
    Clock::time_point began, last;
    Vec at;
    float heading = 0, pitch = 0, roll = 0;  // degrees, the heading from north and right positive
    float speed = 0;                         // km/h
    float turn = 0, climb = 0;               // degrees a second
    float away = 0;                          // meters from its player
    float left = -1, range = 0;              // of a missile's flight, of 1 and in meters
    float seconds = -1;                      // and as time at the rate it flies
    float flown = -1, rate = 0;              // meters, and meters a second
    int rounds = 0;                          // a Ronin's
    bool aimed = false;                      // through the laser rifle
    float heat = -1;                         // the laser rifle's
    float whole = 1, aside = 0;              // what it is yet to take, and its turn from its middle, of the most
    Clock::time_point shot;
    Clock::time_point measured;  // the Micro-Camera's: when it last looked how far it sees
    float sees = -1;             // and that, in meters
};
std::array<Flight, kPlayers> g_flights;
std::map<uint32_t, uint32_t> g_owners;  // the players of the items
std::mutex g_lock;
uint32_t g_shade = 0;  // dark toward the view's corners
save::Keep g_keep{g_flights, g_owners, g_shade};

constexpr uint32_t kShadeSide = 128;

Picture MakeShade() {
    Picture p;
    p.width = p.height = kShadeSide;
    p.alpha.assign(size_t(kShadeSide) * kShadeSide, 0);
    p.grey = p.alpha;
    for (uint32_t y = 0; y < kShadeSide; y++) {
        for (uint32_t x = 0; x < kShadeSide; x++) {
            float dx = (float(x) + 0.5f) / kShadeSide * 2 - 1, dy = (float(y) + 0.5f) / kShadeSide * 2 - 1;
            float r = std::clamp((std::hypot(dx, dy) - 0.75f) / 0.7f, 0.0f, 1.0f);
            p.alpha[size_t(y) * kShadeSide + x] = uint8_t(std::lround(r * r * (3 - 2 * r) * 150));
        }
    }
    return p;
}

// The missile's own sight: the console's ring and bent lines with their glow, at the screen's own pixels. This is the
// right half, the left one is its mirror. Each piece of a line is its four corners, so that the bends meet and the ends
// are cut as the console's are: upright on the upper wings, level or slanting on the lower ones. Places are from the
// view's middle: halves of its width across, of its height down.
struct Corner {
    float x, y;
};
using Shape = std::array<Corner, 4>;
constexpr Shape kShapes[] = {
    // the upper wing, and the level line it bends into
    {{{0.7198f, -0.0676f}, {0.9667f, -0.3789f}, {0.9667f, -0.3556f}, {0.7323f, -0.0556f}}},
    {{{0.6267f, -0.0676f}, {0.7198f, -0.0676f}, {0.7323f, -0.0556f}, {0.6267f, -0.0556f}}},
    // the lower one and its line
    {{{0.7156f, 0.0167f}, {0.7354f, 0.011f}, {0.8167f, 0.1167f}, {0.7958f, 0.1167f}}},
    {{{0.6267f, 0.011f}, {0.7354f, 0.011f}, {0.7156f, 0.0167f}, {0.6267f, 0.0167f}}},
    // the level lines by the ring
    {{{0.3094f, -0.0685f}, {0.5406f, -0.0685f}, {0.5406f, -0.0556f}, {0.3094f, -0.0556f}}},
    {{{0.3063f, 0.0105f}, {0.5396f, 0.0105f}, {0.5396f, 0.0167f}, {0.3063f, 0.0167f}}},
    // below it, the short line and the long bent one
    {{{0.2083f, 0.1963f}, {0.2146f, 0.189f}, {0.315f, 0.416f}, {0.3083f, 0.4235f}}},
    {{{0.4052f, 0.4635f}, {0.4104f, 0.4555f}, {0.4667f, 0.5457f}, {0.4625f, 0.5593f}}},
    {{{0.4667f, 0.5457f}, {0.8125f, 0.5926f}, {0.7979f, 0.6074f}, {0.4625f, 0.5593f}}}};
struct Stroke {
    float x0, y0, x1, y1;
    float wide;  // in halves of the height
};
// its mark on a target: a quarter of an eight-sided frame, and a half of the barred pointer in each of its gaps
constexpr float kMarkLine = 0.0042f;
constexpr Stroke kFrameStrokes[] = {{0.033f, -0.149f, 0.073f, -0.149f, kMarkLine},
                                    {0.073f, -0.149f, 0.153f, -0.068f, kMarkLine},
                                    {0.153f, -0.068f, 0.153f, -0.033f, kMarkLine}};
constexpr Stroke kPointerStrokes[] = {{0.013f, -0.204f, 0.013f, -0.088f, kMarkLine},
                                      {0.0045f, -0.204f, 0.0045f, -0.114f, kMarkLine},
                                      {0.0045f, -0.204f, 0.013f, -0.204f, kMarkLine},
                                      {0.0045f, -0.178f, 0.013f, -0.178f, kMarkLine},
                                      {0.0045f, -0.152f, 0.013f, -0.152f, kMarkLine}};
constexpr float kMarkReach = 0.22f;
constexpr float kRingRadius = 0.209f, kGlow = 0.03f, kTop = -0.42f, kLow = 0.65f;

struct Sight {
    uint32_t texture = 0;
    float wide = 0, high = 0;  // texels
    Piece lines, ring, mark;
};
std::map<std::pair<int, int>, Sight> g_sights;  // by half the view's width and height in pixels

Sight MakeSight(int half_wide, int half_high) {
    float unit = float(half_high), across = float(half_wide), glow = kGlow * unit;
    int ring = int(std::ceil((kRingRadius + kGlow) * unit)) + 1, tall = int(std::ceil((kLow - kTop) * unit));
    Sight made;
    made.lines = {0, 0, across, float(tall), across, -kTop * unit};
    made.ring = {0, float(tall + 2), float(ring), float(ring * 2), float(ring), float(ring)};
    float reach = std::ceil(kMarkReach * unit);
    made.mark = {float(ring + 2), float(tall + 2), reach * 2, reach * 2, reach, reach};
    Picture p;
    p.width = std::bit_ceil(uint32_t(std::max(across, made.mark.x + made.mark.w)));
    p.height = std::bit_ceil(uint32_t(tall + 2 + ring * 2));
    p.alpha.assign(size_t(p.width) * p.height, 0);
    p.grey.assign(p.alpha.size(), 255);
    made.wide = float(p.width), made.high = float(p.height);
    // inside: how far into the line a pixel is, from where its light falls off; soft: how wide its edge is
    auto light = [&](float x0, float y0, float x1, float y1, float soft, float shine, auto inside) {
        int l = std::max(int(x0 - glow) - 1, 0), r = std::min(int(x1 + glow) + 2, int(p.width));
        int t = std::max(int(y0 - glow) - 1, 0), b = std::min(int(y1 + glow) + 2, int(p.height));
        for (int y = t; y < b; y++) {
            for (int x = l; x < r; x++) {
                float d = inside(float(x) + 0.5f, float(y) + 0.5f), far = std::clamp(1 + d / glow, 0.0f, 1.0f);
                float core = std::clamp(d / soft + 0.5f, 0.0f, 1.0f), glows = shine * far * far;
                float lit = glows + (1 - glows) * core * core * (3 - 2 * core);
                uint8_t& at = p.alpha[size_t(y) * p.width + size_t(x)];
                at = std::max(at, uint8_t(std::lround(lit * 255)));
            }
        }
    };
    // corners in order round it, in pixels
    auto shape = [&](const Shape& c, float soft, float shine) {
        auto [l, r] = std::ranges::minmax(c, {}, &Corner::x);
        auto [t, b] = std::ranges::minmax(c, {}, &Corner::y);
        light(l.x, t.y, r.x, b.y, soft, shine, [&](float x, float y) {
            float nearest = 1e6f;
            int sides = 0;
            for (size_t i = 0; i < c.size(); i++) {
                const Corner &from = c[i], &to = c[(i + 1) % c.size()];
                float dx = to.x - from.x, dy = to.y - from.y, px = x - from.x, py = y - from.y;
                float along = std::clamp((px * dx + py * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
                nearest = std::min(nearest, std::hypot(px - along * dx, py - along * dy));
                sides += dx * py - dy * px > 0 ? 1 : -1;
            }
            return std::abs(sides) == int(c.size()) ? nearest : -nearest;
        });
    };
    auto line = [&](float x0, float y0, float x1, float y1, float wide, float shine) {
        float length = std::hypot(x1 - x0, y1 - y0), half = std::max(wide * unit, 1.5f) / 2;
        float ax = -(y1 - y0) / length * half, ay = (x1 - x0) / length * half;
        shape({{{x0 + ax, y0 + ay}, {x1 + ax, y1 + ay}, {x1 - ax, y1 - ay}, {x0 - ax, y0 - ay}}}, 1, shine);
    };
    constexpr float kShine = 0.42f, kMarkShine = 0.12f;
    float soft = std::max(0.0055f * unit, 1.0f);
    for (Shape s : kShapes) {
        for (Corner& c : s) c = {across * (1 - c.x), (c.y - kTop) * unit};
        shape(s, soft, kShine);
    }
    float mark_x = made.mark.x + reach, mark_y = made.mark.y + reach;
    for (float sx : {-unit, unit}) {
        for (float sy : {-unit, unit}) {
            auto mirrored = [&](const Stroke& s, bool turned) {
                float x0 = turned ? s.y0 : s.x0, y0 = turned ? s.x0 : s.y0;
                float x1 = turned ? s.y1 : s.x1, y1 = turned ? s.x1 : s.y1;
                line(mark_x + x0 * sx, mark_y + y0 * sy, mark_x + x1 * sx, mark_y + y1 * sy, s.wide, kMarkShine);
            };
            for (const Stroke& s : kFrameStrokes) mirrored(s, false);
            for (const Stroke& s : kPointerStrokes) mirrored(s, false), mirrored(s, true);
        }
    }
    float side = float(ring), middle = made.ring.y + side, half = std::max(0.0085f * unit, 2.0f) / 2;
    light(glow, made.ring.y + glow, side - glow - 2, middle + side - glow - 2, soft, kShine, [&](float x, float y) {
        return half - std::fabs(std::hypot(x - side, y - middle) - kRingRadius * unit);
    });
    made.texture = game::KeepOutOfSaves(MakeGreyTexture(std::move(p)));
    return made;
}
save::Keep g_keep_sights{g_sights};
constexpr uint32_t kSightRed = 0x7F0E14;

const Sight& SightFor(const Painter& p) {
    std::pair size{int(std::lround(p.HalfWide() * p.Unit())), int(std::lround(p.Unit()))};
    auto it = g_sights.find(size);
    if (it == g_sights.end()) it = g_sights.emplace(size, MakeSight(size.first, size.second)).first;
    return it->second;
}

struct Look {
    uint32_t marks, tint;  // full at half, as a sprite's color is
    float tinted;          // how much of the tint lies over the scene
    std::string_view name;
};
constexpr Look kLooks[] = {{0x7F4038, 0x7F0000, 0, "SENTINEL"},
                           {0x5A747F, 0x10387F, 0.09f, "AIR UNIT"},
                           {0x687F58, 0x2C6A1C, 0.08f, "GROUND UNIT"},
                           {0x627F6C, 0x0A6034, 0.1f, "REMOTE"}};

template <class... Args>
std::string Format(const char* how, Args... args) {
    char text[48];
    std::snprintf(text, sizeof text, how, args...);
    return text;
}

int Whole(float v) { return int(std::lround(v)); }
float Wrap(float degrees) { return degrees - 360 * std::floor(degrees / 360); }
float Nearest(float degrees) { return Wrap(degrees + 180) - 180; }

// 1 in the middle of a scale, none at its end
float Fade(float at, float end) { return std::clamp((1 - std::fabs(at) / end) * 3, 0.0f, 1.0f); }

constexpr float kCompassTop = -0.8f;
void DrawCompass(Painter& p, const Flight& f, float top = kCompassTop) {
    constexpr float kHalf = 0.5f, kDegree = 0.0105f;
    constexpr std::string_view kWinds[] = {"N", "E", "S", "W"};
    int first = int(f.heading / 5) - 10;
    for (int mark = first; mark <= first + 21; mark++) {
        float x = (float(mark) * 5 - f.heading) * kDegree, fade = Fade(x, kHalf);
        p.Draw(mark % 3 ? kTickUpright : kTickUprightLong, x, top, fade * 0.9f);
        if (mark % 6) continue;
        int degrees = Whole(Wrap(float(mark) * 5));
        std::string text = degrees % 90 ? Format("%03d", degrees) : std::string(kWinds[degrees / 90 % 4]);
        p.Text(text, x, top - 0.04f - p.Small(), 0, true, fade);
    }
    p.Draw(kCaretUp, 0, top + 0.012f);
    p.Text(Format("%03d", Whole(f.heading) % 360), 0, top + 0.042f, 0, false);
}

// An upright scale that slides past its reader, its marks on the side away from the middle. A mark each step, apart
// from the next.
void DrawScale(Painter& p, float x, float value, float step, float least, std::string_view name,
               std::string_view unit) {
    constexpr float kHalf = 0.3f, kApart = 0.03f, kReach = kHalf / kApart;
    bool left = x < 0;
    float out = left ? -1.0f : 1.0f;
    for (int mark = int(std::ceil(value / step - kReach)); float(mark) < value / step + kReach; mark++) {
        float y = (value / step - float(mark)) * kApart, fade = Fade(y, kHalf);
        bool named = mark % 5 == 0;
        if (float(mark) * step < least) continue;
        p.Draw(named ? kTickLevelLong : kTickLevel, x, y, fade * 0.9f, !left);
        if (named) {
            p.Text(Format("%d", Whole(float(mark) * step)), x + out * 0.04f, y - p.Small() / 2, left ? 1 : -1, true,
                   fade * 0.8f);
        }
    }
    p.Draw(kCaretRight, x - out * 0.03f, 0, 1, left);
    p.Text(Format("%d", Whole(value)), x - out * 0.05f, -p.Capital() / 2, left ? -1 : 1, false);
    p.Text(name, x, -kHalf - 0.06f, left ? 1 : -1, true, 0.9f);
    p.Text(unit, x, kHalf + 0.035f, left ? 1 : -1, true, 0.6f);
}

// lines that stay on the world as the craft dips and leans
void DrawLadder(Painter& p, const Flight& f, float focal) {
    constexpr float kReach = 0.42f;
    float lean = std::tan(std::clamp(f.roll, -60.0f, 60.0f) / kDegrees);
    for (int mark = -80; mark <= 80; mark += 10) {
        float off = float(mark) - f.pitch;
        if (std::fabs(off) > 50) continue;
        float y = -std::tan(off / kDegrees) * focal, fade = Fade(y, kReach) * (mark ? 0.65f : 0.9f);
        if (fade <= 0) continue;
        float middle = mark ? 0.25f : 0.34f;  // of the half line, where its height is right
        for (float s : {-1.0f, 1.0f}) {
            float at = y - s * middle * lean;
            p.Draw(mark ? kRung : kHorizon, 0, at, fade, s > 0, mark < 0);
            if (mark) p.Text(Format("%d", std::abs(mark)), s * 0.325f, at - p.Small() / 2, s < 0 ? 1 : -1, true, fade);
        }
    }
}

// either side of the sight, led out by the way the craft turns, and more of them the more it does
void DrawChevrons(Painter& p, const Flight& f) {
    constexpr float kMost = 90, kLead = 0.05f;  // degrees a second, and as far as they go then
    float across = std::clamp(f.turn / kMost, -1.0f, 1.0f), up = std::clamp(f.climb / kMost, -1.0f, 1.0f);
    for (int i = 0; i < 3; i++) {
        for (float s : {-1.0f, 1.0f}) {
            float lit = std::clamp(across * s * 3 - float(i) + 1, 0.0f, 1.0f);
            float alpha = i ? lit * 0.8f : 0.55f + 0.45f * lit;
            p.Draw(kChevron, s * (0.21f + float(i) * 0.04f) + across * kLead, -up * kLead, alpha, s > 0);
        }
    }
}

// the console's sight, and what the missile does told between and under its lines
void DrawMissile(Painter& p, const Flight& f, float now) {
    float wide = p.HalfWide();
    const Sight& sight = SightFor(p);
    if (sight.texture) {
        constexpr float kMost = 60;  // degrees a second: the lines it turns toward are brightest then
        constexpr float kFaint = 0.72f, kRing = 0.8f;
        p.Use(sight.texture);
        for (float s : {-1.0f, 1.0f}) {
            float lit = kFaint * (0.85f + 0.15f * std::clamp(s * f.turn / kMost, -1.0f, 1.0f));
            p.DrawFrom(sight.lines, sight.wide, sight.high, 0, 0, kSightRed, lit, s > 0);
            p.DrawFrom(sight.ring, sight.wide, sight.high, 0, 0, kSightRed, kRing, s > 0);
        }
        p.UseMarks();
    }
    // what is left of its flight, between the level lines: it runs out toward the ring
    constexpr float kApart = 0.0135f, kBetween = -0.025f, kUnder = 0.04f, kLowOn = 0.25f;
    float inner = 0.31f * wide, outer = 0.54f * wide;
    int cells = int((outer - inner) / kApart) + 1;
    bool dim = f.left < kLowOn && std::fmod(now, 0.5f) < 0.2f;
    for (int i = 0; f.left >= 0 && i < cells; i++) {
        float lit = std::clamp(f.left * float(cells) - float(i), 0.0f, 1.0f);
        for (float s : {-1.0f, 1.0f}) {
            p.Draw(kCell, s * (inner + float(i) * kApart), kBetween, 0.15f + (dim ? 0.15f : 0.75f) * lit);
        }
    }
    p.Text(Format("SPD %d", Whole(f.speed)), -inner, kUnder, 1);
    p.Text(Format("ALT %d", Whole(f.at.y)), inner, kUnder, -1);
    if (f.left < 0) return;
    // it breaks up once it has flown its range: what is left as meters, and as seconds
    float below = kRingRadius + 0.05f, alpha = dim ? 0.3f : 1.0f;
    p.Text(Format("%dM", Whole(f.range)), 0, below, 0, true, alpha);
    if (f.seconds >= 0) {
        int tenths = int(f.seconds * 10);
        p.Text(Format("T-%d.%d", tenths / 10, tenths % 10), 0, below + p.Small() * 1.3f, 0, true, alpha);
    }
}

float ReadoutsWide(const Painter& p) { return std::min(1.0f, p.HalfWide() - 0.1f); }
constexpr float kRoninTop = -0.665f, kRoninBand = 0.06f;
constexpr float kRoninPast = 0.12f;  // how far its band goes on past the readouts
// the band ends before the radar on the right, and as far from the score on the left
float RoninWide(const Painter& p) {
    constexpr float kRadar = 0.61f;
    return std::min(ReadoutsWide(p), p.HalfWide() - kRadar - kRoninPast);
}

void DrawReadouts(Painter& p, const Flight& f, std::string_view name, float now) {
    bool ronin = f.craft == Craft::Ronin;  // its band stands for the upper corners
    float wide = ronin ? RoninWide(p) : ReadoutsWide(p), high = std::min(0.64f, p.HalfHigh() - 0.1f);
    for (float sx : {-1.0f, 1.0f}) {
        if (!ronin) p.Draw(kCorner, sx * wide, -high, 0.7f, sx > 0);
        p.Draw(kCorner, sx * wide, high, 0.7f, sx > 0, true);
    }
    float top = ronin ? kRoninTop + kRoninBand + 0.035f : -high + 0.03f, low = high - 0.03f - p.Small();
    p.Draw(kLamp, -wide + 0.035f, top + p.Small() / 2, std::fmod(now, 1.2f) < 0.8f ? 1.0f : 0.15f);
    p.Text(name, -wide + 0.06f, top, -1);
    // how far off its player is, and bars that fall with it
    constexpr float kBarFades = 45;
    constexpr int kBars = 5;
    for (int i = 0; i < kBars; i++) {
        bool on = f.away < kBarFades * float(kBars - i);
        p.Draw(kCell, wide - 0.09f + float(i) * 0.0135f, top + p.Small() / 2, on ? 1.0f : 0.2f);
    }
    p.Text(Format("LINK %03dM", Whole(f.away)), wide - 0.11f, top, 1);
    p.Text(Format("P%+03d", Whole(f.pitch)), -wide + 0.03f, low, -1, true, 0.8f);
    p.Text(Format("R%+03d", Whole(f.roll)), -wide + 0.03f + p.Small() * 5, low, -1, true, 0.8f);
    int tenths = int(now * 10);
    p.Text(Format("T+%02d:%02d.%d", tenths / 600, tenths / 10 % 60, tenths % 10), wide - 0.03f, low, 1, true, 0.8f);
    if (ronin) return;  // it stays where it is
    constexpr float kY = 0.78f, kApart = 11.5f;
    const std::pair<char, float> kAxes[] = {{'X', f.at.x}, {'Y', f.at.y}, {'Z', f.at.z}};
    for (int i = 0; i < 3; i++) {
        p.Text(Format("%c %+07.1f", kAxes[i].first, kAxes[i].second), float(i - 1) * p.Small() * kApart, kY, 0);
    }
}

// The console's own: a white band across the view with its name let into it, here a slim one, and the sight of two
// halves, which a shot drives apart. Then how far it is turned of what it can, and what it can yet take.
void DrawRonin(Painter& p, const Flight& f, float now) {
    constexpr std::string_view kName = "RONIN V2.0";
    constexpr float kBandLight = 0.5f, kGap = 0.025f;
    float wide = RoninWide(p), from = -wide, to = from + 2 * kGap + p.Capital() * (0.95f * float(kName.size()) - 0.28f);
    p.Bar(-wide - kRoninPast, from, kRoninTop, kRoninBand, kBandLight);
    p.Bar(to, wide + kRoninPast, kRoninTop, kRoninBand, kBandLight);
    p.Text(kName, from + kGap, kRoninTop + (kRoninBand - p.Capital()) / 2, -1, false);

    constexpr float kKicks = 0.15f, kKick = 0.02f;  // seconds, and how far
    float since = std::chrono::duration<float>(f.last - f.shot).count();
    float kick = std::clamp(1 - since / kKicks, 0.0f, 1.0f) * kKick;
    p.Draw(kRoof, 0, -kick), p.Draw(kRoof, 0, kick, 1, false, true);
    p.Draw(kLevel, 0, 0, 0.9f);

    constexpr float kY = 0.36f, kReach = 0.27f;
    constexpr int kTicks = 6;  // to either side, 15 degrees each
    for (int i = -kTicks; i <= kTicks; i++) {
        p.Draw(i % 3 ? kTickUpright : kTickUprightLong, float(i) / kTicks * kReach, kY, i % 3 ? 0.6f : 0.9f);
    }
    p.Draw(kCaretUp, f.aside * kReach, kY + 0.012f);

    constexpr int kCells = 16;
    constexpr float kApart = 0.0135f, kLow = 0.3f;
    float top = kRoninTop + kRoninBand + 0.035f, x = -kApart * float(kCells - 1) / 2;
    bool dim = f.whole < kLow && std::fmod(now, 0.5f) < 0.2f;
    for (int i = 0; i < kCells; i++) {
        float lit = std::clamp(f.whole * kCells - float(i), 0.0f, 1.0f);
        p.Draw(kCell, x + float(i) * kApart, top + p.Small() / 2, 0.2f + (dim ? 0.1f : 0.8f) * lit);
    }
    p.Text("ARMOUR", x - 0.03f, top, 1, true, 0.9f);
    p.Text(Format("%d%%", Whole(f.whole * 100)), -x + 0.03f, top, -1, true, 0.9f);
}

void TrackRonin(Flight& f, uint32_t object) {
    constexpr uint32_t kData = 0xBC, kYaw = 0x88, kHealth = 0xBC, kRounds = 0xE0;
    constexpr float kMostTurn = 1.5707964f, kFull = 100;  // radians, right lower
    uint32_t data = R32(object + kData);
    if (!data) return;
    int rounds = kernel::R16(data + kRounds);
    if (rounds < f.rounds) f.shot = f.last;
    f.rounds = rounds;
    f.whole = std::clamp(G<float>(data + kHealth) / kFull, 0.0f, 1.0f);
    f.aside = std::clamp(-G<float>(data + kYaw) / kMostTurn, -1.0f, 1.0f);
}

constexpr uint8_t kRoninKind = 0x36;
constexpr uint32_t kObjectKind = 0xDB;

// longest: seconds it may go unseen and still be the same look through it
void Track(Flight& f, uint32_t index, uint32_t view, uint32_t object, bool missile, float longest = 1) {
    constexpr uint32_t kViewAt = 0xB8, kViewMatrix = 0x144;  // the world's axes to the view's, a row each
    constexpr uint32_t kPlayerObjects = 0x1F6654, kAt = 0x24, kData = 0xBC;
    constexpr uint8_t kHelicopter = 0x28;  // from a tank it is the gun's view, another kind
    constexpr uint32_t kFlown = 0xCC, kRecord = 0x38, kFlies = 0x1C;  // meters
    constexpr float kEase = 0.12f;  // seconds
    constexpr float kLeap = 30;     // meters in a frame: it was put elsewhere
    auto vec = [](uint32_t at) { return Vec{G<float>(at), G<float>(at + 4), G<float>(at + 8)}; };
    auto toward = [&](uint32_t column) {
        uint32_t m = view + kViewMatrix + column * 4;
        return Vec{G<float>(m), G<float>(m + 16), G<float>(m + 32)};
    };
    Vec at = vec(view + kViewAt), ahead = toward(2), leftward = toward(0);
    float heading = Wrap(std::atan2(-ahead.x, ahead.z) * kDegrees);
    float pitch = std::asin(std::clamp(ahead.y, -1.0f, 1.0f)) * kDegrees;
    float roll = std::asin(std::clamp(leftward.y, -1.0f, 1.0f)) * kDegrees;
    Clock::time_point now = Clock::now();
    float passed = std::chrono::duration<float>(now - f.last).count();
    if (f.object != object || passed > longest) {
        f = {};
        f.object = object;
        f.began = now;
    } else {
        if (passed < 0.001f) return;
        float eased = 1 - std::exp(-passed / kEase), moved = Apart(at, f.at);
        if (moved < kLeap) f.speed += (moved / passed * 3.6f - f.speed) * eased;
        f.turn += (Nearest(heading - f.heading) / passed - f.turn) * eased;
        f.climb += ((pitch - f.pitch) / passed - f.climb) * eased;
    }
    f.last = now;
    f.at = at, f.heading = heading, f.pitch = pitch, f.roll = roll;
    uint8_t kind = G<uint8_t>(object + kObjectKind);
    f.craft = missile               ? Craft::Missile
              : kind == kHelicopter ? Craft::Helicopter
              : kind == kRoninKind  ? Craft::Ronin
                                    : Craft::Tank;
    if (f.craft == Craft::Ronin) TrackRonin(f, object);
    if (uint32_t player = R32(kPlayerObjects + index * 4)) f.away = Apart(at, vec(player + kAt));
    uint32_t data = missile ? R32(object + kData) : 0, record = data ? R32(data + kRecord) : 0;
    float flies = record ? G<float>(record + kFlies) : 0;
    f.left = -1;
    if (flies <= 0) return;
    float flown = G<float>(data + kFlown);
    f.range = std::max(flies - flown, 0.0f);
    f.left = std::min(f.range / flies, 1.0f);
    constexpr float kRateEase = 0.3f;  // seconds
    if (f.flown >= 0 && passed > 0 && passed < longest) {
        float rate = (flown - f.flown) / passed;
        f.rate = f.rate > 0 ? f.rate + (rate - f.rate) * (1 - std::exp(-passed / kRateEase)) : rate;
    }
    f.flown = flown;
    f.seconds = f.rate > 1 ? f.range / f.rate : -1;
}

uint32_t PlayerOf(uint32_t item) {
    std::lock_guard<std::mutex> lock(g_lock);
    auto it = g_owners.find(item);
    return it == g_owners.end() ? kPlayers : it->second;
}

// the first of a panel's items draws all of it
void MarkPanel(uint32_t controller, uint32_t slot, game::Sharp what) {
    constexpr uint32_t kItems = 8, kItemCount = 0x18, kPlayerIndex = 0x8DE;
    uint32_t items = R32(slot + kItems);
    for (uint32_t i = 0; items && i < kernel::R16(slot + kItemCount); i++) {
        uint32_t item = R32(items + i * 4);
        if (!item) continue;
        MarkSharp(item, i ? game::Sharp::Hidden : what);
        std::lock_guard<std::mutex> lock(g_lock);
        g_owners[item] = uint32_t(G<int8_t>(controller + kPlayerIndex));
    }
}

// how far the laser rifle has warmed, as the game's own number has it: at 1 it must cool
float HeatOf(uint32_t controller, uint32_t weapon) {
    constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C, kBase = 2, kClip = 0x92;  // bytes
    constexpr uint32_t kRounds = 0x15C, kRoundsSize = 12;
    constexpr int kOneShot = 12;
    uint32_t record = kRecords + weapon * kRecordSize;
    int clip = G<uint8_t>(record + kClip);
    int rounds = kernel::R16(controller + kRounds + G<uint8_t>(record + kBase) * kRoundsSize);
    return clip > kOneShot ? std::clamp(float(clip - rounds) / float(clip - kOneShot), 0.0f, 1.0f) : 0.0f;
}

}  // namespace

void game::FlightFrame(uint32_t controller, uint32_t slot, bool missile) {
    constexpr uint32_t kItems = 8, kItemCount = 0x18, kShown = 0x1C, kAdded = 4;
    constexpr uint32_t kCraft = 0x808, kPlayerIndex = 0x8DE;
    constexpr uint32_t kTarget = 10;  // of the missile's items
    uint32_t index = uint32_t(G<int8_t>(controller + kPlayerIndex)), object = R32(controller + kCraft);
    uint32_t items = R32(slot + kItems), view = index < kPlayers ? R32(kViews + index * 4) : 0;
    if (!G<uint8_t>(slot + kShown) || !view || !items || !object) return;
    Track(g_flights[index], index, view, object, missile);
    // what of the panel is drawn anew: the missile keeps its red light and its static, which grows as it gets far
    constexpr uint32_t kStatic = 1, kRedLines = 2, kRedLight = 9, kLastLines = 8;
    constexpr uint32_t kColour = 0x10, kVeil = 0x20;  // the console's is 0x30, of 0x80
    uint32_t whole = missile ? kLastLines : 0;
    for (uint32_t i = 0; i < kernel::R16(slot + kItemCount); i++) {
        uint32_t item = R32(items + i * 4);
        if (!item) continue;
        if (missile && (i == kRedLight || i == kRedLines || i == kStatic)) {
            // more of the scene through them than the console lets
            uint32_t& colour = G<uint32_t>(item + kColour);
            if (i == kRedLight) colour = (colour & 0xFFFFFF) | kVeil << 24;
            if (i == kStatic) colour = (colour & ~0xFFu) | (colour & 0xFF) * 3 / 4;
            continue;
        }
        bool target = missile && i == kTarget;
        MarkSharp(item, target ? Sharp::FlightTarget : i == whole ? Sharp::Flight : Sharp::Hidden);
        std::lock_guard<std::mutex> lock(g_lock);
        g_owners[item] = index;
    }
    // the missile's red lines are models before the camera
    constexpr uint32_t kModels = 3, kModelFlags = 0xCC, kNotDrawn = 0x10;
    uint32_t models = missile ? R32(slot + kAdded) : 0;
    for (uint32_t i = 0; models && i < kModels; i++) {
        if (uint32_t model = R32(models + i * 4)) G<uint32_t>(model + kModelFlags) |= kNotDrawn;
    }
}

namespace {

constexpr uint32_t kRingSide = 256;
constexpr float kRingReach = 0.1f;  // what the picture spans to either side of its middle
std::map<int, uint32_t> g_rings;    // by half the view's height in pixels
save::Keep g_keep_rings{g_rings};

// The console's ring with its lower half faintly lit, at the screen's own pixels. Dark just outside its line, to
// read on snow.
Picture MakeRing(float unit, uint32_t side) {
    constexpr float kRadius = 0.0667f, kLine = 0.0062f, kLit = 0.13f;
    constexpr float kDark = 0.4f, kDarkWide = 0.007f;
    Picture p;
    p.width = p.height = side;
    p.alpha.assign(size_t(side) * side, 0);
    p.grey = p.alpha;
    float middle = float(side) / 2;
    for (uint32_t row = 0; row < side; row++) {
        for (uint32_t column = 0; column < side; column++) {
            float x = float(column) + 0.5f - middle, y = float(row) + 0.5f - middle, r = std::hypot(x, y);
            auto line = [](float inside) { return std::clamp(inside + 0.5f, 0.0f, 1.0f); };
            float ring = std::max(kLine * unit, 1.6f) / 2 - std::fabs(r - kRadius * unit);
            float lower = kLit * line(y) * line(kRadius * unit - r);
            float light = std::max(line(ring), lower);
            float shade = std::clamp(1 + ring / (kDarkWide * unit), 0.0f, 1.0f);
            float dark = kDark * shade * shade, hidden = light + dark * (1 - light);
            size_t i = size_t(row) * side + column;
            p.alpha[i] = uint8_t(std::lround(hidden * 255));
            p.grey[i] = hidden > 0 ? uint8_t(std::lround(light / hidden * 255)) : 255;
        }
    }
    return p;
}

// how far it is to what the middle of the view shows, none past the longest
float Sees(X86Context& ctx, uint32_t view, uint32_t player) {
    constexpr uint32_t kViewAt = 0xB8, kAhead = 0x144 + 8;
    constexpr float kLongest = 200;
    bones::V from{G<float>(view + kViewAt), G<float>(view + kViewAt + 4), G<float>(view + kViewAt + 8)};
    bones::V ahead{G<float>(view + kAhead), G<float>(view + kAhead + 16), G<float>(view + kAhead + 32)};
    const X86Context before = ctx;
    bones::Hit hit = bones::Ray(ctx, player, from, from + ahead * kLongest);
    ctx = before;
    return hit.met ? Apart({from.x, from.y, from.z}, {hit.at.x, hit.at.y, hit.at.z}) : -1;
}

}  // namespace

void game::CameraPanelMade(uint32_t controller, uint32_t slot) {
    constexpr uint32_t kItems = 8, kRing = 8, kPlayerIndex = 0x8DE;
    uint32_t items = R32(slot + kItems), ring = items ? R32(items + kRing * 4) : 0;
    if (!ring) return;
    MarkSharp(ring, Sharp::CameraSight);
    std::lock_guard<std::mutex> lock(g_lock);
    g_owners[ring] = uint32_t(G<int8_t>(controller + kPlayerIndex));
}

bool game::DrawCameraSight(X86Context& ctx, const SharpSprite& s) {
    constexpr uint32_t kPlayerObjects = 0x1F6654, kController = 0xBC, kZoom = 0x860;
    constexpr uint32_t kGrey = 0x6C7074, kRed = 0x7F1C18;  // the game's marks beside it are as grey
    uint32_t index = PlayerOf(s.item), view = index < kPlayers ? R32(kViews + index * 4) : 0;
    uint32_t player = view ? R32(kPlayerObjects + index * 4) : 0, controller = player ? R32(player + kController) : 0;
    if (!controller || !Opt().scope_glass) return false;
    Painter p(ctx, s.item, view, kGrey);
    if (!p.Ready()) return false;
    int unit = int(std::lround(p.Unit()));
    uint32_t side = std::max(kRingSide, std::bit_ceil(uint32_t(std::ceil(float(unit) * kRingReach * 2))));
    uint32_t& ring = g_rings[unit];
    if (!ring) ring = game::KeepOutOfSaves(MakeGreyTexture(MakeRing(float(unit), side)));
    if (!ring) return false;

    Flight& f = g_flights[index];
    constexpr float kLongest = 0.25f;  // seconds unseen, after which it is raised anew
    Track(f, index, view, player, false, kLongest);
    float now = std::chrono::duration<float>(f.last - f.began).count();
    constexpr float kLooks = 0.1f;  // seconds
    if (std::chrono::duration<float>(f.last - f.measured).count() > kLooks) {
        f.sees = Sees(ctx, view, player), f.measured = f.last;
    }

    constexpr float kOpens = 0.25f;
    float open = std::clamp(now / kOpens, 0.0f, 1.0f);
    p.Use(ring);
    Piece whole{0, 0, float(side), float(side), float(side) / 2, float(side) / 2};
    p.DrawFrom(whole, float(side), float(side), 0, 0, kGrey, 0.85f, false);
    p.UseMarks();
    p.FadeAll(open);

    DrawCompass(p, f, -0.6f);

    // the game's two columns of short lines become scales: how far it is tilted, and how far it sees
    constexpr float kColumn = 1.16f, kEnd = 0.405f, kMostTilt = 45;
    constexpr float kTicks = 1.07f, kNames = -0.48f;
    p.Text("TILT", -kTicks, kNames, 0, true, 0.75f);
    p.Text("RANGE", kTicks, kNames, 0, true, 0.75f);
    float tilt = std::clamp(f.pitch / kMostTilt, -1.0f, 1.0f);
    p.Draw(kCaretRight, -kColumn, -tilt * kEnd, 0.9f);
    p.Text(Format("%+03d", Whole(f.pitch)), -kColumn - 0.03f, -tilt * kEnd - p.Small() / 2, 1, true, 0.75f);
    if (f.sees >= 0) {
        float far = std::clamp(std::log10(std::max(f.sees, 1.0f)) / 2, 0.0f, 1.0f);  // 1 to 100 meters
        float y = kEnd - 2 * kEnd * far;
        p.Draw(kCaretRight, kColumn, y, 0.9f, true);
        p.Text(Format("%.1fM", double(f.sees)), kColumn + 0.03f, y - p.Small() / 2, -1, true, 0.75f);
    }

    constexpr float kAside = 1.13f, kRow = -0.58f;
    int tenths = int(now * 10);
    p.Colour(kRed);
    p.Draw(kLamp, -kAside + 0.01f, kRow + p.Small() / 2, std::fmod(now, 1.0f) < 0.6f ? 1.0f : 0.2f);
    p.Colour(kGrey);
    p.Text(Format("REC %02d:%02d.%d", tenths / 600, tenths / 10 % 60, tenths % 10), -kAside + 0.035f, kRow, -1);
    if (float zoom = G<float>(controller + kZoom); zoom >= 1) p.Text(Format("%.1fX", double(zoom)), kAside, kRow, 1);
    return true;
}

void game::ShowBattery(uint32_t controller, uint32_t slot, uint32_t first, Battery how) {
    constexpr uint32_t kItems = 8, kPlayerIndex = 0x8DE, kParts = 3;
    uint32_t items = R32(slot + kItems);
    for (uint32_t i = 0; items && i < kParts; i++) {
        uint32_t item = R32(items + (first + i) * 4);
        if (!item) continue;
        Sharp what = how == Battery::Drawn && !i ? Sharp::GlassesBattery : Sharp::Hidden;
        if (how != Battery::Console) {
            MarkSharp(item, what);
        } else if (SharpItem(item) == Sharp::GlassesBattery || SharpItem(item) == Sharp::Hidden) {
            ForgetSharp(item);
        }
        std::lock_guard<std::mutex> lock(g_lock);
        g_owners[item] = uint32_t(G<int8_t>(controller + kPlayerIndex));
    }
}

bool game::DrawGlassesBattery(X86Context& ctx, const SharpSprite& s) {
    constexpr uint32_t kPlayerObjects = 0x1F6654, kController = 0xBC, kCharge = 0x8B0;
    constexpr uint32_t kGrey = 0x6C7074, kAmber = 0x7F5010;
    constexpr float kFull = 1800, kLow = 0.2f;  // the game's
    uint32_t index = PlayerOf(s.item), view = index < kPlayers ? R32(kViews + index * 4) : 0;
    uint32_t player = view ? R32(kPlayerObjects + index * 4) : 0, controller = player ? R32(player + kController) : 0;
    if (!controller) return false;
    Painter p(ctx, s.item, view, kGrey);
    if (!p.Ready()) return false;
    p.UseMarks();
    float charge = std::clamp(G<float>(controller + kCharge) / kFull, 0.0f, 1.0f);
    float now = std::chrono::duration<float>(Clock::now().time_since_epoch() % std::chrono::seconds(60)).count();
    bool low = charge < kLow, dim = low && std::fmod(now, 0.5f) < 0.2f;
    constexpr int kCells = 24;
    constexpr float kApart = 0.0135f, kHigh = -0.755f;  // between the camera's frame and its compass
    constexpr float kUnderBox = 0.055f;                  // and below a message's box
    const float middle = std::max(kHigh, mission_notice::Reaches() * 2 - 1 + kUnderBox);
    float x = -kApart * float(kCells - 1) / 2, top = middle - p.Small() / 2;
    if (low) p.Colour(kAmber);
    for (int i = 0; i < kCells; i++) {
        float lit = std::clamp(charge * kCells - float(i), 0.0f, 1.0f);
        p.Draw(kCell, x + float(i) * kApart, middle, 0.2f + (dim ? 0.2f : 0.75f) * lit);
    }
    p.Text("BATTERY", x - 0.03f, top, 1, true, 0.9f);
    p.Text(Format("%d%%", int(std::ceil(charge * 100))), -x + 0.03f, top, -1, true, dim ? 0.4f : 0.9f);
    return true;
}

void game::RoninPanelMade(uint32_t controller, uint32_t slot) { MarkPanel(controller, slot, Sharp::Flight); }
void game::SamuraiPanelMade(uint32_t controller, uint32_t slot) { MarkPanel(controller, slot, Sharp::Samurai); }

bool game::DrawFlightView(X86Context& ctx, const SharpSprite& s) {
    uint32_t index = PlayerOf(s.item), view = index < kPlayers ? R32(kViews + index * 4) : 0;
    if (!view) return false;
    // the Ronin's panel has no frame of its own
    constexpr uint32_t kPlayerObjects = 0x1F6654, kController = 0xBC, kCraft = 0x808;
    uint32_t player = R32(kPlayerObjects + index * 4), controller = player ? R32(player + kController) : 0;
    uint32_t object = controller ? R32(controller + kCraft) : 0;
    if (object && G<uint8_t>(object + kObjectKind) == kRoninKind) Track(g_flights[index], index, view, object, false);
    const Flight& f = g_flights[index];
    const Look& look = kLooks[size_t(f.craft)];
    Painter p(ctx, s.item, view, look.marks);
    if (!p.Ready()) return false;
    float now = std::chrono::duration<float>(f.last - f.began).count();
    if (f.craft == Craft::Missile) {
        p.UseMarks();
        DrawMissile(p, f, now);
        DrawCompass(p, f);
        return true;
    }
    if (!g_shade) g_shade = game::KeepOutOfSaves(MakeGreyTexture(MakeShade()));
    if (g_shade) p.Use(g_shade), p.Cover(kShadeSide, look.tint);
    p.UseMarks();
    p.Tint(look.tint, look.tinted);
    // a faint band of light runs down the picture, which comes on with a flash
    constexpr float kRuns = 4, kOpens = 0.45f;  // seconds
    float sweep = std::fmod(now, kRuns) / kRuns * 2.6f - 1.3f;
    p.Band(sweep, 0.1f, 0.025f), p.Band(sweep + 0.1f, 0.004f, 0.06f);
    float open = std::clamp(now / kOpens, 0.0f, 1.0f), shut = (1 - open) * (1 - open);
    p.Tint(look.marks, 0.35f * shut);
    p.FadeAll(open);
    constexpr uint32_t kFocal = 0xF0;  // the view's, on the frame
    if (f.craft == Craft::Helicopter) {
        DrawLadder(p, f, p.Units(std::fabs(G<float>(view + kFocal))));
        p.Draw(kHover, 0, 0);
    } else if (f.craft == Craft::Ronin) {
        DrawChevrons(p, f);
        DrawRonin(p, f, now);
    } else {
        DrawChevrons(p, f);
        p.Draw(kSight, 0, 0);
    }
    DrawCompass(p, f);
    float aside = 0.6f + 0.4f * shut;
    if (f.craft == Craft::Ronin) {
        constexpr int kEndless = 1000;  // one of a mission's own has no end of them
        DrawScale(p, -aside, f.pitch, 1, -90, "ELEV", "DEG");
        if (f.rounds < kEndless) DrawScale(p, aside, float(f.rounds), 2, 0, "AMMO", "RDS");
    } else {
        DrawScale(p, -aside, f.speed, 1, 0, "SPD", "KM/H");
        DrawScale(p, aside, f.at.y, 1, -1e6f, "ALT", "M");
    }
    DrawReadouts(p, f, look.name, now);
    return true;
}

bool game::DrawFlightTarget(X86Context& ctx, const SharpSprite& s) {
    constexpr float kNear = 0.12f;
    uint32_t index = PlayerOf(s.item), view = index < kPlayers ? R32(kViews + index * 4) : 0;
    if (!view) return false;
    Painter p(ctx, s.item, view, kLooks[size_t(Craft::Missile)].marks);
    if (!p.Ready()) return false;
    const Sight& sight = SightFor(p);
    if (!sight.texture) return false;
    // the console draws this sprite at twice its size, so its middle is a whole one in. The game blinks it when the
    // missile heads for it.
    float x = p.X(s.x + s.w), y = p.Y(s.y + s.h);
    p.Use(sight.texture);
    p.DrawFrom(sight.mark, sight.wide, sight.high, x, y, kSightRed, 1, false);
    p.UseMarks();
    if (std::hypot(x, y) < kNear) p.Text("LOCK", x, y + kMarkReach + 0.01f, 0);
    return true;
}

bool game::DrawSamuraiSight(X86Context& ctx, const SharpSprite& s) {
    constexpr uint32_t kPlayerObjects = 0x1F6654, kController = 0xBC, kCharacter = 0xB8, kWeapon = 0x52, kZoom = 0x860;
    uint32_t index = PlayerOf(s.item), view = index < kPlayers ? R32(kViews + index * 4) : 0;
    uint32_t player = view ? R32(kPlayerObjects + index * 4) : 0, controller = player ? R32(player + kController) : 0;
    uint32_t character = player ? R32(player + kCharacter) : 0;
    if (!controller || !character) return false;
    constexpr uint32_t kWhite = 0x7F7F7F, kBeam = 0x2A707F, kSpent = 0x7F2A20;
    Painter p(ctx, s.item, view, kWhite);
    if (!p.Ready()) return false;
    Flight& f = g_flights[index];
    // it comes on anew each time one aims, however soon after the last
    constexpr uint32_t kAims = 0x50;  // bit 0
    constexpr float kLongest = 0.15f;
    Track(f, index, view, player, false, kLongest);
    bool aims = G<uint8_t>(character + kAims) & 1;
    if (aims && !f.aimed) f.began = f.last;
    f.aimed = aims;
    float heat = HeatOf(controller, G<uint8_t>(character + kWeapon));
    if (f.heat >= 0 && heat > f.heat) f.shot = f.last;
    f.heat = heat;
    float now = std::chrono::duration<float>(f.last - f.began).count();
    float since = std::chrono::duration<float>(f.last - f.shot).count();
    p.UseMarks();

    // the lines where the console has them, which run out from the middle as the sight comes on
    constexpr float kOpens = 0.2f, kLines = 0.733f, kHalf = 0.75f, kThick = 0.0075f;  // seconds, halves of the height
    float open = std::clamp(now / kOpens, 0.0f, 1.0f), run = 1 - (1 - open) * (1 - open);
    float half = kHalf * run;
    for (float side : {-1.0f, 1.0f}) {
        p.Bar(-half, half, side * kLines - kThick / 2, kThick, 0.85f);
        for (float s_x : {-1.0f, 1.0f}) p.Draw(kCorner, s_x * half, side * kLines, 0.85f, s_x > 0, side > 0);
    }

    // the cross: a shot drives its arms apart
    constexpr float kInner = 0.1f, kLong = 0.165f, kKicks = 0.2f, kKick = 0.025f;
    float kick = std::clamp(1 - since / kKicks, 0.0f, 1.0f), inner = kInner + kick * kKick + (1 - run) * 0.1f;
    constexpr float kLevelArm = 0.0055f, kUprightArm = 0.0075f;
    for (float side : {-1.0f, 1.0f}) {
        float from = side < 0 ? -inner - kLong : inner;
        p.Bar(from, from + kLong, -kLevelArm / 2, kLevelArm, 0.9f);
        p.Bar(-kUprightArm / 2, kUprightArm / 2, from, kLong, 0.9f);
    }
    p.Colour(kBeam);
    p.Draw(kPoint, 0, 0, 0.7f + 0.3f * kick);
    p.Colour(kWhite);

    p.FadeAll(run);
    constexpr float kEnd = 0.72f, kUnder = 0.035f;
    DrawCompass(p, f, -kLines - 0.012f);
    p.Text("SAMURAI", -kEnd, -kLines + kUnder, -1, true, 0.9f);
    p.Text(Format("%.1fX", double(G<float>(controller + kZoom))), kEnd, -kLines + kUnder, 1, true, 0.9f);

    // how warm it is, on the lower line: cells that fill from the left, red where it is about to stop
    constexpr int kCells = 50;
    constexpr float kApart = 0.0135f, kHot = 0.8f;
    float y = kLines + 0.03f, x = -kApart * float(kCells - 1) / 2;
    bool dim = heat >= kHot && std::fmod(now, 0.5f) < 0.2f;
    p.Text("HEAT", -kEnd, kLines - kUnder - p.Small(), -1, true, 0.9f);
    p.Text(Format("%d%%", int(heat * 100 + 0.01f)), kEnd, kLines - kUnder - p.Small(), 1, true, dim ? 0.4f : 0.9f);
    for (int i = 0; i < kCells; i++) {
        float lit = std::clamp(heat * kCells - float(i), 0.0f, 1.0f);
        p.Colour(float(i) >= kHot * kCells ? kSpent : kBeam);
        p.Draw(kCell, x + float(i) * kApart, y, 0.25f + 0.75f * lit);
    }
    return true;
}
