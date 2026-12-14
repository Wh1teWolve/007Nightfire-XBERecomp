// The dancer in the pause menus is a film of 128 x 128 texels added to the screen at four times that size and more, so
// her outline is a row of steps. Each picture of the film is enlarged here as it comes: the outline is smoothed and cut
// firm again at the new size, and the fire in it is carried out to the new edge.
#include "common/dancer_film.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include "gpu/texture.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr int kFilm = game::kFilmSide, kSide = game::kSmoothSide, kScale = kSide / kFilm;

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

}  // namespace

void game::DrawSmooth(const std::vector<uint32_t>& film, uint32_t texture, FilmShape in) {
    constexpr uint32_t kLit = 45;      // of 255: the film is darker round her
    constexpr uint32_t kSolid = 0x9F;  // her alpha is 0xB0 and more, with a few dim steps down to 0 at her edge
    constexpr float kWhole = 0xB0;
    constexpr float kEdge = 0.36f, kFirm = 5;
    constexpr float kOutline = 0.75f, kSpread = 1.3f;  // texels
    Plane shape(film.size()), colours[4], weight, outline;
    for (size_t i = 0; i < film.size(); i++) {
        uint32_t c = film[i];
        bool her = in == FilmShape::kAlpha ? c >> 24 > kSolid : std::max({c & 0xFF, c >> 8 & 0xFF, c >> 16 & 0xFF}) > kLit;
        shape[i] = her ? 1.0f : 0.0f;
    }
    weight = outline = shape;
    if (in == FilmShape::kAlpha) {
        for (size_t i = 0; i < film.size(); i++) outline[i] = std::min(float(film[i] >> 24) / kWhole, 1.0f);
    }
    Blur(weight, kSpread);
    for (int k = 0; k < (in == FilmShape::kAlpha ? 4 : 3); k++) {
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
    Blur(outline, kOutline);
    outline = Enlarge(outline);
    // where the console keeps a texel: the bits of x and y interleaved
    static const std::vector<uint32_t> across = [] {
        std::vector<uint32_t> at(kSide);
        for (uint32_t i = 0; i < kSide; i++) {
            for (uint32_t b = 0; 1 << b < kSide; b++) at[i] |= (i >> b & 1) << 2 * b;
        }
        return at;
    }();
    uint32_t* texels = &G<uint32_t>(mem::VirtualFromPhysical(R32(texture + 4)));
    for (size_t y = 0; y < kSide; y++) {
        uint32_t down = across[y] << 1;
        for (size_t x = 0; x < kSide; x++) {
            size_t i = y * kSide + x;
            float light = std::clamp((outline[i] - kEdge) * kFirm + 0.5f, 0.0f, 1.0f);
            auto at = [&](int k, float by) { return uint32_t(std::clamp(colours[k][i] * by, 0.0f, 255.0f)) << (8 * k); };
            uint32_t c = 0xFF000000;
            if (in == FilmShape::kAlpha) {
                c = at(0, 1) | at(1, 1) | at(2, 1) | at(3, light);
            } else if (light > 0) {
                c |= at(0, light) | at(1, light) | at(2, light);
            }
            texels[across[x] | down] = c;
        }
    }
    gpu::MarkDirty(texture);
}

bool game::ReadFilm(uint32_t texture, std::vector<uint32_t>& out) {
    constexpr uint32_t kLinearColours = 0x12;  // D3DFMT_LIN_A8R8G8B8
    if ((R32(texture + 12) >> 8 & 0xFF) != kLinearColours) return false;
    uint32_t pitch = ((R32(texture + 16) >> 24) + 1) * 64, data = mem::VirtualFromPhysical(R32(texture + 4));
    if (pitch < kFilm * 4) return false;
    out.resize(kFilm * kFilm);
    for (uint32_t y = 0; y < kFilm; y++) std::memcpy(&out[y * kFilm], &G<uint8_t>(data + y * pitch), kFilm * 4);
    return true;
}
