// The dancer in the pause menu is a film of 128 x 128 texels added to the screen at four times that size and more, so
// her outline is a row of steps. Each picture of the film is enlarged here as it comes: the outline is smoothed and cut
// firm again at the new size, and the fire in it is carried out to the new edge.
#include "game/pause_dancer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

#include "common/guest_call.h"
#include "common/options.h"
#include "common/save_keep.h"
#include "game/blood_texture.h"
#include "gpu/texture.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kSprite = 0xE6790;  // cdecl (x, y, w, h, u, v, uw, vh, colour)
constexpr uint32_t kFlush = 0xE6030, kBlendNow = 0x2C6F90, kAdd = 1;
constexpr uint32_t kSetTexture = 0x103EB0;  // D3DDevice_SetTexture (stage, texture)
constexpr uint32_t kTextureSet = 0x2C6F84, kNone = 0xFFFFFFFF;  // the number of the texture last set
constexpr uint32_t kTextures = 0x2CC400, kTextureSize = 0x24, kMostTextures = 0x800, kSizes = 4;
constexpr uint32_t kLinearColours = 0x12;  // D3DFMT_LIN_A8R8G8B8

constexpr int kFilm = 128, kScale = 4, kSide = kFilm * kScale;

uint32_t g_texture = 0;
save::Keep g_keep{g_texture};
std::vector<uint32_t> g_last;  // the film's picture the texture has

using Plane = std::vector<float>;  // kFilm x kFilm

void Blur(Plane& p, float sigma) {
    constexpr int kReach = 4;
    std::array<float, kReach + 1> weights;
    float sum = 0;
    for (int i = 0; i <= kReach; i++) {
        weights[size_t(i)] = std::exp(-float(i * i) / (2 * sigma * sigma));
        sum += weights[size_t(i)] * (i ? 2 : 1);
    }
    for (float& w : weights) w /= sum;
    std::vector<float> line(kFilm + 2 * kReach);
    for (int step : {1, kFilm}) {
        for (int l = 0; l < kFilm; l++) {
            float* at = &p[size_t(l) * (step == 1 ? kFilm : 1)];
            for (int i = 0; i < int(line.size()); i++) line[size_t(i)] = at[std::clamp(i - kReach, 0, kFilm - 1) * step];
            for (int i = 0; i < kFilm; i++) {
                const float* m = &line[size_t(i + kReach)];
                float v = *m * weights[0];
                for (int k = 1; k <= kReach; k++) v += (m[k] + m[-k]) * weights[size_t(k)];
                at[i * step] = v;
            }
        }
    }
}

// kSide x kSide, through a cubic curve
Plane Enlarge(const Plane& in) {
    float taps[kScale][4];
    for (int i = 0; i < kScale; i++) {
        float t = (float(i) + 0.5f) / kScale - 0.5f, f = t < 0 ? t + 1 : t;
        float u = f * f, c = u * f;
        taps[i][0] = (-f + 2 * u - c) / 2, taps[i][1] = (2 - 5 * u + 3 * c) / 2;
        taps[i][2] = (f + 4 * u - 3 * c) / 2, taps[i][3] = (c - u) / 2;
    }
    auto first = [](int i) { return i / kScale - (i % kScale < kScale / 2 ? 2 : 1); };
    auto within = [](int i) { return size_t(std::clamp(i, 0, kFilm - 1)); };
    Plane wide(size_t(kSide) * kFilm), out(size_t(kSide) * kSide);
    for (size_t y = 0; y < kFilm; y++) {
        for (int x = 0; x < kSide; x++) {
            const float* w = taps[x % kScale];
            float v = 0;
            for (int k = 0; k < 4; k++) v += in[y * kFilm + within(first(x) + k)] * w[k];
            wide[y * kSide + size_t(x)] = v;
        }
    }
    for (int y = 0; y < kSide; y++) {
        const float* w = taps[y % kScale];
        const float* rows[4];
        for (int k = 0; k < 4; k++) rows[k] = &wide[within(first(y) + k) * kSide];
        float* to = &out[size_t(y) * kSide];
        for (int x = 0; x < kSide; x++) to[x] = rows[0][x] * w[0] + rows[1][x] * w[1] + rows[2][x] * w[2] + rows[3][x] * w[3];
    }
    return out;
}

void Draw(const std::vector<uint32_t>& film) {
    constexpr uint32_t kLit = 45;  // of 255: the film is black round her
    constexpr float kEdge = 0.36f, kFirm = 5;
    constexpr float kOutline = 0.75f, kSpread = 1.3f;  // texels
    Plane shape(film.size()), colours[3], weight;
    for (size_t i = 0; i < film.size(); i++) {
        uint32_t c = film[i];
        shape[i] = std::max({c & 0xFF, c >> 8 & 0xFF, c >> 16 & 0xFF}) > kLit ? 1.0f : 0.0f;
    }
    weight = shape;
    Blur(weight, kSpread);
    for (int k = 0; k < 3; k++) {
        Plane& p = colours[k];
        p.resize(film.size());
        for (size_t i = 0; i < film.size(); i++) p[i] = float(film[i] >> (8 * k) & 0xFF) * shape[i];
        Plane spread = p;
        Blur(spread, kSpread);
        // her own colours where there are any, and what is next to them past the edge
        for (size_t i = 0; i < film.size(); i++) {
            if (shape[i] == 0) p[i] = weight[i] > 0.001f ? spread[i] / weight[i] : 0;
        }
        p = Enlarge(p);
    }
    Blur(shape, kOutline);
    shape = Enlarge(shape);
    static const std::vector<uint32_t> across = [] {
        std::vector<uint32_t> at(kSide);
        for (uint32_t i = 0; i < kSide; i++) at[i] = game::Swizzled(i, 0, kSide, kSide);
        return at;
    }();
    uint32_t* texels = &G<uint32_t>(mem::VirtualFromPhysical(R32(g_texture + 4)));
    for (size_t y = 0; y < kSide; y++) {
        uint32_t down = across[y] << 1;
        for (size_t x = 0; x < kSide; x++) {
            size_t i = y * kSide + x;
            float light = std::clamp((shape[i] - kEdge) * kFirm + 0.5f, 0.0f, 1.0f);
            uint32_t c = 0xFF000000;
            if (light > 0) {
                for (int k = 0; k < 3; k++) c |= uint32_t(std::clamp(colours[k][i] * light, 0.0f, 255.0f)) << (8 * k);
            }
            texels[across[x] | down] = c;
        }
    }
    gpu::MarkDirty(g_texture);
}

// the film's picture that is set, when it is hers
bool Film(std::vector<uint32_t>& out) {
    uint32_t number = R32(kTextureSet);
    if (number >= kMostTextures || R32(kBlendNow) != kAdd) return false;
    uint32_t entry = kTextures + number * kTextureSize, texture = R32(entry);
    if (!texture || G<uint16_t>(entry + kSizes) != kFilm || G<uint16_t>(entry + kSizes + 2) != kFilm) return false;
    if ((R32(texture + 12) >> 8 & 0xFF) != kLinearColours) return false;
    uint32_t pitch = ((R32(texture + 16) >> 24) + 1) * 64, data = mem::VirtualFromPhysical(R32(texture + 4));
    if (pitch < kFilm * 4) return false;
    out.resize(kFilm * kFilm);
    for (uint32_t y = 0; y < kFilm; y++) std::memcpy(&out[y * kFilm], &G<uint8_t>(data + y * pitch), kFilm * 4);
    return true;
}

}  // namespace

bool game::DrawDancer(X86Context& ctx) {
    static bool drawing = false;
    static std::vector<uint32_t> film;
    if (drawing || !Opt().sharp_art || !Film(film)) return false;
    if (!g_texture) {
        g_texture = MakeColourTexture(kSide, kSide);
        g_last.clear();
    }
    if (!g_texture) return false;
    if (film != g_last) {
        Draw(film);
        g_last = film;
    }
    uint32_t args[9];
    for (uint32_t i = 0; i < 9; i++) args[i] = R32(ctx.esp + 4 + i * 4);
    // the film's places are in texels, and those of a texture like this one are shares of it
    for (uint32_t i = 4; i < 8; i++) args[i] = Bits(std::bit_cast<float>(args[i]) / kFilm);
    X86Context before = ctx;
    drawing = true;
    kernel::CallGuest(ctx, kFlush, {});
    kernel::CallGuest(ctx, kSetTexture, {0, g_texture});
    kernel::CallGuest(ctx, kSprite, args, 9);
    kernel::CallGuest(ctx, kFlush, {});
    kernel::W32(kTextureSet, kNone);
    drawing = false;
    ctx = before;
    kernel::Return(ctx, ctx.eax, 0);
    return true;
}
