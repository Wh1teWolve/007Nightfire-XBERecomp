// The multiplayer scores' icons, 16 texels wide and too small to enlarge well: the skull of the deaths, the pistol of
// the kills and the star, drawn anew to the originals' outlines in their own grey. Each is known by its bytes, as the
// button pictures are (button_art.cpp), so the game's memory stays as it is.
#include "d3d/icon_art.h"

#include <algorithm>
#include <cmath>

#include "d3d/strokes.h"

namespace gpu::sharp {
namespace {

using namespace strokes;

constexpr uint32_t kBc1 = 0x0C;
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

std::vector<uint32_t> Cut(float (*distance)(float x, float y), uint32_t side) {
    std::vector<uint32_t> picture(size_t(side) * side);
    float scale = float(side) / kSide;
    for (size_t i = 0; i < picture.size(); i++) {
        float out = distance((float(i % side) + 0.5f) / scale, (float(i / side) + 0.5f) / scale);
        picture[i] = uint32_t(Cover(out, scale) * 255 + 0.5f) << 24 | 0xFFFFFF;
    }
    return picture;
}

}  // namespace

bool DrawIcon(const TextureDesc& d, const std::vector<uint8_t>& guest, const std::vector<uint32_t>& texels,
              uint32_t scale, std::vector<uint32_t>& picture) {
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

}  // namespace gpu::sharp
