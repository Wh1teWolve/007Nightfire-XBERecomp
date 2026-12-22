#include "game/lan_art.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

namespace {

struct Ink {
    float r, g, b, a;
};
constexpr Ink kNone{0, 0, 0, 0};
constexpr Ink kGlobe{0.56f, 0.80f, 1.0f, 1.0f};
constexpr Ink kWire{0.95f, 0.84f, 0.64f, 1.0f};
constexpr Ink kGold{1.0f, 0.76f, 0.30f, 1.0f}, kGoldInside{0.28f, 0.16f, 0.02f, 0.92f};
constexpr Ink kGrey{0.72f, 0.62f, 0.54f, 1.0f}, kGreyInside{0.14f, 0.07f, 0.05f, 0.92f};
constexpr Ink kArrow{1.0f, 0.90f, 0.66f, 1.0f};

using Paint = std::function<Ink(float x, float y)>;  // in the shape's units

// each pixel from sixteen points
game::KeyPicture Draw(int width, int height, float wide, float tall, const Paint& paint) {
    constexpr int kPoints = 4;
    std::vector<uint32_t> bgra(size_t(width) * size_t(height));
    for (int v = 0; v < height; v++) {
        for (int u = 0; u < width; u++) {
            Ink sum{};
            for (int i = 0; i < kPoints * kPoints; i++) {
                float x = (float(u) + (float(i % kPoints) + 0.5f) / kPoints) * wide / float(width);
                float y = (float(v) + (float(i / kPoints) + 0.5f) / kPoints) * tall / float(height);
                Ink c = paint(x, y);
                sum = {sum.r + c.r * c.a, sum.g + c.g * c.a, sum.b + c.b * c.a, sum.a + c.a};
            }
            if (sum.a <= 0) continue;
            auto byte = [](float f) { return uint32_t(std::clamp(f, 0.0f, 1.0f) * 255.0f + 0.5f); };
            bgra[size_t(v) * size_t(width) + size_t(u)] = byte(sum.a / (kPoints * kPoints)) << 24 | byte(sum.r / sum.a) << 16 |
                                                          byte(sum.g / sum.a) << 8 | byte(sum.b / sum.a);
        }
    }
    return game::MakePicture(width, height, std::move(bgra));
}

float ToLine(float x, float y, float ax, float ay, float bx, float by) {
    float dx = bx - ax, dy = by - ay;
    float along = std::clamp(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
    return std::hypot(x - ax - dx * along, y - ay - dy * along);
}

bool InBox(float x, float y, float left, float top, float right, float bottom) {
    return x >= left && x < right && y >= top && y < bottom;
}

Ink Globe(float x, float y) {
    constexpr float kRound = 7.2f, kThick = 0.6f;
    x -= 8, y -= 8;
    float out = std::hypot(x, y);
    bool rim = std::abs(out - kRound) < kThick, inside = out < kRound;
    bool meridian = std::abs(std::hypot(x * kRound / 3.2f, y) - kRound) < kThick * 1.9f;
    bool lines = std::abs(x) < kThick * 0.8f || std::abs(y) < kThick * 0.8f || std::abs(std::abs(y) - 3.7f) < kThick * 0.7f;
    return rim || (inside && (meridian || lines)) ? kGlobe : kNone;
}

Ink Wired(float x, float y) {
    bool boxes = InBox(x, y, 5, 1.5f, 11, 6) || InBox(x, y, 0.8f, 10, 6.4f, 14.4f) || InBox(x, y, 9.6f, 10, 15.2f, 14.4f);
    bool wires = InBox(x, y, 7.4f, 6, 8.6f, 8.5f) || InBox(x, y, 3, 7.5f, 13, 8.7f) || InBox(x, y, 3, 8, 4.2f, 10) ||
                 InBox(x, y, 11.8f, 8, 13, 10);
    return boxes || wires ? kWire : kNone;
}

float RoundBox(float x, float y, float w, float h, float radius) {  // how far inside
    float dx = std::abs(x - w / 2) - (w / 2 - radius), dy = std::abs(y - h / 2) - (h / 2 - radius);
    return radius - std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) - std::min(std::max(dx, dy), 0.0f);
}

bool Letters(float x, float y) {  // PC
    constexpr float kThick = 0.75f, kTop = 3.9f, kFoot = 10.1f, kBowl = 1.75f;
    float middle = kTop + kBowl;
    bool stem = ToLine(x, y, 7, kTop, 7, kFoot) < kThick;
    bool bars = ToLine(x, y, 7, kTop, 9.6f, kTop) < kThick || ToLine(x, y, 7, kTop + 2 * kBowl, 9.6f, kTop + 2 * kBowl) < kThick;
    bool bowl = x > 9.6f && std::abs(std::hypot(x - 9.6f, y - middle) - kBowl) < kThick;
    constexpr float kRound = 2.0f, kLeft = 14.9f;
    bool side = ToLine(x, y, kLeft, kTop + kRound, kLeft, kFoot - kRound) < kThick;
    auto turn = [&](float cy, bool upper) {
        return (upper ? y < cy : y > cy) && std::abs(std::hypot(x - kLeft - kRound, y - cy) - kRound) < kThick;
    };
    return stem || bars || bowl || side || turn(kTop + kRound, true) || turn(kFoot - kRound, false);
}

bool RetroLetters(float x, float y) {  // RW
    constexpr float kThick = 0.75f, kTop = 3.9f, kFoot = 10.1f, kBowl = 1.75f, kLeft = 4.6f, kRight = 11.2f, kStep = 1.6f;
    bool r = ToLine(x, y, kLeft, kTop, kLeft, kFoot) < kThick || ToLine(x, y, kLeft, kTop, kLeft + 2, kTop) < kThick ||
             ToLine(x, y, kLeft, kTop + 2 * kBowl, kLeft + 2, kTop + 2 * kBowl) < kThick ||
             ToLine(x, y, kLeft + 2, kTop + 2 * kBowl, kLeft + 3.9f, kFoot) < kThick ||
             (x > kLeft + 2 && std::abs(std::hypot(x - kLeft - 2, y - kTop - kBowl) - kBowl) < kThick);
    bool w = false;
    for (int i = 0; i < 4; i++) {
        float from = i % 2 ? kFoot : kTop, to = i % 2 ? kTop : kFoot;
        w |= ToLine(x, y, kRight + kStep * float(i), from, kRight + kStep * float(i + 1), to) < kThick * 0.9f;
    }
    return r || w;
}

Ink Badge(float x, float y, bool retro, bool here) {
    constexpr float kEdge = 1.1f;
    float inside = RoundBox(x, y, game::kBadgeWide, game::kBadgeTall, 3.2f);
    if (inside < 0) return kNone;
    const Ink ink = here ? kGold : kGrey;
    if (inside < kEdge || (retro ? RetroLetters(x, y) : Letters(x + 1.9f, y))) return ink;
    if (!here && ToLine(x, y, 3.5f, 12, 18.5f, 2) < 0.7f) return ink;
    return here ? kGoldInside : kGreyInside;
}

}  // namespace

const game::KeyPicture* game::PlaceIcon(bool online) {
    static const KeyPicture pictures[] = {Draw(64, 64, 16, 16, Wired), Draw(64, 64, 16, 16, Globe)};
    return &pictures[online];
}

static game::KeyPicture DrawBadge(bool retro, bool gold) {
    return Draw(128, 64, game::kBadgeWide, game::kBadgeTall, [=](float x, float y) { return Badge(x, y, retro, gold); });
}

const game::KeyPicture* game::PcBadge(bool here) {
    static const KeyPicture pictures[] = {DrawBadge(false, false), DrawBadge(false, true)};
    return &pictures[here];
}

const game::KeyPicture* game::RetroBadge(bool here) {
    static const KeyPicture pictures[] = {DrawBadge(true, false), DrawBadge(true, true)};
    return &pictures[here];
}

const game::KeyPicture* game::ChoiceArrow(bool right) {
    auto draw = [](bool to_right) {
        return Draw(32, 32, 1, 1, [to_right](float x, float y) {
            float back = to_right ? x : 1 - x;
            return std::abs(y - 0.5f) < (0.9f - back) * 0.55f && back > 0.1f ? kArrow : kNone;
        });
    };
    static const KeyPicture pictures[] = {draw(false), draw(true)};
    return &pictures[right];
}

const game::KeyPicture* game::ScrollArrow(bool down) {
    auto draw = [](bool to_foot) {
        return Draw(32, 32, 1, 1, [to_foot](float x, float y) {
            float back = to_foot ? y : 1 - y;
            return std::abs(x - 0.5f) < (0.9f - back) * 0.6f && back > 0.15f ? kArrow : kNone;
        });
    };
    static const KeyPicture pictures[] = {draw(false), draw(true)};
    return &pictures[down];
}
