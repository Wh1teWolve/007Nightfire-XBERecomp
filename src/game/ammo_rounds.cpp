// The game cuts both parts of the column, the rounds left and the whole clip behind them, out of a sheet with a stack of
// each kind. Which kind, how many are left and the clip's size are read from those items; the clip's item then stands for
// all of the new column.
#include "game/ammo_rounds.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <map>
#include <mutex>
#include <span>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "common/options.h"
#include "common/save_keep.h"
#include "game/ammo_shapes.h"
#include "game/blood_texture.h"
#include "game/exploding_arrows.h"
#include "game/hud_marks.h"
#include "game/sharp_hud.h"
#include "gpu/texture.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using namespace game::rounds;
using kernel::G;
using kernel::R32;

constexpr uint32_t kSlotItems = 0x08, kSlotItemCount = 0x18;
constexpr uint32_t kLeft = 5, kClip = 6;  // the panel's items
// 2D item
constexpr uint32_t kItemH = 0x2E, kItemU = 0x30, kItemV = 0x32, kItemUw = 0x34, kItemLayer = 0x38;
constexpr uint8_t kHidden = 0xFF;

// the game's stacks (0x181790): their left and their width, the first texel down of the clip's, the rows a round takes
struct Stack {
    int u, wide, v, pitch;
    Kind kind;
};
constexpr Stack kStacks[] = {{26, 14, 0, 4, kPistol},   {42, 22, 0, 4, kRifle},    {0, 25, 0, 8, kShotgun},
                             {0, 24, 111, 5, kSniper},  {0, 24, 162, 5, kSniperRed}, {32, 17, 179, 6, kGrenade},
                             {0, 38, 223, 8, kRocket},  {39, 25, 222, 4, kBolt},   {45, 19, 222, 4, kDart}};

struct Rounds {
    Kind kind = kPistol;
    int left = 0, clip = 0;
};
std::mutex g_lock;
std::unordered_map<uint32_t, Rounds> g_rounds;  // by the clip's item

// a round and a spent one under it
struct Made {
    uint32_t texture = 0, wide = 0, high = 0;  // texels
    float cell_w = 0, cell_h = 0;
    float margin = 0;
};
std::map<std::tuple<int, bool, int>, Made> g_made;  // by kind, flat, the screen's height in pixels
save::Keep g_keep{g_rounds, g_made};

constexpr int kAcross = 4, kDown = 8;  // samples of a pixel

// which samples a set of shapes covers, and the last one's colours
class Press {
public:
    Press(int w, int h, float scale, float margin)
        : w_(w * kAcross), h_(h * kDown), scale_(scale), margin_(margin), colour_(size_t(w_) * h_), on_(colour_.size()) {}

    template <class Colour>
    void Fill(std::span<const Point> shape, Colour colour) {
        std::vector<float> cross;
        for (int row = 0; row < h_; row++) {
            float y = ((float(row) + 0.5f) / kDown - margin_) / scale_;
            cross.clear();
            for (size_t i = 0; i < shape.size(); i++) {
                const Point &a = shape[i], &b = shape[(i + 1) % shape.size()];
                if ((a.y <= y) == (b.y <= y)) continue;
                cross.push_back(((a.x + (y - a.y) / (b.y - a.y) * (b.x - a.x)) * scale_ + margin_) * kAcross);
            }
            std::ranges::sort(cross);
            uint32_t c = colour(y);
            for (size_t i = 0; i + 1 < cross.size(); i += 2) {
                int from = std::max(int(std::ceil(cross[i] - 0.5f)), 0);
                int to = std::min(int(std::ceil(cross[i + 1] - 0.5f)), w_);
                for (int x = from; x < to; x++) colour_[size_t(row) * w_ + x] = c, on_[size_t(row) * w_ + x] = 1;
            }
        }
    }

    // a pixel's share covered, and its mean colour where it is
    float Pixel(int x, int y, std::array<float, 3>& mean) const {
        int covered = 0;
        mean = {};
        for (int j = 0; j < kDown; j++) {
            for (int i = 0; i < kAcross; i++) {
                size_t at = size_t(y * kDown + j) * w_ + x * kAcross + i;
                if (!on_[at]) continue;
                covered++;
                for (int c = 0; c < 3; c++) mean[c] += float(colour_[at] >> (16 - 8 * c) & 0xFF);
            }
        }
        for (float& c : mean) c /= float(std::max(covered, 1));
        return float(covered) / (kAcross * kDown);
    }

private:
    int w_, h_;
    float scale_, margin_;
    std::vector<uint32_t> colour_;
    std::vector<uint8_t> on_;
};

template <class Part>
std::span<const Point> PointsOf(const Part& part) {
    return {kPoints + part.from, part.count};
}

void PressFlat(Press& press, const Shape& shape, uint32_t colour) {
    for (const FlatPart& part : std::span(kFlatParts + shape.flat, shape.flat_count))
        press.Fill(PointsOf(part), [colour](float) { return colour; });
}

void PressLit(Press& press, const Shape& shape) {
    for (const LitPart& part : std::span(kLitParts + shape.lit, shape.lit_count)) {
        press.Fill(PointsOf(part), [&part](float y) {
            constexpr float kSteps[] = {0.24f, 0.42f, 0.7f};
            float at = (y - part.top) / (part.foot - part.top);
            return part.tones[std::ranges::count_if(kSteps, [at](float step) { return at >= step; })];
        });
    }
}

Made MakeRound(Kind kind, bool flat, float scale) {
    constexpr float kShift = 0.45f, kShadow = 0.55f, kSpent = 0.5f;  // units, and how dark
    constexpr uint32_t kPale = 0xFFDEAA;
    const Shape& shape = kShapes[kind];
    Made made;
    int margin = int(std::ceil(scale));
    int w = int(std::ceil(shape.wide * scale)) + 2 * margin, h = int(std::ceil(shape.pitch * scale)) + 2 * margin;
    made.cell_w = float(w), made.cell_h = float(h), made.margin = float(margin);
    made.wide = std::bit_ceil(uint32_t(w)), made.high = std::bit_ceil(uint32_t(2 * h));
    made.texture = game::MakeColourTexture(made.wide, made.high);
    if (!made.texture) return made;

    Press round(w, h, scale, float(margin)), shadow(w, h, scale, float(margin) + std::round(kShift * scale));
    Press spent(w, h, scale, float(margin));
    for (Press* press : {&round, &shadow}) flat ? PressFlat(*press, shape, kPale) : PressLit(*press, shape);
    PressFlat(spent, shape, 0);

    uint32_t* texels = &G<uint32_t>(mem::VirtualFromPhysical(R32(made.texture + 4)));
    std::fill_n(texels, size_t(made.wide) * made.high, 0u);
    auto put = [&](int x, int y, const std::array<float, 3>& colour, float alpha) {
        uint32_t c = uint32_t(std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255)) << 24;
        for (int i = 0; i < 3; i++) c |= uint32_t(std::lround(std::clamp(colour[i], 0.0f, 255.0f))) << (16 - 8 * i);
        texels[game::Swizzled(uint32_t(x), uint32_t(y), made.wide, made.high)] = c;
    };
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            std::array<float, 3> colour, none;
            float on = round.Pixel(x, y, colour), under = shadow.Pixel(x, y, none) * kShadow;
            float alpha = on + (1 - on) * under;
            for (float& c : colour) c = alpha > 0 ? c * on / alpha : 0;
            put(x, y, colour, alpha);
            put(x, h + y, {}, spent.Pixel(x, y, none) * kSpent);
        }
    }
    gpu::MarkDirty(made.texture);
    return made;
}

const Stack* StackOf(uint32_t clip) {
    int u = G<int16_t>(clip + kItemU), wide = G<int16_t>(clip + kItemUw), v = G<int16_t>(clip + kItemV);
    for (const Stack& s : kStacks)
        if (s.u == u && s.wide == wide && s.v == v) return &s;
    return nullptr;
}

}  // namespace

void game::MarkAmmoRounds(uint32_t slot) {
    if (!slot || G<uint16_t>(slot + kSlotItemCount) <= kClip) return;  // two players' panels have none
    uint32_t items = R32(slot + kSlotItems);
    uint32_t left = items ? R32(items + kLeft * 4) : 0, clip = items ? R32(items + kClip * 4) : 0;
    if (!left || !clip) return;
    const Stack* stack = Opt().ammo_counter && G<uint8_t>(clip + kItemLayer) != kHidden ? StackOf(clip) : nullptr;
    int high = G<int16_t>(clip + kItemH);
    if (!stack || high <= 0) {
        if (SharpItem(clip) != Sharp::AmmoRounds) return;
        ForgetSharp(clip);
        ForgetSharp(left);
        return;
    }
    Rounds rounds{stack->kind, 0, high / stack->pitch};
    rounds.left = std::clamp(G<int16_t>(left + kItemH) / stack->pitch, 0, rounds.clip);
    {
        std::lock_guard<std::mutex> lock(g_lock);
        g_rounds[clip] = rounds;
    }
    MarkSharp(clip, Sharp::AmmoRounds);
    MarkSharp(left, Sharp::Hidden);
}

bool game::DrawAmmoRounds(X86Context& ctx, const SharpSprite& s) {
    Rounds rounds;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        auto it = g_rounds.find(s.item);
        if (it == g_rounds.end()) return false;
        rounds = it->second;
    }
    constexpr float kAnyHeight = 480;
    return PaintAmmoRounds(ctx, s.item, R32(hud::kViews), {s.x + s.w, s.y + s.h, kAnyHeight}, rounds.kind, rounds.left,
                           rounds.clip, Opt().ammo_counter > 1);
}

int game::RoundsOf(uint8_t ammo) {
    switch (ammo) {
        case 0x01: case 0x02: case 0x03: case 0x0B: return kPistol;
        case 0x05: return kRifle;
        case 0x07: return kSniper;
        case 0x08: return kSniperRed;
        case 0x09: return kShotgun;
        case 0x0C: case 0x0D: return kGrenade;
        case 0x0E: return kRocket;
        case 0x0F: return kBolt;
        case 0x12: return kDart;
        case game::kExpArrows: return kExpBolt;
        default: return -1;
    }
}

bool game::PaintAmmoRounds(X86Context& ctx, uint32_t like, uint32_t view, const ColumnPlace& place, int kind, int left,
                           int clip, bool flat) {
    constexpr uint32_t kPlain = 0x808080;  // the picture's own colours: a sprite's are full at half
    if (!view || kind < 0 || kind >= kKinds || clip <= 0) return false;
    // a long clip stands in as many columns as keep it below a height, as even as can be; more than there is width for,
    // in a low view, is left to the number
    constexpr float kApart = 3, kHighest = 136, kWidest = 170;
    const Shape& shape = kShapes[kind];
    const int most = std::max(int(std::min(place.high, kHighest) / shape.pitch), 1);
    const int columns = (clip + most - 1) / most;
    if (float(columns) * (shape.wide + kApart) - kApart > kWidest) return false;
    clip -= clip % columns, left = std::min(left, clip);  // a few over an even number of rows are left out

    Screen screen = HudScreen();
    float k = screen.h / hud::kFrameHeight;  // pixels a unit
    auto [it, fresh] = g_made.try_emplace({kind, flat, int(std::lround(screen.h))});
    // one that found no memory for its texture is made again, at most once a second, rather than missing for good
    static std::chrono::steady_clock::time_point tried;
    auto now = std::chrono::steady_clock::now();
    if (!fresh && !it->second.texture && now - tried >= std::chrono::seconds(1)) fresh = true;
    if (fresh) it->second = MakeRound(Kind(kind), flat, k), tried = now;
    const Made& made = it->second;
    if (!made.texture) return false;

    hud::Painter p(ctx, like, view, kPlain);
    p.Use(made.texture);
    float right = std::round(place.right * screen.w / hud::kFrameWidth), foot = std::round(place.foot * k);
    for (int i = 0; i < clip; i++) {
        // the top row is spent first, from the left, and then the one under it
        const int column = i % columns, up = i / columns;
        float x = right - std::round((shape.wide + float(column) * (shape.wide + kApart)) * k) - made.margin;
        float y = foot - std::round(float(up + 1) * shape.pitch * k) - made.margin;
        hud::Piece piece{0, i < left ? 0 : made.cell_h, made.cell_w, made.cell_h, 0, 0};
        p.DrawFrom(piece, float(made.wide), float(made.high), p.X(x * hud::kFrameWidth / screen.w), p.Y(y / k), kPlain, 1,
                   false);
    }
    return true;
}
