#include "game/panel_art.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <functional>
#include <map>
#include <utility>
#include <vector>

namespace {

struct Colour {
    float r, g, b, a;  // of 1
};

Colour Mix(Colour x, Colour y, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return {x.r + (y.r - x.r) * t, x.g + (y.g - x.g) * t, x.b + (y.b - x.b) * t, x.a + (y.a - x.a) * t};
}

constexpr Colour kGlass{0.16f, 0.03f, 0.03f, 0.90f};
constexpr Colour kGlassLit{0.33f, 0.06f, 0.05f, 0.86f};
constexpr Colour kRim{0.80f, 0.29f, 0.10f, 1.0f};
constexpr Colour kRimDark{0.45f, 0.14f, 0.07f, 1.0f};
constexpr Colour kGold{0.85f, 0.62f, 0.36f, 1.0f};
constexpr Colour kBandLeft{0.88f, 0.42f, 0.14f, 1.0f};
constexpr Colour kBandRight{0.42f, 0.19f, 0.08f, 1.0f};
constexpr Colour kCardLeft{0.93f, 0.50f, 0.14f, 0.62f};
constexpr Colour kCardRight{0.50f, 0.14f, 0.06f, 0.42f};
constexpr Colour kTrack{0.10f, 0.03f, 0.02f, 0.65f};
constexpr Colour kRowDark{0.10f, 0.03f, 0.02f, 0.72f};
constexpr Colour kLitLeft{0.80f, 0.55f, 0.16f, 0.92f};
constexpr Colour kLitRight{0.50f, 0.31f, 0.08f, 0.92f};
constexpr Colour kOutline{1.0f, 0.93f, 0.74f, 1.0f};
constexpr Colour kOutlined{1.0f, 0.86f, 0.60f, 0.14f};
constexpr Colour kBoxTop{0.29f, 0.165f, 0.075f, 0.95f};
constexpr Colour kBoxFoot{0.17f, 0.09f, 0.04f, 0.95f};
constexpr Colour kBoxRim{0.66f, 0.40f, 0.17f, 1.0f};
constexpr Colour kOrange{0.94f, 0.56f, 0.12f, 1.0f};
constexpr Colour kOrangeDark{0.74f, 0.36f, 0.07f, 1.0f};

// how far into a box with round corners a point is, below 0 outside of it
float Inside(float x, float y, float w, float h, float radius) {
    float dx = std::abs(x - w / 2) - (w / 2 - radius), dy = std::abs(y - h / 2) - (h / 2 - radius);
    float corner = std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f);
    return radius - corner;
}

using Paint = std::function<Colour(float x, float y, float inside)>;  // in the shape's units

// a texture of the sides given for a shape of wide by tall
game::KeyPicture Draw(int width, int height, float wide, float tall, float radius, const Paint& paint) {
    std::vector<uint32_t> bgra(size_t(width) * size_t(height));
    float step_x = wide / float(width), step_y = tall / float(height), step = std::max(step_x, step_y);
    for (int v = 0; v < height; v++) {
        for (int u = 0; u < width; u++) {
            float x = (float(u) + 0.5f) * step_x, y = (float(v) + 0.5f) * step_y;
            float inside = Inside(x, y, wide, tall, radius);
            Colour c = paint(x, y, inside);
            auto byte = [](float f) { return uint32_t(std::clamp(f, 0.0f, 1.0f) * 255.0f + 0.5f); };
            float edge = std::clamp(inside / step + 0.5f, 0.0f, 1.0f);
            bgra[size_t(v) * size_t(width) + size_t(u)] =
                byte(c.a * edge) << 24 | byte(c.r) << 16 | byte(c.g) << 8 | byte(c.b);
        }
    }
    return game::MakePicture(width, height, std::move(bgra));
}

// a picture that found no memory for its texture is made again, at most once a second, rather than missing for good
bool MakeAgain(const game::KeyPicture& picture) {
    using Clock = std::chrono::steady_clock;
    static Clock::time_point last;
    if (picture.texture || Clock::now() - last < std::chrono::seconds(1)) return false;
    last = Clock::now();
    return true;
}

int Side(int units) { return int(std::bit_ceil(uint32_t(units * 2))); }  // sharp up to twice the console's frame

const game::KeyPicture* Kept(std::map<std::pair<int, int>, game::KeyPicture>& made, int wide, int tall, float radius,
                             const Paint& paint) {
    auto [it, fresh] = made.try_emplace({wide, tall});
    if (fresh || MakeAgain(it->second)) it->second = Draw(Side(wide), Side(tall), float(wide), float(tall), radius, paint);
    return &it->second;
}

float CardRound(int tall) { return std::min(12.0f, float(tall) * 0.4f); }

}  // namespace

const game::KeyPicture* game::NoticePanel() {
    constexpr float kW = kNoticeWide, kH = kNoticeTall, kRound = 22, kEdge = 2.2f, kBand = 19;
    static KeyPicture picture{};
    if (!picture.texture && (!picture.width || MakeAgain(picture))) picture = Draw(1024, 256, kW, kH, kRound, [](float x, float y, float inside) {
        if (inside < kEdge) return Mix(kRim, kRimDark, y / kH);
        if (y < kBand) return Mix(Mix(kBandLeft, kGold, x / (kW * 0.45f)), kBandLeft, (x - kW * 0.6f) / (kW * 0.4f));
        if (y < kBand + 1) return kRimDark;
        Colour glass = Mix(kGlassLit, kGlass, (y - kBand) / (kH - kBand));
        glass.a = 0.92f;
        return glass;
    });
    return &picture;
}

const game::KeyPicture* game::PauseFrame() {
    constexpr float kW = kPauseFrameWide, kH = kPauseFrameTall, kRound = 52, kEdge = 3.5f;
    static KeyPicture picture{};
    if (!picture.texture && (!picture.width || MakeAgain(picture))) picture = Draw(2048, 1024, kW, kH, kRound, [](float x, float y, float inside) {
        if (inside < kEdge) return Mix(kRim, kRimDark, 0.5f * (1 - std::cos(6.2832f * (x / kW + y / kH))));
        if (y > kH - kPauseFoot) {
            float shade = 0.80f + 0.20f * std::sin(3.1416f * (y - (kH - kPauseFoot)) / kPauseFoot);
            Colour band = Mix(Mix(kBandLeft, kGold, x / (kW * 0.5f)), kBandRight, (x - kW * 0.55f) / (kW * 0.45f));
            return Colour{band.r * shade, band.g * shade, band.b * shade, 1.0f};
        }
        if (y > kH - kPauseFoot - 1.5f) return kRimDark;
        if (std::abs(y - kPauseHead) < 0.9f) return Mix(kRim, kGold, 1 - std::abs(x / kW * 2 - 1));
        Colour glass = Mix(kGlassLit, kGlass, std::hypot(x / kW - 0.5f, y / kH - 0.5f) * 1.6f);
        if (y < kPauseHead) glass = Mix(glass, kGlass, 0.7f);
        return glass;
    });
    return &picture;
}

const game::KeyPicture* game::SelectedCard(int wide, int tall) {
    constexpr float kEdge = 1.6f;
    static std::map<std::pair<int, int>, KeyPicture> made;
    float w = float(wide);
    return Kept(made, wide, tall, CardRound(tall), [w](float x, float, float inside) {
        return inside < kEdge ? Mix(kGold, kRim, x / w) : Mix(kCardLeft, kCardRight, x / w);
    });
}

const game::KeyPicture* game::RowCard(int wide, int tall, bool lit) {
    static std::map<std::pair<int, int>, KeyPicture> made[2];
    float w = float(wide);
    return Kept(made[lit], wide, tall, CardRound(tall),
                [w, lit](float x, float, float) { return lit ? Mix(kLitLeft, kLitRight, x / w) : kRowDark; });
}

const game::KeyPicture* game::SelectedOutline(int wide, int tall) {
    constexpr float kEdge = 1.8f;
    static std::map<std::pair<int, int>, KeyPicture> made;
    return Kept(made, wide, tall, CardRound(tall),
                [](float, float, float inside) { return inside < kEdge ? kOutline : kOutlined; });
}

const game::KeyPicture* game::BoxPanel(int wide, int tall) {
    constexpr float kEdge = 1.4f;
    static std::map<std::pair<int, int>, KeyPicture> made;
    float h = float(tall);
    return Kept(made, wide, tall, CardRound(tall),
                [h](float, float y, float inside) { return inside < kEdge ? kBoxRim : Mix(kBoxTop, kBoxFoot, y / h); });
}

const game::KeyPicture* game::HeadingLine(int wide, int tall) {
    static std::map<std::pair<int, int>, KeyPicture> made;
    float w = float(wide), h = float(tall);
    return Kept(made, wide, tall, 0, [w, h](float x, float y, float) {
        Colour line = Mix(kGold, kRim, x / w);
        line.a = y > h - 2 ? 1.0f : 0.0f;
        return line;
    });
}

const game::KeyPicture* game::BarTrack(int wide, int tall) {
    static std::map<std::pair<int, int>, KeyPicture> made;
    return Kept(made, wide, tall, float(wide) / 2, [](float, float, float) { return kTrack; });
}

const game::KeyPicture* game::BarThumb(int wide, int tall) {
    static std::map<std::pair<int, int>, KeyPicture> made;
    float w = float(wide);
    return Kept(made, wide, tall, w / 2, [w](float x, float, float) { return Mix(kOrange, kOrangeDark, x / w); });
}

const game::KeyPicture* game::SmallArrow(bool right) {
    constexpr int kSide = 10;
    constexpr float kLength = 7, kHalf = 4.5f;
    static std::map<std::pair<int, int>, KeyPicture> made[2];
    return Kept(made[right], kSide, kSide, 0, [right](float x, float y, float) {
        float from_tip = (right ? kSide - x : x) - (kSide - kLength) / 2;
        float off = from_tip * kHalf / kLength - std::abs(y - kSide / 2.0f);
        Colour c = kOutline;
        c.a = from_tip > kLength ? 0.0f : std::clamp(off * 2 + 0.5f, 0.0f, 1.0f);
        return c;
    });
}

const game::KeyPicture* game::PipRow(int wide, int tall, int lit, int of) {
    constexpr float kGap = 2, kRound = 1.5f;
    static std::map<std::pair<int, int>, std::map<std::pair<int, int>, KeyPicture>> made;
    float each = float(wide) / float(of), h = float(tall);
    return Kept(made[{lit, of}], wide, tall, 0, [=](float x, float y, float) {
        int pip = int(x / each);
        Colour c = pip < lit ? kOrange : kTrack;
        c.a *= std::clamp(Inside(x - float(pip) * each, y, each - kGap, h, kRound) * 2 + 0.5f, 0.0f, 1.0f);
        return c;
    });
}

const game::KeyPicture* game::SmallArrowDown() {
    constexpr int kSide = 10;
    constexpr float kLength = 7, kHalf = 4.5f;
    static std::map<std::pair<int, int>, KeyPicture> made;
    return Kept(made, kSide, kSide, 0, [](float x, float y, float) {
        float from_tip = kSide - y - (kSide - kLength) / 2;
        float off = from_tip * kHalf / kLength - std::abs(x - kSide / 2.0f);
        Colour c = kOutline;
        c.a = from_tip > kLength ? 0.0f : std::clamp(off * 2 + 0.5f, 0.0f, 1.0f);
        return c;
    });
}
