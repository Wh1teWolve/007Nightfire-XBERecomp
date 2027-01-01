#include "driving/vehicle_hud.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <string>
#include <utility>

#include "common/achievements.h"
#include "common/aspect.h"
#include "common/guest_call.h"
#include "common/notice_pictures.h"
#include "common/options.h"
#include "common/save_keep.h"
#include "common/translations.h"
#include "core/log.h"
#include "driving/fpsfixes/frame_rate.h"
#include "driving/picture.h"
#include "driving/weapon_icons.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using driving::In;
using driving::kIconHigh;
using driving::Picture;
using game::Bits;
using game::CallThis;
using kernel::G;
using kernel::R32;

constexpr uint32_t kHud = 0x23F44C;  // pointer
constexpr uint32_t kHudRenderer = 0x18;
constexpr uint32_t kAmmoText = 0x28;  // the ammo's text object, whose font the texts here take
constexpr uint32_t kHidden[] = {0x410, 0x454};  // bytes: the health ring is not drawn
constexpr uint32_t kSubtitles = 0xE3180;        // the subtitle box, which also hides the ring while it has a line
constexpr uint32_t kSubtitleLine = 0x2C;

constexpr uint32_t kPlayer = 0x239220;         // pointer
constexpr uint32_t kPlayerCamera = 0x47C;      // what the player steers by its camera: a torpedo
constexpr uint32_t kPlayerInTurret = 0x478;    // byte
constexpr uint32_t kPlayerVehicle = 0x234E40;  // a pointer to its object's
constexpr uint32_t kUpdateSeconds = 0x234E30;  // float

// an object's body, 0xB2700 in a vehicle and 0xB2730 in what is fired
constexpr uint32_t kBodies = 0x233FF0;
constexpr uint32_t kVehicleBody = 0xB2700;
constexpr uint32_t kFiredBody = 0xB2730;
constexpr uint32_t kObjectBody = 0x4A;  // int16, its number
constexpr uint32_t kBodyAt = 0x10;
constexpr uint32_t kBodyVelocity = 0x20;  // meters a second
constexpr uint32_t kVehicleMatrix = 0x5C;  // pointer, its rows right, up and ahead
constexpr uint32_t kMatrixAhead = 0x20;

constexpr uint32_t kCream = 0x23F4CC;   // the HUD's colours
constexpr uint32_t kShadow = 0x23F4DC;

struct Vec {
    float x = 0, y = 0, z = 0;
};
Vec VecAt(uint32_t at) { return {G<float>(at), G<float>(at + 4), G<float>(at + 8)}; }
float Length(const Vec& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

constexpr float kDegrees = 57.29578f;
float Wrap(float degrees) { return degrees - 360 * std::floor(degrees / 360); }
// Right of a way ahead is (ahead.z, -ahead.x) on x and z. The missions' maps have no north of their own: it is -z here.
float Heading(const Vec& v) { return Wrap(std::atan2(-v.x, -v.z) * kDegrees); }

struct Body {
    Vec at, velocity;
    uint32_t record = 0;
};

Body BodyOf(X86Context& ctx, uint32_t object, uint32_t get) {
    Body body;
    body.record = CallThis(ctx, get, kBodies, {uint32_t(int32_t(G<int16_t>(object + kObjectBody)))});
    if (body.record) body.at = VecAt(body.record + kBodyAt), body.velocity = VecAt(body.record + kBodyVelocity);
    return body;
}

uint32_t PlayerVehicle() {
    uint32_t holder = R32(kPlayerVehicle);
    return holder ? R32(holder) : 0;
}

float PopFloat(X86Context& ctx) {
    float value = float(X87_ST(0));
    x87_pop(ctx);
    return value;
}

// guest memory of ours: the corners and the texture's places of a quad, the texts
constexpr uint32_t kCorners = 0, kPlaces = 0x40, kTexts = 0x80;
constexpr uint32_t kTextSize = 32, kTextCount = 32;

uint32_t Scratch() {
    static const uint32_t at = mem::AllocSystem(kTexts + kTextSize * kTextCount);
    return at;
}

// what is drawn eased, since a number that changes each frame can't be read
struct Eased {
    uint32_t object = 0;
    uint32_t at = 0;
    float value = 0;
};
Eased g_speed, g_torpedo_speed;

struct Flight {
    uint32_t object = 0;
    int32_t ticks = 0;  // it had at first
};
Flight g_flight;

// the jeep's machine gun: its belt moves on by a round each time it fires
struct Belt {
    int32_t fired = 0;  // tick
    uint32_t at = 0;
    float behind = 0;  // rounds the belt has still to move
};
Belt g_belt;

// the most missiles or torpedoes a vehicle has had, which its racks hold
struct Racks {
    uint32_t object = 0;
    uint32_t at = 0;
    int most[32] = {};  // of each weapon
};
Racks g_racks;
save::Keep g_keep{g_belt, g_racks, g_speed, g_torpedo_speed, g_flight};

// How deep a place is in the one mission under water. Its map has the sea's surface over its start and, far lower, over
// the coast at its end, and caves between them, where the surface counted from goes from one to the other.
float Depth(const Vec& at) {
    constexpr float kStartSurface = 113.8f, kEndSurface = -79.1f;
    constexpr float kCavesFrom = 900, kCavesTo = 2750;  // x
    float part = std::clamp((at.x - kCavesFrom) / (kCavesTo - kCavesFrom), 0.0f, 1.0f);
    return std::max(std::lerp(kStartSurface, kEndSurface, part) - at.y, 0.0f);
}

float Ease(Eased& eased, uint32_t object, float value) {
    constexpr float kRate = 7;  // a second
    float part = 1 - std::exp(-kRate * G<float>(kUpdateSeconds));
    uint32_t now = driving::UpdateCount();
    if (eased.object != object) eased = {object, now, value};
    for (uint32_t i = std::min(now - eased.at, 60u); i; i--) eased.value += (value - eased.value) * part;
    eased.at = now;
    return eased.value;
}

// the pictures everything here is drawn with
enum Shape { kLine, kDot, kDisc, kBeam, kArrow };

constexpr float kLineTexels = 8;  // a line lies across the middle half of its picture

Picture MakeShape(Shape shape, int size) {
    float k = float(size);
    return driving::MakePicture(shape == kLine ? kLineTexels : k, shape == kLine ? kLineTexels : k, [&](float u, float v) {
        float x = u - 0.5f, y = v - 0.5f, r = std::hypot(x, y);
        switch (shape) {
            case kLine: return std::fabs(y) < 0.25f ? 1.0f : 0.0f;
            case kDot:
            case kDisc: return In((0.49f - r) * k);
            case kBeam: {  // a quarter ahead, brighter away from the player
                constexpr float kEighth = 0.7853982f, kFrom = 0.06f, kTo = 0.475f;
                float within = std::min(In((kEighth - std::fabs(std::atan2(x, -y))) * r * k), In((kTo - r) * k));
                return r > kFrom ? r / kTo * within : 0.0f;
            }
            default: {  // notched at its back
                float side = (y + 0.45f) * 0.36f / 0.9f - std::fabs(x);
                float back = 0.45f - y - (0.36f - std::fabs(x)) * 0.6f;
                return std::min(In(side * k), In(back * k));
            }
        }
    });
}

const Picture& ShapeFor(Shape shape, int size) {
    static std::map<std::pair<int, int>, Picture> made;
    auto [it, fresh] = made.try_emplace({shape, size});
    if (fresh) it->second = MakeShape(shape, size);
    return it->second;
}

struct Point {
    float x, y;
};

// Places and lengths are of a screen 1920 by 1080, whose sides are the HUD's box's. One of another shape keeps the
// lengths and measures places from the side or the middle that is given as anchor.
class Pen {
public:
    Pen(X86Context& ctx, float anchor)
        : ctx_(ctx), hud_(R32(kHud)), renderer_(R32(hud_ + kHudRenderer)), anchor_(anchor) {
        pixel_ = 1 / (driving::ScreenScale() * kDown);
        sheet_ = R32(renderer_ + driving::kRendererSheets);
        ready_ = sheet_ && R32(sheet_ + driving::kReferenceTo);
        Flush();
    }
    ~Pen() { Flush(); }
    Pen(const Pen&) = delete;
    Pen& operator=(const Pen&) = delete;

    void Line(Point a, Point b, float width, uint32_t colour) {
        float dx = b.x - a.x, dy = b.y - a.y, length = std::hypot(dx, dy);
        if (length <= 0) return;
        // the picture's middle half is the line, and its edges fade over a pixel
        float half = std::max(width, 1.2f * pixel_) / 2 + 0.5f * pixel_;
        float nx = -dy / length, ny = dx / length;
        Strip({a.x + nx * half, a.y + ny * half}, {a.x - nx * half, a.y - ny * half}, {b.x + nx * half, b.y + ny * half},
              {b.x - nx * half, b.y - ny * half}, half, colour);
    }

    // part of a ring, its angles in degrees clockwise from the top
    void Arc(Point middle, float radius, float from, float to, float width, uint32_t colour) {
        float half = std::max(width, 1.2f * pixel_) / 2 + 0.5f * pixel_;
        int steps = std::max(int(std::ceil((to - from) / 5)), 1);
        auto at = [&](int i, float r) { return Around(middle, r, from + (to - from) * float(i) / float(steps)); };
        for (int i = 0; i < steps; i++) {
            Strip(at(i, radius + half), at(i, radius - half), at(i + 1, radius + half), at(i + 1, radius - half), half, colour);
        }
    }

    // a place on the HUD's frame, as the game's images are drawn at
    Point FromFrame(float x, float y) const {
        return {game::Wide() ? 960 + (x - 320) / kDown : anchor_ + (x - anchor_ / 3) / kDown, y / kDown};
    }
    static float FromFrame(float length) { return length / kDown; }

    static Point Around(Point middle, float radius, float degrees) {
        float a = degrees / kDegrees;
        return {middle.x + radius * std::sin(a), middle.y - radius * std::cos(a)};
    }

    void Draw(Shape shape, Point middle, float size, uint32_t colour) {
        float h = size / 2;
        const Picture& picture = ShapeFor(shape, std::max(int(std::lround(size / pixel_)), 4));
        Quad(picture, {middle.x - h, middle.y - h}, {middle.x + h, middle.y - h}, {middle.x - h, middle.y + h},
             {middle.x + h, middle.y + h}, 0, 1, colour);
    }

    // in the HUD's font, whose ammo is at scale 1; side -1: it begins at x, 0: its middle is there, 1: it ends there
    void Text(const std::string& text, Point at, int side, float scale, float alpha = 1) {
        constexpr uint32_t kText = 0xD98D0;     // thiscall on the HUD (object, x, y, shadow, colour, scale, text)
        constexpr uint32_t kSetFont = 0xD6EB0, kSetScale = 0xD61E0, kMeasure = 0xD5AD0;  // on the renderer
        static uint32_t next = 0;
        uint32_t words = Scratch() + kTexts + next++ % kTextCount * kTextSize;
        size_t length = std::min<size_t>(text.size(), kTextSize - 1);
        std::memcpy(kernel::HostPtr(words), text.data(), length);
        G<char>(words + uint32_t(length)) = 0;
        uint32_t object = R32(hud_ + kAmmoText);
        float x = Across(at.x), y = at.y * kDown;
        // what 0xD6520 makes of a place on a narrow screen
        if (!game::Wide()) x = (x - 32) / 0.9f, y = (y - 34) / 0.9f, scale /= 0.9f;
        CallThis(ctx_, kSetFont, renderer_, {object});
        CallThis(ctx_, kSetScale, renderer_, {Bits(scale), Bits(scale)});
        CallThis(ctx_, kMeasure, renderer_, {words});
        float wide = PopFloat(ctx_);
        x -= side < 0 ? 0 : side ? wide : wide / 2;
        CallThis(ctx_, kText, hud_,
                 {object, Bits(x), Bits(y), Faded(R32(kShadow), alpha), Faded(R32(kCream), alpha), Bits(scale), words});
    }

    // how wide it is drawn at scale 1
    float Width(const std::string& text) {
        constexpr uint32_t kSetFont = 0xD6EB0, kSetScale = 0xD61E0, kMeasure = 0xD5AD0;  // on the renderer
        uint32_t words = Scratch() + kTexts;
        size_t length = std::min<size_t>(text.size(), kTextSize - 1);
        std::memcpy(kernel::HostPtr(words), text.data(), length);
        G<char>(words + uint32_t(length)) = 0;
        CallThis(ctx_, kSetFont, renderer_, {R32(hud_ + kAmmoText)});
        CallThis(ctx_, kSetScale, renderer_, {Bits(1), Bits(1)});
        CallThis(ctx_, kMeasure, renderer_, {words});
        return PopFloat(ctx_) / kDown;
    }

    // with round corners
    void Panel(Point at, float wide, float high, uint32_t colour) {
        constexpr float kRound = 10;
        static std::map<std::pair<int, int>, Picture> made;
        auto [it, fresh] = made.try_emplace({int(std::lround(wide / pixel_)), int(std::lround(high / pixel_))});
        if (fresh) {
            it->second = driving::MakePicture(wide / pixel_, high / pixel_, [&](float u, float v) {
                float x = std::fabs(u - 0.5f) * wide - wide / 2 + kRound, y = std::fabs(v - 0.5f) * high - high / 2 + kRound;
                float out = std::hypot(std::max(x, 0.0f), std::max(y, 0.0f)) + std::min(std::max(x, y), 0.0f);
                return In((kRound - out) / pixel_ - 0.5f);
            });
        }
        float right = at.x + wide, low = at.y + high;
        Quad(it->second, at, {right, at.y}, {at.x, low}, {right, low}, 0, 1, colour);
    }

    // where a text of the game's that ends at its object's place begins, and the middle of its capitals
    Point Beginning(uint32_t object, uint32_t words) {
        constexpr uint32_t kSetFont = 0xD6EB0, kSetScale = 0xD61E0, kMeasure = 0xD5AD0;  // on the renderer
        constexpr float kCapitals = 29;  // from the place down to their middle
        CallThis(ctx_, kSetFont, renderer_, {object});
        CallThis(ctx_, kSetScale, renderer_, {Bits(1), Bits(1)});
        CallThis(ctx_, kMeasure, renderer_, {words});
        float x = G<float>(object) - PopFloat(ctx_), y = G<float>(object + 4);
        if (!game::Wide()) x = x * 0.9f + 32, y = y * 0.9f + 34;
        return {(x - (game::Wide() ? 320 : anchor_ / 3)) / kDown + (game::Wide() ? 960 : anchor_), y / kDown + kCapitals};
    }

    // a picture of colours, as it is
    void Coloured(const Picture& picture, Point at, float side, float alpha) {
        Quad(picture, at, {at.x + side, at.y}, {at.x, at.y + side}, {at.x + side, at.y + side}, 0, 1, Faded(0xFFFFFFFF, alpha));
    }

    // its right side's middle
    void Icon(uint32_t weapon, Point right, uint32_t colour) {
        constexpr float kSize = 1.25f;  // of the lengths it is drawn in
        float wide = driving::IconWidth(weapon) * kSize, high = kIconHigh * kSize;
        if (wide <= 0) return;
        static std::map<std::pair<uint32_t, int>, Picture> made;
        auto [it, fresh] = made.try_emplace({weapon, int(std::lround(high / pixel_))});
        if (fresh) {
            float side = pixel_ / kSize;
            it->second = driving::MakePicture(wide / pixel_, high / pixel_, [&](float u, float v) {
                return driving::IconAt(weapon, u * wide / kSize, v * kIconHigh, side);
            });
        }
        float left = right.x - wide, top = right.y - high / 2, low = top + high;
        Quad(it->second, {left, top}, {right.x, top}, {left, low}, {right.x, low}, 0, 1, colour);
    }

    static uint32_t Faded(uint32_t colour, float alpha) {
        float a = float(colour >> 24) * std::clamp(alpha, 0.0f, 1.0f);
        return uint32_t(std::lround(a)) << 24 | (colour & 0xFFFFFF);
    }

private:
    static constexpr float kDown = 480.0f / 1080;

    // the frame's 640 are the middle of a wide screen
    float Across(float x) const { return game::Wide() ? 320 + (x - 960) * kDown : anchor_ / 3 + (x - anchor_) * kDown; }

    void Flush() { CallThis(ctx_, 0xD6DA0, renderer_); }  // what is queued, then the state for more

    void Strip(Point a, Point b, Point c, Point d, float half, uint32_t colour) {
        // the fade at the line's edge is a texel wide there, at a quarter and three quarters of the picture
        float reach = 0.25f + 0.5f * (1 / kLineTexels);
        Quad(ShapeFor(kLine, 0), a, b, c, d, 0.5f - reach, 0.5f + reach, colour, true);
    }

    // corners a b over c d as a strip; the picture's top at from and its bottom at to, or turned, from a to b
    void Quad(const Picture& picture, Point a, Point b, Point c, Point d, float from, float to, uint32_t colour, bool turned = false) {
        constexpr uint32_t kQueueQuad = 0x76330;  // cdecl (four corners, colour, the texture's places, its reference)
        constexpr uint32_t kDepth = 0x1C3E28;
        if (!ready_ || !picture.reference || !(colour >> 24)) return;
        driving::ReferLike(picture, sheet_);
        uint32_t corners = Scratch() + kCorners, places = Scratch() + kPlaces;
        const Point points[] = {a, b, c, d};
        for (uint32_t i = 0; i < 4; i++) {
            float u = i & 1 ? 1.0f : 0.0f, v = i & 2 ? to : from;
            if (turned) u = 0.5f, v = i & 1 ? to : from;
            const float corner[] = {Across(points[i].x), points[i].y * kDown, G<float>(kDepth), 1};
            const float place[] = {u, v, 1, 1};
            std::memcpy(kernel::HostPtr(corners + i * 16), corner, 16);
            std::memcpy(kernel::HostPtr(places + i * 16), place, 16);
        }
        kernel::CallGuest(ctx_, kQueueQuad, {corners, corners + 16, corners + 32, corners + 48, colour, places, picture.reference});
    }

    X86Context& ctx_;
    uint32_t hud_, renderer_, sheet_;
    float anchor_, pixel_;
    bool ready_;
};

constexpr float kLeft = 0, kMiddle = 960, kRight = 1920;

bool Shown(X86Context& ctx) {
    uint32_t hud = R32(kHud);
    if (!hud || !R32(kPlayer) || !PlayerVehicle()) return false;
    for (uint32_t hidden : kHidden) {
        if (G<uint8_t>(hud + hidden)) return false;
    }
    return !R32(kernel::CallGuest(ctx, kSubtitles, {}) + kSubtitleLine);
}

std::string Number(float v) { return std::to_string(std::lround(v)); }

// 1 in the middle of a scale, none at its end
float Fade(float at, float end) { return std::clamp((1 - std::fabs(at) / end) * 2.5f, 0.0f, 1.0f); }

constexpr float kSmall = 0.6f;  // the readouts' text

std::string Bearing(int degrees) {
    char text[8];
    std::snprintf(text, sizeof text, "%03d", (degrees % 360 + 360) % 360);
    return text;
}
std::string Signed(int degrees) { return (degrees > 0 ? "+" : "") + std::to_string(degrees); }

// A scale of degrees that slides past its middle: a mark each 3 and a number each 15, with room for the reading. A
// place is for (how far along, how far out), out from 44 to 58 for a mark and 0 for a number.
template <class Place>
void DrawScale(Pen& pen, float value, int most, uint32_t colour, Place place, std::string (*name)(int)) {
    constexpr float kDegree = 16.0f / 3, kHalf = 250, kClear = 55;
    for (int mark = int(std::ceil((value - kHalf / kDegree) / 3)); float(mark * 3) <= value + kHalf / kDegree; mark++) {
        int degrees = mark * 3;
        if (std::abs(degrees) > most) continue;
        float off = (float(degrees) - value) * kDegree, fade = Fade(off, kHalf);
        bool named = mark % 5 == 0;
        pen.Line(place(off, named ? 44.0f : 51.0f), place(off, 58), 2, Pen::Faded(colour, 0.86f * fade));
        if (named && std::fabs(off) > kClear) pen.Text(name(degrees), place(off, 0), 0, kSmall * 0.85f, 0.65f * fade);
    }
}

constexpr uint32_t kWeaponId = 0x8;  // of a weapon's record: its name's text

uint32_t ChosenWeapon() {
    constexpr uint32_t kWeapons = 0x23923C;  // pointer
    constexpr uint32_t kChosen = 0x4, kRecords = 0x10, kRecordSize = 0x54;
    uint32_t weapons = R32(kWeapons), records = weapons ? R32(weapons + kRecords) : 0;
    return records ? records + R32(weapons + kChosen) * kRecordSize : 0;
}

bool JeepShown(X86Context& ctx) {
    constexpr uint32_t kMission = 0x244084;  // its name
    constexpr char kJeepMission[] = "junglea_mis13a";
    return game::Opt().jeep_readouts && !std::memcmp(kernel::HostPtr(kMission), kJeepMission, sizeof kJeepMission) && Shown(ctx);
}

constexpr float kKnots = 1.943844f, kKmh = 3.6f;  // of a meter a second
constexpr uint32_t kPale = 0xFFCDD8E4;             // the submarine's aiming ring's

}  // namespace

namespace {

// The health ring's border (healthBorder), as it was drawn last: a quarter of a ring whose middle is its cell's upper left
// corner, drawn four times about a place cut to a whole unit of the frame, each turned out from there. The draw leaves out
// half a texel at each side of the cell, so each quarter's middle is half a texel in from that place, toward the quarter
// across from it: the four are not of one circle.
struct Border {
    bool seen = false;
    float x = 0, y = 0;            // on the frame
    float w = 0, h = 0;            // a quarter's, on the frame
    float in_x = 0, in_y = 0;      // how far in each quarter's middle is
    float texel = 0;               // on the frame
};
Border g_border;

}  // namespace

void driving::NoteImage(uint32_t renderer, uint32_t image, int32_t x, int32_t y) {
    constexpr uint32_t kHealthBorder = 0x68;  // the HUD's, a layout drawn as an image
    constexpr uint32_t kImageLeft = 0x30;     // then its right, top and bottom, of the sheet
    constexpr uint32_t kImageWidth = 0x40;    // then its height, on the frame
    constexpr uint32_t kImageMirror = 0x5C;   // 1 also to the left, 2 also above
    constexpr uint32_t kRendererScale = 0x80;
    constexpr float kImageInset = 1.0f / 512;  // 0x193E34: what the draw leaves out of each side
    constexpr float kSheet = 256;
    uint32_t hud = R32(kHud);
    if (!hud || !image || R32(hud + kHealthBorder) != image) return;
    float u = G<float>(image + kImageLeft + 4) - G<float>(image + kImageLeft) - 2 * kImageInset;
    float v = G<float>(image + kImageLeft + 12) - G<float>(image + kImageLeft + 8) - 2 * kImageInset;
    float w = G<float>(image + kImageWidth) * G<float>(renderer + kRendererScale);
    float h = G<float>(image + kImageWidth + 4) * G<float>(renderer + kRendererScale + 4);
    if (!(u > 0) || !(v > 0) || !(w > 0) || !(h > 0) || (R32(image + kImageMirror) & 3) != 3) return;
    g_border = {true, float(x), float(y), w, h, kImageInset * w / u, kImageInset * h / v, (w / u + h / v) / 2 / kSheet};
}

// The health ring's picture has a soft edge: a thin sharp one is drawn round it, in the colour the game gives the ring
// for what is left of the vehicle (0xD81D0 picks it the same way), faded with it. It follows each quarter of the picture.
void driving::DrawHealthRim(X86Context& ctx) {
    constexpr uint32_t kHealth = 0x49C, kMost = 0x4A0;     // the player's, floats
    constexpr uint32_t kColours = 0x23F4B4;                // ARGB: the least left, some, much
    constexpr uint32_t kSome = 0x18A4C0, kMuch = 0x189EB0;  // floats, of what is left over the most
    constexpr uint32_t kNone = 0x189DEC;
    constexpr uint32_t kSteady = 0x431, kShowing = 0x2D0, kFading = 0x2D4, kFadeLength = 0x19FE9C;  // the HUD's
    // as thin as the one round the wheel on foot (a fiftieth of its radius), on the middle of the picture's ring, which is
    // from 40.4 to 42.6 texels out (sharp_art.cpp DrawMeterRing)
    constexpr float kRimTexels = 41.5f, kWidth = 1.9f, kLighter = 1.15f, kOpaque = 0.88f;
    Border border = g_border;
    g_border.seen = false;
    uint32_t hud = R32(kHud), player = R32(kPlayer);
    if (!border.seen || !hud || !player || !Shown(ctx)) return;
    float most = G<float>(player + kMost), none = G<float>(kNone);
    float part = most > 0 ? G<float>(player + kHealth) / most : 0;
    float fade = 1;
    if (!G<uint8_t>(hud + kSteady) && !(G<float>(hud + kShowing) > none))
        fade = G<float>(hud + kFading) <= none ? 0 : G<float>(hud + kFading) / G<float>(kFadeLength);
    if (fade <= 0) return;
    uint32_t pick = part > G<float>(kMuch) ? 2 : part > G<float>(kSome) ? 1 : 0;
    uint32_t colour = R32(kColours + pick * 4);
    auto lit = [&](int shift) { return uint32_t(std::min(255.0f, float((colour >> shift) & 0xFF) * kLighter)) << shift; };
    float alpha = float(colour >> 24) * kOpaque * std::min(fade, 1.0f);
    Pen pen(ctx, kLeft);
    float radius = Pen::FromFrame(kRimTexels * border.texel);
    // each quarter from where it meets the next, at the frame's lines through the place
    float end = radius > 0 ? std::asin(std::clamp(Pen::FromFrame(std::max(border.in_x, border.in_y)) / radius, 0.0f, 1.0f)) * kDegrees : 0;
    for (int quarter = 0; quarter < 4; quarter++) {  // clockwise from the top right
        bool right = quarter < 2, below = quarter == 1 || quarter == 2;
        Point middle = pen.FromFrame(border.x + (right ? -border.in_x : border.in_x), border.y + (below ? -border.in_y : border.in_y));
        float from = float(quarter) * 90;
        pen.Arc(middle, radius, from + end, from + 90 - end, kWidth, uint32_t(std::lround(alpha)) << 24 | lit(16) | lit(8) | lit(0));
    }
}

void driving::DrawSpeed(X86Context& ctx) {
    if (!game::Opt().speedometer || !Shown(ctx) || G<uint8_t>(R32(kPlayer) + kPlayerInTurret)) return;
    uint32_t vehicle = PlayerVehicle();
    Body body = BodyOf(ctx, vehicle, kVehicleBody);
    bool sub = PlayerInSub();
    float speed = Ease(g_speed, vehicle, Length(body.velocity)) * (sub ? kKnots : kKmh);
    Pen pen(ctx, kLeft);
    pen.Text(Number(speed), {338, 889}, -1, 1);
    pen.Text(sub ? "knots" : "km/h", {339, 938}, -1, 0.65f);
}

void driving::DrawRadar(X86Context& ctx) {
    constexpr uint32_t kTargets = 0x23E1B0, kTargetList = 0x2C;  // a list of those that can be aimed at
    constexpr uint32_t kTargetKind = 0x34, kPlain = 0;           // a place alone
    constexpr uint32_t kTargetOn = 0x40;                         // byte: 0 once it is destroyed
    constexpr uint32_t kObjective = 0xB6C70, kObjectiveShown = 0xB6D40;  // thiscall on the player (0)
    constexpr float kReach = 150, kRadius = 92, kRimRoom = 8;            // meters, and lengths on the screen
    constexpr Point kAt = {1705, 185};
    constexpr uint32_t kGold = 0xDEA054, kRed = 0xFFFF5252, kGreen = 0xFF78EB6E, kEdge = 0xD0141414;
    if (!game::Opt().vehicle_radar || PlayerInSub() || !Shown(ctx) || G<uint8_t>(R32(kPlayer) + kPlayerInTurret)) return;
    Body body = BodyOf(ctx, PlayerVehicle(), kVehicleBody);
    uint32_t matrix = body.record ? R32(body.record + kVehicleMatrix) : 0;
    if (!matrix) return;
    Vec ahead = VecAt(matrix + kMatrixAhead);
    float flat = std::hypot(ahead.x, ahead.z);
    if (flat < 0.01f) return;
    ahead.x /= flat, ahead.z /= flat;
    Pen pen(ctx, kRight);
    auto gold = [](int alpha) { return uint32_t(alpha) << 24 | kGold; };
    pen.Draw(kDisc, kAt, kRadius * 2, 0x700A0A0C);
    pen.Draw(kBeam, kAt, kRadius * 2, gold(84));
    for (float part : {0.33f, 0.66f}) pen.Arc(kAt, kRadius * part, 0, 360, 1.4f, gold(97));
    pen.Arc(kAt, kRadius - 1, 0, 360, 2, gold(240));
    const float turn = std::atan2(-ahead.x, ahead.z) * kDegrees;  // the marks stay with the world as the car turns
    for (int i = 0; i < 48; i++) {
        bool major = i % 6 == 0;
        float angle = float(i) * 7.5f + turn;
        pen.Line(Pen::Around(kAt, kRadius * (major ? 0.9f : 0.955f), angle), Pen::Around(kAt, kRadius - 1, angle), 1.4f,
                 gold(major ? 230 : 115));
    }
    auto dot = [&](const Vec& at, uint32_t colour, bool far) {
        float dx = at.x - body.at.x, dz = at.z - body.at.z, away = std::hypot(dx, dz);
        if (away > kReach && !far) return;
        float scale = (kRadius - kRimRoom) / std::max(away, kReach);
        float up = (dx * ahead.x + dz * ahead.z) * scale, right = (dx * ahead.z - dz * ahead.x) * scale;
        Point place{kAt.x + right, kAt.y - up};
        pen.Draw(kDot, place, 13, kEdge);
        pen.Draw(kDot, place, 10, colour);
    };
    // circular, its head without an entry
    uint32_t list = R32(kTargets + kTargetList), head = list ? R32(list + 4) : 0;
    constexpr int kMost = 256;
    uint32_t node = head ? R32(head) : 0;
    for (int i = 0; node && node != head && i < kMost; i++, node = R32(node)) {
        uint32_t target = R32(node + 8);
        if (target && R32(target + kTargetKind) != kPlain && G<uint8_t>(target + kTargetOn)) dot(VecAt(target), kRed, false);
    }
    uint32_t player = R32(kPlayer), objective = CallThis(ctx, kObjective, player, {0});
    if (objective && (CallThis(ctx, kObjectiveShown, player, {0}) & 0xFF)) dot(VecAt(objective), kGreen, true);
    pen.Draw(kArrow, kAt, 19, 0xFFFFF0A8);
}

// Marks round the two arcs on the right of the aiming ring, which stay in place while the circle between them moves. They
// turn past the reader on the right as the submarine rises and sinks.
void driving::DrawDepth(X86Context& ctx) {
    // the two arcs on the right are of a circle about this, 164 from it, and end 35 degrees off level
    constexpr Point middle = {1021.5f, 539.5f};
    constexpr float kRadius = 183, kSpan = 35, kMark = 3;  // degrees a meter
    if (!game::Opt().dive_readouts || !PlayerInSub() || !Shown(ctx) || R32(R32(kPlayer) + kPlayerCamera)) return;
    float depth = Depth(BodyOf(ctx, PlayerVehicle(), kVehicleBody).at);
    Pen pen(ctx, kMiddle);
    for (int mark = int(std::ceil(depth - kSpan / kMark)); float(mark) <= depth + kSpan / kMark; mark++) {
        if (mark < 0) continue;
        float off = (float(mark) - depth) * kMark, angle = 90 + off;
        pen.Line(Pen::Around(middle, kRadius, angle), Pen::Around(middle, kRadius + (mark % 5 ? 8.0f : 16.0f), angle), 2,
                 Pen::Faded(kPale, 0.75f * Fade(off, kSpan)));
    }
    pen.Arc(middle, kRadius, 90 - kSpan, 90 + kSpan, 1.5f, Pen::Faded(kPale, 0.35f));
    pen.Text(Number(depth) + " m", {middle.x + kRadius + 26, middle.y - 14}, -1, 0.6f);
}

void driving::DrawJeepCompass(X86Context& ctx) {
    if (!JeepShown(ctx)) return;
    Body body = BodyOf(ctx, PlayerVehicle(), kVehicleBody);
    uint32_t matrix = body.record ? R32(body.record + kVehicleMatrix) : 0;
    if (!matrix) return;
    float heading = Heading(VecAt(matrix + kMatrixAhead));
    Pen pen(ctx, kMiddle);
    constexpr float kTop = 52, kTextTop = 76;
    auto place = [&](float off, float out) { return Point{960 + off, out > 0 ? kTop + 58 - out : kTextTop}; };
    DrawScale(pen, heading, 1000, R32(kCream), place, Bearing);
    pen.Text(Bearing(int(std::lround(heading))), place(0, 0), 0, kSmall);
}

// Left of the weapon's name.
void driving::DrawWeaponIcon(X86Context& ctx) {
    constexpr uint32_t kName = 0x24;        // of the HUD: the name's text object
    constexpr uint32_t kTextOf = 0xE3AF0;   // cdecl (a text's number)
    constexpr float kRoom = 18, kShade = 2;
    if (!game::Opt().vehicle_weapon_icons || !Shown(ctx)) return;
    uint32_t record = ChosenWeapon();
    if (!record || IconWidth(R32(record)) <= 0) return;
    uint32_t words = kernel::CallGuest(ctx, kTextOf, {R32(record + kWeaponId)});
    if (!words) return;
    Pen pen(ctx, kRight);
    Point at = pen.Beginning(R32(R32(kHud) + kName), words);
    at.x -= kRoom;
    pen.Icon(R32(record), {at.x + kShade, at.y + kShade}, R32(kShadow));
    pen.Icon(R32(record), at, R32(kCream));
}

// Over the weapon's ammo, or its name when that has no end: the missiles or torpedoes left, half of them in the rack on each side and those loaded brighter, or the
// machine gun's belt, which has no end.
void driving::DrawVehicleAmmo(X86Context& ctx) {
    // of a record; the ticks it last fired at are one for each barrel
    constexpr uint32_t kLeft = 0x18, kLoaded = 0x1C, kFired = 0x24, kBarrels = 4;
    constexpr uint32_t kMachineGun = 0, kMissile = 2, kTorpedo = 21, kRemoteTorpedo = 22;  // in the game's table
    constexpr float kEnd = 1786, kHigh = 17;
    if (!game::Opt().vehicle_ammo || !Shown(ctx) || G<uint8_t>(R32(kPlayer) + kPlayerInTurret)) return;
    uint32_t record = ChosenWeapon();
    if (!record) return;
    uint32_t weapon = R32(record);
    bool racks = weapon == kMissile || weapon == kTorpedo || weapon == kRemoteTorpedo;
    uint32_t cream = R32(kCream);
    Pen pen(ctx, kRight);
    const float top = racks ? 862.0f : 907.0f;
    if (racks) {
        constexpr float kPitch = 9, kGap = 16;
        int left = std::clamp(G<int32_t>(record + kLeft), 0, 40), loaded = G<int32_t>(record + kLoaded);
        uint32_t vehicle = PlayerVehicle(), now = UpdateCount();
        if (g_racks.object != vehicle || now < g_racks.at) g_racks = {vehicle, now};
        g_racks.at = now;
        int& most = g_racks.most[weapon];
        most = std::max(most, left);
        int rack = (most + 1) / 2;
        float middle = kEnd - float(rack) * kPitch - kGap / 2;
        for (int side = 0; side < 2; side++) {
            int has = (left + 1 - side) / 2, ready = (std::min(loaded, left) + 1 - side) / 2;
            for (int i = 0; i < rack; i++) {  // out from the middle
                float x = middle + (side ? 1.0f : -1.0f) * (kGap / 2 + (float(i) + 0.5f) * kPitch);
                float alpha = i < ready ? 1.0f : i < has ? 0.62f : 0.2f;
                pen.Line({x, top + 3}, {x, top + kHigh}, 4, Pen::Faded(cream, alpha));
                pen.Line({x, top}, {x, top + 3}, 2, Pen::Faded(cream, alpha));
            }
        }
    } else if (weapon == kMachineGun) {
        constexpr int kRounds = 18;
        constexpr float kPitch = 11, kRate = 25;  // a second
        int32_t fired = G<int32_t>(record + kFired);
        for (uint32_t i = 1; i < kBarrels; i++) fired = std::max(fired, G<int32_t>(record + kFired + i * 4));
        if (fired != g_belt.fired) g_belt.behind = 1, g_belt.fired = fired;
        uint32_t now = UpdateCount();
        g_belt.behind *= std::exp(-kRate * G<float>(kUpdateSeconds) * float(std::min(now - g_belt.at, 60u)));
        g_belt.at = now;
        for (int i = 0; i <= kRounds; i++) {
            float along = float(i) - g_belt.behind;  // from its far end to the gun
            float alpha = 0.8f * std::clamp(along / 5, 0.0f, 1.0f) * std::clamp(float(kRounds) - along, 0.0f, 1.0f);
            float x = kEnd - (float(kRounds) - along - 0.5f) * kPitch;
            pen.Line({x, top + 6}, {x, top + kHigh}, 5, Pen::Faded(cream, alpha));
            pen.Line({x, top}, {x, top + 6}, 2.4f, Pen::Faded(cream, alpha));
        }
    }
}

// In the game's frame, whose corners are drawn again in finer lines: a mark to aim with, a compass over the frame and the
// dive's angle to its right, and in its lower corners and between them the speed, the depth and how far the torpedo still
// goes.
void driving::DrawTorpedo(X86Context& ctx, uint32_t hud, void (*panel)(X86Context&, uint8_t*), uint8_t* base) {
    constexpr uint32_t kFrameCorners = 0x248, kCorners = 4;  // of the HUD: its images, pointers
    constexpr uint32_t kImageSize = 0x40;
    bool ours = game::Opt().dive_readouts;
    float sizes[kCorners][2];
    auto size = [&](uint32_t i) { return &G<float>(R32(hud + kFrameCorners + i * 4) + kImageSize); };
    for (uint32_t i = 0; ours && i < kCorners; i++) {
        for (int j = 0; j < 2; j++) sizes[i][j] = std::exchange(size(i)[j], 0.0f);
    }
    panel(ctx, base);
    if (!ours) return;
    for (uint32_t i = 0; i < kCorners; i++) std::copy_n(sizes[i], 2, size(i));
    constexpr uint32_t kTicksLeft = 0x90, kTopSpeed = 0x70, kGain = 0x74;  // of a fired object
    constexpr float kTicks = 60;                                           // a second, the console's
    constexpr uint32_t kWarm = 0xFFFFC4B2;
    constexpr Point kAt = {960, 503};
    constexpr float kFrameLeft = 465, kFrameTop = 186, kFrameRight = 1455, kFrameBottom = 820, kArm = 140;
    auto warm = [](float alpha) { return Pen::Faded(kWarm, alpha); };
    Pen pen(ctx, kMiddle);
    constexpr float kLine = 2.4f, kFrameAlpha = 0.72f;
    for (float x : {kFrameLeft, kFrameRight}) {
        for (float y : {kFrameTop, kFrameBottom}) {
            float in_x = x == kFrameLeft ? 1.0f : -1.0f, in_y = y == kFrameTop ? 1.0f : -1.0f;
            pen.Line({x - in_x * kLine / 2, y}, {x + in_x * kArm, y}, kLine, warm(kFrameAlpha));
            pen.Line({x, y + in_y * kLine / 2}, {x, y + in_y * kArm}, kLine, warm(kFrameAlpha));
        }
    }
    uint32_t player = R32(kPlayer), torpedo = player ? R32(player + kPlayerCamera) : 0;
    if (!torpedo) return;
    Body body = BodyOf(ctx, torpedo, kFiredBody);
    float speed = Length(body.velocity);
    if (!body.record || speed < 0.01f) return;
    for (float s : {-1.0f, 1.0f}) {
        pen.Line({kAt.x + s * 200, kAt.y}, {kAt.x + s * 260, kAt.y}, 2, warm(0.67f));
        pen.Line({kAt.x + s * 260, kAt.y + 1}, {kAt.x + s * 260, kAt.y - 9}, 2, warm(0.67f));
    }
    for (float from : {20.0f, 110.0f, 200.0f, 290.0f}) pen.Arc(kAt, 44, from, from + 50, 2, warm(0.86f));
    pen.Draw(kDot, kAt, 7, warm(1));

    float heading = Heading(body.velocity);
    float dive = std::asin(std::clamp(body.velocity.y / speed, -1.0f, 1.0f)) * kDegrees;
    constexpr float kTextHigh = 26;
    auto over = [&](float off, float out) {
        return Point{kAt.x + off, kFrameTop - (out > 0 ? out : 16 + kTextHigh)};
    };
    auto beside = [&](float off, float out) {
        return Point{kFrameRight + (out > 0 ? 72 - out : 58), kAt.y - off - (out > 0 ? 0 : kTextHigh / 2)};
    };
    DrawScale(pen, heading, 1000, kWarm, over, Bearing);
    pen.Text(Bearing(int(std::lround(heading))), over(0, 0), 0, kSmall);
    DrawScale(pen, dive, 90, kWarm, beside, Signed);
    pen.Text(Signed(int(std::lround(dive))), beside(0, 0), 0, kSmall);

    float low = kFrameBottom - 50;
    pen.Text("SPD " + Number(Ease(g_torpedo_speed, torpedo, speed) * kKnots), {kFrameLeft + 28, low}, -1, kSmall);
    pen.Text("DEPTH " + Number(Depth(body.at)) + " m", {kFrameRight - 28, low}, 1, kSmall);
    int32_t ticks = std::max(G<int32_t>(torpedo + kTicksLeft), 0);
    if (g_flight.object != torpedo || ticks > g_flight.ticks) g_flight = {torpedo, ticks};
    float part = g_flight.ticks ? float(ticks) / float(g_flight.ticks) : 0;
    constexpr float kBar = 130;  // its half
    float y = kFrameBottom - 30;
    pen.Line({kAt.x - kBar, y}, {kAt.x + kBar, y}, 5, warm(0.27f));
    pen.Line({kAt.x - kBar, y}, {kAt.x - kBar + 2 * kBar * part, y}, 5, warm(0.92f));
    // it speeds up on the way
    float left = float(ticks) / kTicks, top = std::max(G<float>(torpedo + kTopSpeed), speed);
    float gain = std::max(G<float>(torpedo + kGain), 0.0f);
    float speeding = gain > 0 ? std::min((top - speed) / gain, left) : 0;
    float range = speed * left + gain * speeding * (left - speeding / 2);
    pen.Text(Number(range) + " m", {kAt.x, y - 40}, 0, kSmall);
}

// A crash is a speed along the ground that changes faster than tyres can do it. Where the car is put elsewhere, by a
// checkpoint, a scene or a quick load, what came before is forgotten.
void driving::WatchCrashes(X86Context& ctx) {
    using Clock = std::chrono::steady_clock;
    constexpr uint32_t kMission = 0x244084;  // its name
    constexpr const char* kInAston[] = {"paris_mis01", "snow2a_mis4"};
    constexpr uint32_t kParisLevel = 0x09000001, kAlpsLevel = 0x09000006;  // Paris Prelude, Enemies Vanquished
    constexpr uint32_t kCheats = 0x244530, kSuv = 0x100;
    constexpr float kHard = 8;                            // meters a second, lost or turned aside
    constexpr float kWithin = 0.12f;                      // seconds
    constexpr float kLongest = 0.25f, kFurthest = 3;      // between two frames: seconds, meters past what its speed gives
    constexpr float kApart = 2;                           // seconds: a pile-up counts once
    struct Seen {
        Clock::time_point when;
        Vec at, velocity;
    };
    static std::deque<Seen> seen;
    static uint32_t vehicle = 0;
    static Clock::time_point crashed;
    auto mission = static_cast<const char*>(kernel::HostPtr(kMission));
    bool aston = std::ranges::any_of(kInAston, [&](const char* m) { return !std::strcmp(mission, m); });
    if (!aston || R32(kCheats) & kSuv) return;
    auto between = [](Clock::time_point a, Clock::time_point b) { return std::chrono::duration<float>(b - a).count(); };
    uint32_t now_in = PlayerVehicle();
    Body body = now_in ? BodyOf(ctx, now_in, kVehicleBody) : Body{};
    if (!body.record) return seen.clear();
    Seen now{Clock::now(), body.at, body.velocity};
    if (!seen.empty()) {
        const Seen& last = seen.back();
        float passed = between(last.when, now.when);
        Vec moved{now.at.x - last.at.x, now.at.y - last.at.y, now.at.z - last.at.z};
        float most = std::max(Length(last.velocity), Length(now.velocity)) * passed * 2 + kFurthest;
        if (now_in != vehicle || passed > kLongest || Length(moved) > most) seen.clear();
    }
    vehicle = now_in;
    seen.push_back(now);
    while (between(seen.front().when, now.when) > kWithin) seen.pop_front();
    Vec before = seen.front().velocity, after = now.velocity;
    before.y = after.y = 0;
    float change = Length({after.x - before.x, 0, after.z - before.z});
    if (change < kHard || Length(after) >= Length(before) || between(crashed, now.when) < kApart) return;
    crashed = now.when;
    seen.clear();
    LOGR("crash: %.0f meters a second to %.0f", Length(before), Length(after));
    game::CountTowards("furious_q");
    game::CountCrash(std::strcmp(mission, kInAston[0]) ? kAlpsLevel : kParisLevel);
}

void driving::DrawUnlockNotice(X86Context& ctx) {
    constexpr float kSlide = 0.35f;  // seconds it takes to come and to go
    constexpr float kEdge = 1890, kTop = 310, kHigh = 124, kSide = 24, kPicture = 92, kPictureLeft = 22;
    constexpr float kHeadingScale = 0.5f, kTitleScale = 0.75f;
    constexpr uint32_t kBack = 0xC80A0A0C, kGold = 0xF0DEA054;
    static game::Unlock unlock;
    // one won while the HUD is hidden waits for it
    if (!Shown(ctx) || !game::UnlockToShow(unlock)) return;
    float shown = std::clamp(std::min(unlock.age, unlock.lasts - unlock.age) / kSlide, 0.0f, 1.0f);
    shown = shown * shown * (3 - 2 * shown);
    std::string heading = game::GameText("ACHIEVEMENT UNLOCKED");
    std::string points = std::to_string(unlock.points) + " " + game::GameText("points");
    static std::map<uint32_t, Picture> pictures;
    auto [picture, fresh] = pictures.try_emplace(unlock.image);
    if (fresh) {
        game::NoticePicture read = game::ReadNoticePicture(unlock.image);
        if (read.width) picture->second = driving::MakeColourPicture(read.width, read.height, read.bgra.data());
    }
    const float before = picture->second.reference ? kPictureLeft + kPicture + 16 : kSide;  // of the text
    Pen pen(ctx, kRight);
    float wide = std::ceil(before + kSide + std::max(pen.Width(heading) * kHeadingScale, pen.Width(unlock.title) * kTitleScale));
    float left = kEdge - wide + (wide + kRight - kEdge) * (1 - shown), text = left + before;
    pen.Panel({left, kTop}, wide, kHigh, Pen::Faded(kBack, shown));
    pen.Line({left + 8, kTop + 14}, {left + 8, kTop + kHigh - 14}, 4, Pen::Faded(kGold, shown));
    pen.Coloured(picture->second, {left + kPictureLeft, kTop + (kHigh - kPicture) / 2}, kPicture, shown);
    pen.Text(heading, {text, kTop + 6}, -1, kHeadingScale, shown * 0.8f);
    pen.Text(unlock.title, {text, kTop + 35}, -1, kTitleScale, shown);
    pen.Text(points, {text, kTop + 82}, -1, kHeadingScale, shown * 0.8f);
}

// the view's tint, thiscall (which): it adds a colour, takes one away and has scan lines
X86_EXTERN_FUNC(__imp__sub_0009A500);
X86_FUNC(sub_0009A500) {
    constexpr uint32_t kTorpedoView = 2, kTakenAway = 0x44;
    constexpr uint32_t kLighter = 0xFF007070;  // of green and blue, for 0xFF008080
    uint32_t tint = ctx.ecx, which = R32(ctx.esp + 4);
    __imp__sub_0009A500(ctx, base);
    if (which == kTorpedoView && game::Opt().dive_readouts) kernel::W32(tint + kTakenAway, kLighter);
}
