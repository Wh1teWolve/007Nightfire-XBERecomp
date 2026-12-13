// The last mission's panel of the station and its eight missiles, drawn at the screen's pixels in the shapes the console
// has: the station from above, its two doors with an arrow, and a light for each missile. The game colors the pieces
// and makes them flash; here they get a bright edge and a dark ground, to read before the white station and in space.
#include "game/silo_panel.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <iterator>
#include <map>
#include <mutex>
#include <span>

#include "common/save_keep.h"
#include "game/sharp_hud.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using game::Picture;
using game::SiloPiece;
using kernel::G;
using kernel::R32;

constexpr uint32_t kStation = 0, kFirstLight = 1, kLights = 8, kFirstDoor = 9, kItems = 11;

std::mutex g_lock;
std::map<uint32_t, SiloPiece> g_pieces;  // by item
save::Keep g_keep{g_pieces};

struct Point {
    float x, y;
};

// in texels of the game's pictures, from their top left corner
constexpr Point kBracket[] = {{21.2f, 6}, {27.1f, 6}, {27.1f, 38.5f}, {62.3f, 38.5f},
                              {62.3f, 127.6f}, {45.2f, 127.6f}, {45.2f, 43.1f}, {21.2f, 43.1f}};
constexpr Point kHead[] = {{55.4f, 1}, {73.3f, 1}, {73.3f, 18.2f}, {76.6f, 21.4f}, {99.7f, 21.4f},
                           {99.7f, 35.2f}, {29.1f, 35.2f}, {29.1f, 21.4f}, {52.2f, 21.4f}, {55.4f, 18.2f}};
constexpr float kStationMiddle = 64.4f;
constexpr Point kDoor[] = {{2.1f, 0.1f}, {26.7f, 0.1f}, {26.7f, 17}, {24.3f, 19.4f}, {4.5f, 19.4f}, {2.1f, 17}};
constexpr Point kArrow[] = {{13.2f, 5.6f}, {16, 5.6f},     {16, 9.8f},  {18.4f, 9.8f},
                            {14.6f, 14.9f}, {10.8f, 9.8f}, {13.2f, 9.8f}};

// how far inside it a point is
float Inside(std::span<const Point> shape, float x, float y) {
    float nearest = 1000;
    bool in = false;
    for (size_t i = 0, j = shape.size() - 1; i < shape.size(); j = i++) {
        Point a = shape[j], b = shape[i];
        float dx = b.x - a.x, dy = b.y - a.y;
        float t = std::clamp(((x - a.x) * dx + (y - a.y) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
        nearest = std::min(nearest, std::hypot(x - a.x - t * dx, y - a.y - t * dy));
        if ((a.y > y) != (b.y > y) && x < a.x + (y - a.y) / dy * dx) in = !in;
    }
    return in ? nearest : -nearest;
}

struct Shade {
    float light = 0, dark = 0;  // how much there is of the color, and of black under it
};

// a plate: lit from above, its edge bright
Shade Plate(float in, float down, float scale) {
    constexpr float kEdge = 0.6f, kTop = 0.46f, kLow = 0.3f, kGround = 0.68f;
    float cover = std::clamp(in * scale + 0.5f, 0.0f, 1.0f);
    float edge = std::clamp((std::max(kEdge, 1 / scale) - in) * scale + 0.5f, 0.0f, 1.0f);
    float fill = kTop + (kLow - kTop) * std::clamp(down, 0.0f, 1.0f);
    return {cover * (fill + (0.92f - fill) * edge), kGround};
}

Shade Light(SiloPiece piece, float x, float y, float scale) {
    constexpr float kRing = 6.9f, kHalf = 0.7f, kDisc = 5.2f;
    x -= 8, y -= 8;
    float out = std::hypot(x, y);
    auto cover = [&](float in) { return std::clamp(in * scale + 0.5f, 0.0f, 1.0f); };
    float ring = cover(kHalf - std::fabs(out - kRing));
    if (piece == SiloPiece::Ring) return {std::max(ring * 0.95f, 0.1f * cover(kRing - out)), 0.65f};
    if (piece == SiloPiece::Full) return {std::max(ring, cover(kDisc - out) * (1 - 0.25f * out / kDisc)), 0.65f};
    float arm = std::min(std::fabs(x - y), std::fabs(x + y)) * 0.7071f;
    return {std::max(ring, cover(std::min(kHalf - arm, kRing - out))), 0.65f};
}

}  // namespace

game::SiloPiece game::SiloPieceOf(uint32_t item) {
    std::lock_guard<std::mutex> lock(g_lock);
    auto it = g_pieces.find(item);
    return it == g_pieces.end() ? SiloPiece::Ring : it->second;
}

float game::SiloTexels(SiloPiece piece) {
    return piece == SiloPiece::Station ? 128.0f : piece == SiloPiece::Door ? 32.0f : 16.0f;
}

Picture game::DrawSiloPiece(SiloPiece piece, float scale) {
    constexpr float kShadow = 1.5f, kLightOuter = 7.6f;  // texels
    uint32_t size = uint32_t(std::ceil((SiloTexels(piece) + 2 * kSiloMargin) * scale));
    Picture p;
    p.width = p.height = std::bit_ceil(size);
    p.alpha.assign(size_t(p.width) * p.height, 0);
    p.grey = p.alpha;
    for (uint32_t row = 0; row < size; row++) {
        for (uint32_t column = 0; column < size; column++) {
            float x = (float(column) + 0.5f) / scale - kSiloMargin, y = (float(row) + 0.5f) / scale - kSiloMargin;
            float in;
            Shade s;
            if (piece == SiloPiece::Station) {
                float left = kStationMiddle - std::fabs(x - kStationMiddle);
                in = std::max(Inside(kBracket, left, y), Inside(kHead, x, y));
                s = Plate(in, y / 128, scale);
            } else if (piece == SiloPiece::Door) {
                in = Inside(kDoor, x, y);
                s = Plate(in, y / 40, scale);
                float arrow = std::clamp(Inside(kArrow, x, y) * scale + 0.5f, 0.0f, 1.0f);
                s.light *= 1 - arrow, s.dark += (0.8f - s.dark) * arrow;
            } else {
                in = kLightOuter - std::hypot(x - 8, y - 8);
                s = Light(piece, x, y, scale);
            }
            // the dark ground runs out softly round it
            if (in < 0) s.dark *= std::exp(-(in / kShadow) * (in / kShadow));
            float alpha = s.light + s.dark * (1 - s.light);
            size_t at = size_t(row) * p.width + column;
            p.alpha[at] = uint8_t(std::lround(alpha * 255));
            p.grey[at] = alpha > 0 ? uint8_t(std::lround(std::min(s.light / alpha, 1.0f) * 255)) : 0;
        }
    }
    return p;
}

void game::SiloPanelMade(uint32_t slot) {
    constexpr uint32_t kSlotItems = 8;
    uint32_t items = R32(slot + kSlotItems);
    for (uint32_t i = 0; items && i < kItems; i++) {
        uint32_t item = R32(items + i * 4);
        if (!item) continue;
        MarkSharp(item, Sharp::Silo);
        std::lock_guard<std::mutex> lock(g_lock);
        g_pieces[item] = i == kStation ? SiloPiece::Station : i >= kFirstDoor ? SiloPiece::Door : SiloPiece::Ring;
    }
}

// the panel each frame, cdecl (player, slot, descriptor): it sets the lights' pictures and the colors
X86_EXTERN_FUNC(__imp__sub_000B4090);
X86_FUNC(sub_000B4090) {
    constexpr uint32_t kSlotItems = 8, kSlotShown = 0x1C;
    constexpr uint32_t kState = 0x29A28C;  // each missile's, bytes
    constexpr uint32_t kOut = 0x1DF139;    // whether its silo is out, bytes
    constexpr uint8_t kReady = 1, kGone = 3;
    uint32_t slot = R32(ctx.esp + 8);
    __imp__sub_000B4090(ctx, base);
    uint32_t items = slot && G<uint8_t>(slot + kSlotShown) ? R32(slot + kSlotItems) : 0;
    if (!items) return;
    std::lock_guard<std::mutex> lock(g_lock);
    for (uint32_t i = 0; i < kLights; i++) {
        auto it = g_pieces.find(R32(items + (kFirstLight + i) * 4));
        if (it == g_pieces.end()) continue;
        // as the game does: in no other case does it change the picture
        uint8_t state = G<uint8_t>(kState + i);
        if (state == kGone) {
            it->second = SiloPiece::Full;
        } else if (G<uint8_t>(kOut + i)) {
            it->second = SiloPiece::Crossed;
        } else if (state == kReady) {
            it->second = SiloPiece::Full;
        }
    }
}
