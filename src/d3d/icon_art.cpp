// The multiplayer scores' icons, 16 texels wide and too small to enlarge well: the skull of the deaths, the pistol of
// the kills and the star, drawn anew to the originals' outlines in their own grey. Each is known by its bytes, as the
// button pictures are (button_art.cpp), so the game's memory stays as it is. Industrial Espionage's disc (MP_icon_disc,
// green, DXT5) is drawn anew as a data drive in the original's greens, to match the pickup game/data_drive.cpp draws. And
// the arcs the Micro-Camera puts round what it has found and the marks at its view's sides.
#include "d3d/icon_art.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <span>

#include "d3d/strokes.h"

namespace gpu::sharp {
namespace {

using namespace strokes;

constexpr uint32_t kBc1 = 0x0C, kA8R8G8B8 = 0x06;
constexpr uint32_t kSide = 16;  // texels
constexpr size_t kBytes = kSide * kSide / 2;

// signed distances in texels, below 0 inside

// any polygon without crossings
float OutlineDistance(float x, float y, const std::vector<Pt>& corners) {
    float nearest = 1e9f;
    bool in = false;
    for (size_t i = 0, j = corners.size() - 1; i < corners.size(); j = i++) {
        Pt a = corners[i], b = corners[j];
        float ex = b.x - a.x, ey = b.y - a.y, px = x - a.x, py = y - a.y;
        float t = std::clamp((px * ex + py * ey) / (ex * ex + ey * ey), 0.0f, 1.0f);
        nearest = std::min(nearest, std::hypot(px - ex * t, py - ey * t));
        if ((a.y > y) != (b.y > y) && x < ex * (y - a.y) / ey + a.x) in = !in;
    }
    return in ? -nearest : nearest;
}

float Skull(float x, float y) {
    static const std::vector<Segment> bones = {{{1.1f, 10.4f}, {14.9f, 15.0f}}, {{14.9f, 10.4f}, {1.1f, 15.0f}}};
    static const std::vector<Segment> teeth = {{{6.9f, 9.1f}, {6.9f, 10.6f}}, {{8, 9.1f}, {8, 10.6f}},
                                               {{9.1f, 9.1f}, {9.1f, 10.6f}}};
    static const std::vector<Pt> nose = {{8, 6.5f}, {8.75f, 7.9f}, {7.25f, 7.9f}};
    float head = std::min(EllipseDistance(x, y, {3.1f, 0.1f, 12.9f, 8.3f}), BoxDistance(x, y, {5.2f, 5, 10.8f, 10.2f}, 0.5f, 1.1f));
    float holes = std::min({EllipseDistance(x, y, {4.5f, 4, 7.2f, 6.7f}), EllipseDistance(x, y, {8.8f, 4, 11.5f, 6.7f}),
                            OutlineDistance(x, y, nose), StrokeDistance(x, y, teeth, 0.16f)});
    float crossed = StrokeDistance(x, y, bones, 0.85f);
    crossed = std::max(crossed, 0.5f - head);  // a gap under the jaw
    return std::min(std::max(head, -holes), crossed);
}

float Pistol(float x, float y) {
    static const std::vector<Pt> frame = {{0, 2}, {14.9f, 2}, {14.9f, 4.7f}, {14.2f, 5.2f}, {14.2f, 6.6f}, {15.9f, 9.2f},
                                          {15.9f, 12.9f}, {11.8f, 12.9f}, {11.2f, 9.6f}, {9.7f, 6.9f}, {8.7f, 5.8f},
                                          {4.2f, 5.8f}, {3.6f, 5.1f}, {0, 5.1f}};
    static const std::vector<Segment> guard = {{{5.3f, 5.6f}, {5.5f, 7.1f}}, {{5.5f, 7.1f}, {6.3f, 7.8f}},
                                               {{6.3f, 7.8f}, {9.6f, 7.8f}}, {{9.6f, 7.8f}, {10.6f, 8.2f}},
                                               {{8.1f, 5.7f}, {7.6f, 6.7f}}};
    return std::min(OutlineDistance(x, y, frame), StrokeDistance(x, y, guard, 0.36f));
}

float Star(float x, float y) {
    static const std::vector<Pt> outline = [] {
        constexpr float kPi = 3.14159265f, kReach = 7.6f, kNotch = 3.3f;
        std::vector<Pt> o;
        for (int i = 0; i < 10; i++) {
            float r = i % 2 ? kNotch : kReach, a = float(i) * kPi / 5;
            o.push_back({8 + r * std::sin(a), 8.6f - r * std::cos(a)});
        }
        return o;
    }();
    return OutlineDistance(x, y, outline);
}

struct Icon {
    uint64_t bytes;  // FNV-1a of them
    float (*distance)(float x, float y);
};
constexpr Icon kIcons[] = {
    {0x24C120511C1AE027ull, Skull},
    {0x576725251DCF1667ull, Pistol},
    {0x459D5B79BFDEDE2Aull, Star},
};

float Cover(float out, float scale) { return std::clamp(0.5f - out * scale, 0.0f, 1.0f); }

// Industrial Espionage's data drive

constexpr uint64_t kDriveBytes = 0x9D1D04ADDBA0F815ull;  // FNV-1a of the disc's
constexpr size_t kDriveSize = kSide * kSide;            // DXT5

// a box with round corners, in texels; below 0 inside
float RoundBox(float x, float y, float x0, float y0, float x1, float y1, float round) {
    float qx = std::fabs(x - (x0 + x1) / 2) - ((x1 - x0) / 2 - round);
    float qy = std::fabs(y - (y0 + y1) / 2) - ((y1 - y0) / 2 - round);
    return std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - round;
}

// the original drawn anew, its corners rounder and its top right one cut off: a dark green rim, a face a little darker below, and the pale block
// standing on the bottom edge with its brighter border
uint32_t DriveAt(float x, float y, float scale) {
    float c[3] = {0, 0, 0}, a = 0;
    auto put = [&](float out, float r, float g, float b) {
        float k = Cover(out, scale);
        c[0] += (r / 255 - c[0]) * k;
        c[1] += (g / 255 - c[1]) * k;
        c[2] += (b / 255 - c[2]) * k;
        a = std::max(a, k);
    };
    auto corner = [&](float out, float cut) { return std::max(out, ((x - y) - (16 - cut)) / std::sqrt(2.0f)); };
    float body = corner(RoundBox(x, y, 0.3f, 0.3f, 15.7f, 15.7f, 2.6f), 3.4f);
    put(body, 4, 110, 70);
    float down = std::clamp((y - 1) / 14, 0.0f, 1.0f);
    put(corner(RoundBox(x, y, 1.1f, 1.1f, 14.9f, 14.9f, 1.9f), 4.5f), 8 - 4 * down, 182 - 32 * down, 115 - 19 * down);
    put(std::max(RoundBox(x, y, 3.0f, 8.6f, 13.0f, 20.0f, 1.2f), body), 90, 255, 165);
    put(std::max(RoundBox(x, y, 3.5f, 9.1f, 12.5f, 20.0f, 0.8f), body + 0.5f), 150, 255, 170);
    auto byte = [](float v) { return uint32_t(std::clamp(v, 0.0f, 1.0f) * 255 + 0.5f); };
    return byte(a) << 24 | byte(c[0]) << 16 | byte(c[1]) << 8 | byte(c[2]);
}

std::vector<uint32_t> Cut(float (*distance)(float x, float y), uint32_t side) {
    std::vector<uint32_t> picture(size_t(side) * side);
    float scale = float(side) / kSide;
    for (size_t i = 0; i < picture.size(); i++) {
        float out = distance((float(i % side) + 0.5f) / scale, (float(i / side) + 0.5f) / scale);
        picture[i] = uint32_t(Cover(out, scale) * 255 + 0.5f) << 24 | 0xFFFFFF;
    }
    return picture;
}

uint64_t Fnv(std::span<const uint8_t> guest) {
    uint64_t bytes = 0xCBF29CE484222325ull;
    for (uint8_t b : guest) bytes = (bytes ^ b) * 0x100000001B3ull;
    return bytes;
}

// The arc in each corner of what the Micro-Camera has found (Camera_corner_high), green or red: a bright line with a glow
// round it on black, which the game adds to the view. Its middle, radius and glow as the original's, in texels
struct Arc {
    uint64_t bytes;
    size_t size;
    Pt middle;
    float radius;
    float colour[3];         // red, green, blue
    float glow, whole, gone;  // of the line's light, whole to so far off it and gone by so far
    size_t probe_at;          // a few of its bytes, to know another picture by at once
    uint64_t probe;
};
constexpr uint32_t kArcSide = 64;
constexpr Arc kArcs[] = {{0x2988974959271AAC, kArcSide * kArcSide * 4, {44.2f, 45.2f}, 24.1f, {0, 178, 59}, 0.36f, 0.5f, 6, 3544, 0xFF000F05FF000903ull},
                         {0x1738EC27BDDB9C19, kArcSide * kArcSide / 2, {43.4f, 44.5f}, 23.2f, {255, 16, 0}, 0.36f, 3, 9.5f, 448, 0x02BDD55500001000ull}};

bool DrawArc(const TextureDesc& d, const std::vector<uint8_t>& guest, uint32_t scale, std::vector<uint32_t>& picture) {
    if (d.width != kArcSide || d.height != kArcSide) return false;
    const Arc* arc = nullptr;
    for (const Arc& a : kArcs) {
        if (guest.size() != a.size) continue;
        if (Fnv(guest) == a.bytes) arc = &a;
    }
    if (!arc) return false;
    constexpr float kHalf = 1.1f;  // of the line's width: as wide as the original's, its edges crisp
    size_t side = size_t(kArcSide) * scale;
    for (size_t y = 0; y < side; y++) {
        for (size_t x = 0; x < side; x++) {
            // left and up of the middle, a quarter of a circle with round ends
            float dx = arc->middle.x - (float(x) + 0.5f) / float(scale), dy = arc->middle.y - (float(y) + 0.5f) / float(scale);
            float off = dx >= 0 && dy >= 0 ? std::abs(std::hypot(dx, dy) - arc->radius)
                                           : std::min(std::hypot(dx - arc->radius, dy), std::hypot(dx, dy - arc->radius));
            float t = std::clamp((arc->gone - off) / (arc->gone - arc->whole), 0.0f, 1.0f);
            float light = std::max(Cover(off - kHalf, float(scale)), arc->glow * t * t * (3 - 2 * t));
            uint32_t colour = 0xFF;
            for (float c : arc->colour) colour = colour << 8 | uint32_t(c * light + 0.5f);
            picture[y * side + x] = colour;
        }
    }
    return true;
}

// The marks at the sides of the Micro-Camera's view, grey on black, which the game adds to it: a column of five short
// lines, and the level lines with the curve under them (the right side's are the same turned over). Their places and
// widths are the original's, in texels
struct Box {
    float left, top, right, bottom;
};
constexpr Box kScale[] = {{11, 7, 21, 10}, {11, 18, 21, 21}, {11, 30, 21, 33}, {11, 41, 21, 44}, {11, 53, 21, 56}};
constexpr Box kLevel[] = {{2, 21, 126, 24}, {2, 31, 40, 34}, {37, 51.35f, 40, 58}};  // the last from the curve's upper edge

float BoxesDistance(float x, float y, std::span<const Box> boxes) {
    constexpr float kRound = 0.85f;  // of the corners, tiny
    float out = 1000;
    for (const Box& b : boxes) {
        float dx = std::max(b.left - x, x - b.right) + kRound, dy = std::max(b.top - y, y - b.bottom) + kRound;
        out = std::min(out, std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) - kRound);
    }
    return out;
}

float LevelDistance(float x, float y) {
    float out = BoxesDistance(x, y, kLevel);
    constexpr Pt kMiddle{40, 32.5f};  // of the quarter of an ellipse the curve is
    constexpr float kWide = 36.7f, kHigh = 20.15f, kHalf = 1.3f;
    float dx = kMiddle.x - x, dy = y - kMiddle.y;
    if (dx < 1 || dy < 0) return out;  // it ends in the last box, whose corner is round
    float u = dx / kWide, v = dy / kHigh, r = std::hypot(u, v), steep = std::hypot(u / kWide, v / kHigh);
    return steep > 0 ? std::min(out, std::abs(r - 1) * r / steep - kHalf) : out;
}

// The ring in the middle of the same view (Cam_viewfinder), its lower half veiled. In play flight_view.cpp draws another
// in its place; a cutscene through the camera has this one.
bool DrawCameraRing(const TextureDesc& d, const std::vector<uint8_t>& guest, uint32_t scale, std::vector<uint32_t>& picture) {
    constexpr uint32_t kRingSide = 64;
    constexpr uint64_t kRingBytes = 0x62259BC1877674A8ull;
    if (d.width != kRingSide || d.height != kRingSide || guest.size() != size_t(kRingSide) * kRingSide * 4) return false;
    if (Fnv(guest) != kRingBytes) return false;
    constexpr Pt kMiddle{32.9f, 33.2f};
    constexpr float kRadius = 15.1f, kHalf = 1.35f, kVeilTop = 34, kLight = 92, kVeil = 20;
    const size_t side = size_t(kRingSide) * scale;
    for (size_t i = 0; i < picture.size(); i++) {
        const float x = (float(i % side) + 0.5f) / float(scale), y = (float(i / side) + 0.5f) / float(scale);
        const float from = std::hypot(x - kMiddle.x, y - kMiddle.y);
        const float veil = kVeil * Cover(std::max(from - kRadius, kVeilTop - y), float(scale));
        const float light = veil + (kLight - veil) * Cover(std::abs(from - kRadius) - kHalf, float(scale));
        picture[i] = 0xFF000000 | uint32_t(light + 0.5f) * 0x010101;
    }
    return true;
}

bool DrawCameraMarks(const TextureDesc& d, const std::vector<uint8_t>& guest, uint32_t scale, std::vector<uint32_t>& picture) {
    constexpr uint32_t kHigh = 64, kScaleWide = 32, kLevelWide = 128;
    constexpr uint64_t kScaleBytes = 0x66DBABC158E0C7C5ull, kLevelBytes = 0xF9809424834AC3B9ull;
    if (d.height != kHigh || (d.width != kScaleWide && d.width != kLevelWide)) return false;
    if (guest.size() != size_t(d.width) * kHigh * 4) return false;
    bool level = d.width == kLevelWide;
    if (Fnv(guest) != (level ? kLevelBytes : kScaleBytes)) return false;
    float grey = level ? 105.0f : 88.0f;
    size_t wide = size_t(d.width) * scale;
    for (size_t i = 0; i < picture.size(); i++) {
        float x = (float(i % wide) + 0.5f) / float(scale), y = (float(i / wide) + 0.5f) / float(scale);
        float out = level ? LevelDistance(x, y) : BoxesDistance(x, y, kScale);
        picture[i] = 0xFF000000 | uint32_t(grey * Cover(out, float(scale)) + 0.5f) * 0x010101;
    }
    return true;
}

}  // namespace

bool CameraArc(const TextureDesc& d, const uint8_t* guest) {
    if (d.width != kArcSide || d.height != kArcSide || (d.format != kA8R8G8B8 && d.format != kBc1)) return false;
    // most pictures differ in these bytes already: it is asked at every draw
    const Arc& arc = kArcs[d.format == kA8R8G8B8 ? 0 : 1];
    uint64_t some;
    std::memcpy(&some, guest + arc.probe_at, sizeof(some));
    return some == arc.probe && Fnv({guest, arc.size}) == arc.bytes;
}

bool DrawIcon(const TextureDesc& d, const std::vector<uint8_t>& guest, const std::vector<uint32_t>& texels,
              uint32_t scale, std::vector<uint32_t>& picture) {
    if (DrawArc(d, guest, scale, picture) || DrawCameraMarks(d, guest, scale, picture) || DrawCameraRing(d, guest, scale, picture)) return true;
    if (d.width == kSide && d.height == kSide && guest.size() == kDriveSize) {
        uint64_t bytes = 0xCBF29CE484222325ull;
        for (uint8_t b : guest) bytes = (bytes ^ b) * 0x100000001B3ull;
        if (bytes != kDriveBytes) return false;
        size_t side = size_t(kSide) * scale;
        for (size_t y = 0; y < side; y++)
            for (size_t x = 0; x < side; x++)
                picture[y * side + x] = DriveAt((float(x) + 0.5f) / float(scale), (float(y) + 0.5f) / float(scale), float(scale));
        return true;
    }
    if (d.format != kBc1 || d.width != kSide || d.height != kSide || guest.size() < kBytes) return false;
    uint64_t bytes = 0xCBF29CE484222325ull;
    for (size_t i = 0; i < kBytes; i++) bytes = (bytes ^ guest[i]) * 0x100000001B3ull;
    auto icon = std::find_if(std::begin(kIcons), std::end(kIcons), [&](const Icon& i) { return i.bytes == bytes; });
    if (icon == std::end(kIcons)) return false;
    // its grey on black: the game adds it to the view
    uint32_t grey = *std::max_element(texels.begin(), texels.end(),
                                      [](uint32_t a, uint32_t b) { return (a & 0xFFFFFF) < (b & 0xFFFFFF); });
    size_t side = size_t(kSide) * scale;
    for (size_t y = 0; y < side; y++) {
        for (size_t x = 0; x < side; x++) {
            float out = icon->distance((float(x) + 0.5f) / float(scale), (float(y) + 0.5f) / float(scale));
            float cover = Cover(out, float(scale));
            uint32_t colour = 0xFF000000;
            for (int c = 0; c < 24; c += 8) colour |= uint32_t(float(grey >> c & 0xFF) * cover + 0.5f) << c;
            picture[y * side + x] = colour;
        }
    }
    return true;
}

std::vector<uint32_t> KillsIcon(uint32_t side) { return Cut(Pistol, side); }
std::vector<uint32_t> DeathsIcon(uint32_t side) { return Cut(Skull, side); }

std::vector<uint32_t> DriveIcon(uint32_t side) {
    std::vector<uint32_t> picture(size_t(side) * side);
    float scale = float(side) / float(kSide);
    for (uint32_t y = 0; y < side; y++)
        for (uint32_t x = 0; x < side; x++) picture[size_t(y) * side + x] = DriveAt((float(x) + 0.5f) / scale, (float(y) + 0.5f) / scale, scale);
    return picture;
}

}  // namespace gpu::sharp
