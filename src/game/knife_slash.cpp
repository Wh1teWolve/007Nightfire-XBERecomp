// The knife's blood across the view: see knife_slash.h. Each slash is drawn anew in code, a few streaks along the
// stroke that thin at their ends with ragged edges, spatter thrown off them and drips under the widest; the strokes go
// one way and the other in turn.
#include "game/knife_slash.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <random>

#include "common/save_keep.h"
#include "game/blood_texture.h"
#include "game/bones.h"
#include "game/hud_marks.h"
#include "kernel/memory.h"

namespace {

using namespace game::hud;
using game::Picture;
using kernel::G;
using kernel::R32;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kPlayers = 4, kPlayerObjects = 0x1F6654, kPaused = 0x1F65D0;
constexpr uint32_t kObjectType = 0xDB;

constexpr uint32_t kSide = 256;        // texels of the slash's picture, which covers the view
constexpr uint32_t kRed = 0x480303;    // 0x7F is full: dark, as blood is
constexpr float kAlpha = 0.88f;
constexpr float kComes = 0.04f, kHolds = 0.3f, kFades = 0.9f;  // seconds

struct Slash {
    Clock::time_point when;
    bool on = false, fresh = false, left = false;
    uint32_t seed = 0;
};
std::array<Slash, kPlayers> g_slashes;
std::array<uint32_t, kPlayers> g_textures;
save::Keep g_keep{g_slashes, g_textures};

float Smooth(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

// smooth noise along a line, -1 to 1
float Noise(float x, uint32_t seed) {
    auto at = [&](int i) {
        uint32_t h = uint32_t(i) * 0x9E3779B1u ^ seed * 0x85EBCA77u;
        h ^= h >> 15, h *= 0x2C1B3C6Du, h ^= h >> 12;
        return float(h & 0xFFFF) / 32767.5f - 1;
    };
    int i = int(std::floor(x));
    float f = x - float(i), s = f * f * (3 - 2 * f);
    return at(i) + (at(i + 1) - at(i)) * s;
}

Picture Draw(bool to_left, uint32_t seed) {
    Picture p;
    p.width = p.height = kSide;
    p.alpha.assign(size_t(kSide) * kSide, 0);
    p.grey.assign(p.alpha.size(), 255);
    std::mt19937 random(seed);
    auto uniform = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(random); };
    // the stroke: from the top right down to the left, or the mirror of it; places are -1 to 1, down positive
    const float turn = uniform(0.42f, 0.62f) * (to_left ? -1.0f : 1.0f);
    const float ax = std::cos(turn), ay = std::sin(turn);  // along
    const float nx = -ay, ny = ax;                          // across
    const float cx = uniform(-0.08f, 0.08f), cy = uniform(-0.06f, 0.1f);
    struct Streak {
        float off, from, to, wide;
    };
    std::array<Streak, 4> streaks{{
        {0.0f, -0.82f, 0.78f, 0.062f},
        {uniform(0.07f, 0.1f), -0.55f, uniform(0.45f, 0.7f), 0.028f},
        {-uniform(0.07f, 0.1f), uniform(-0.7f, -0.45f), 0.5f, 0.022f},
        {uniform(0.16f, 0.2f), -0.2f, uniform(0.2f, 0.4f), 0.012f},
    }};
    auto put = [&](int x, int y, float a, uint8_t grey) {
        if (x < 0 || y < 0 || x >= int(kSide) || y >= int(kSide) || a <= 0) return;
        size_t i = size_t(y) * kSide + size_t(x);
        uint8_t v = uint8_t(std::lround(std::clamp(a, 0.0f, 1.0f) * 255));
        if (v > p.alpha[i]) p.alpha[i] = v, p.grey[i] = grey;
    };
    const float texel = 2.0f / kSide;
    for (uint32_t y = 0; y < kSide; y++)
        for (uint32_t x = 0; x < kSide; x++) {
            const float px = (float(x) + 0.5f) * texel - 1 - cx, py = (float(y) + 0.5f) * texel - 1 - cy;
            const float along = px * ax + py * ay, across = px * nx + py * ny;
            float most = 0;
            uint8_t grey = 255;
            for (size_t k = 0; k < streaks.size(); k++) {
                const Streak& s = streaks[k];
                const float t = (along - s.from) / (s.to - s.from);
                if (t <= 0 || t >= 1) continue;
                // thickest a third of the way in, thinning to points; edges torn
                float wide = s.wide * std::pow(std::sin(3.14159265f * std::pow(t, 0.75f)), 0.7f);
                wide *= 1 + 0.35f * Noise(along * 22, seed + uint32_t(k) * 7) + 0.15f * Noise(along * 70, seed + 99);
                const float bend = 0.012f * Noise(along * 4, seed + 31 + uint32_t(k));
                const float d = std::fabs(across - s.off - bend);
                const float a = Smooth((wide - d) / (texel * 1.8f));
                if (a > most) {
                    most = a;
                    // darker at the edges, where it is thin
                    grey = uint8_t(std::lround(170 + 85 * Smooth((wide - d) / std::max(wide, texel) * 1.6f)));
                }
            }
            put(int(x), int(y), most, grey);
        }
    // spatter thrown off the stroke, most of it ahead of the blade's way
    auto dot = [&](float x, float y, float r, float stretch) {
        const float px0 = (x + cx + 1) / texel, py0 = (y + cy + 1) / texel, rr = r / texel;
        const int reach = int(std::ceil(rr * stretch)) + 2;
        for (int j = -reach; j <= reach; j++)
            for (int i = -reach; i <= reach; i++) {
                const float u = float(i) * ax + float(j) * ay, v = float(i) * nx + float(j) * ny;
                const float d = std::sqrt(u * u / (stretch * stretch) + v * v);
                put(int(px0) + i, int(py0) + j, Smooth((rr - d) / 1.3f), 200);
            }
    };
    for (int k = 0; k < 46; k++) {
        const float t = uniform(-0.8f, 0.85f);
        const float side = std::pow(uniform(0, 1), 2.2f) * 0.32f * (uniform(0, 1) < 0.6f ? 1.0f : -1.0f);
        const float x = ax * t + nx * side, y = ay * t + ny * side;
        dot(x, y, uniform(0.004f, 0.016f), uniform(1, 2.6f));
    }
    // drips under the widest streak, running down
    for (int k = 0; k < 5; k++) {
        const float t = uniform(-0.45f, 0.4f), w = uniform(0.006f, 0.012f), length = uniform(0.05f, 0.2f);
        const float x0 = ax * t + nx * streaks[0].wide * 0.3f * (ny > 0 ? 1.0f : -1.0f), y0 = ay * t;
        for (float l = 0; l < length; l += texel * 0.5f) {
            const float thin = w * (1 - 0.5f * l / length);
            dot(x0 + 0.004f * Noise(l * 30, seed + k), y0 + l + std::fabs(ny) * streaks[0].wide * 0.5f, thin, 1);
        }
        dot(x0, y0 + length + std::fabs(ny) * streaks[0].wide * 0.5f, w * 1.25f, 1);
    }
    return p;
}

}  // namespace

void game::KnifeSlashed(uint32_t shooter, uint32_t struck) {
    if (!shooter || !struck || shooter == struck) return;
    const uint8_t type = G<uint8_t>(struck + kObjectType);
    if (type != bones::kCharacter && type != bones::kPlayer) return;
    for (uint32_t player = 0; player < kPlayers; player++) {
        if (R32(kPlayerObjects + player * 4) != shooter) continue;
        Slash& s = g_slashes[player];
        s.left = !s.left;
        s.seed = uint32_t(Clock::now().time_since_epoch().count()) * 2654435761u + player;
        s.when = Clock::now();
        s.on = s.fresh = true;
    }
}

void game::DrawKnifeSlash(X86Context& ctx, uint32_t player) {
    if (player >= kPlayers) return;
    Slash& s = g_slashes[player];
    if (!s.on) return;
    const float age = std::chrono::duration<float>(Clock::now() - s.when).count();
    if (age > kComes + kHolds + kFades || !R32(kPlayerObjects + player * 4)) {
        s.on = false;
        return;
    }
    const uint32_t view = R32(kViews + player * 4);
    if (G<uint8_t>(kPaused) || !view) return;
    uint32_t item = AnyTexture();
    if (!item) return;
    uint32_t& texture = g_textures[player];
    if (s.fresh || !texture) {
        Picture picture = Draw(s.left, s.seed);
        if (texture) game::FillGreyTexture(texture, std::move(picture));
        else texture = game::MakeGreyTexture(std::move(picture));
        s.fresh = false;
    }
    if (!texture) return;
    const float alpha = kAlpha * Smooth(age / kComes) * (1 - Smooth((age - kComes - kHolds) / kFades));
    X86Context before = ctx;
    {
        Painter p(ctx, item, view, kRed);
        p.Use(texture);
        p.FadeAll(alpha);
        p.Cover(kSide, kRed, 0.5f);
    }
    EndSharp();
    ctx = before;
}
