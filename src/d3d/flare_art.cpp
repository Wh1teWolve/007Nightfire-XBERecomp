#include "d3d/flare_art.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

namespace gpu::sharp {
namespace {

using Light = std::array<float, 3>;  // as in a texel, 0 to 255

struct Flare {
    uint64_t picture;
    float middle;  // of its side, across and down alike: a quarter of one has it in its last corner
    bool rays;
};
constexpr Flare kFlares[] = {
    {0xfa122f6c1473e046, 1, false},     // Flare1
    {0x58df418fddc0a10f, 1, false},     // Flare2
    {0x8983b1ca2530ad62, 0.5f, false},  // Flare3
    {0x1378f7ca05dc155e, 1, false},     // Flare4
    {0x2caf50e91c651894, 0.49f, true},  // flaresun2, the sun itself
};
constexpr uint32_t kSide = 512;     // of the picture made
constexpr float kNear = 0.45f;      // texels: those as far from the middle as a place are its light
constexpr float kFade = 0.35f;      // texels: a disc that reaches the picture's edge ends before it
constexpr int kSteps = 16;          // of the light by distance, to a texel
constexpr int kAlong = 4;           // texels along a ray, either way, that are one light

Light Of(uint32_t c) { return {float(c >> 16 & 0xFF), float(c >> 8 & 0xFF), float(c & 0xFF)}; }

// the light so far from the middle, in steps
std::vector<Light> ByDistance(const std::vector<uint32_t>& texels, uint32_t side, float middle) {
    std::vector<Light> sum(size_t(float(side) * 1.5f * kSteps) + 2);
    std::vector<float> weight(sum.size());
    for (uint32_t y = 0; y < side; y++) {
        for (uint32_t x = 0; x < side; x++) {
            const float far = std::hypot(float(x) + 0.5f - middle, float(y) + 0.5f - middle) * kSteps;
            const Light light = Of(texels[y * side + x]);
            const int reach = int(kNear * 4 * kSteps);  // the farther ones count where none is nearer
            for (int i = std::max(int(far) - reach, 0); i <= int(far) + reach && i < int(sum.size()); i++) {
                const float off = (float(i) - far) / (kNear * kSteps), w = std::exp(-off * off) + 1e-7f;
                for (int k = 0; k < 3; k++) sum[size_t(i)][size_t(k)] += light[size_t(k)] * w;
                weight[size_t(i)] += w;
            }
        }
    }
    for (size_t i = 0; i < sum.size(); i++)
        for (float& v : sum[i]) v /= std::max(weight[i], 1e-9f);
    return sum;
}

Light At(const std::vector<Light>& steps, float far) {
    const float at = std::min(far * kSteps, float(steps.size()) - 1.001f), t = at - std::floor(at);
    const Light &a = steps[size_t(at)], &b = steps[size_t(at) + 1];
    return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
}

// between four texels' lights, black past the edge
Light Between(const std::vector<Light>& from, uint32_t side, float x, float y) {
    x -= 0.5f, y -= 0.5f;
    const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
    const float tx = x - float(x0), ty = y - float(y0);
    Light out{};
    for (int i = 0; i < 4; i++) {
        const int px = x0 + i % 2, py = y0 + i / 2;
        if (px < 0 || py < 0 || px >= int(side) || py >= int(side)) continue;
        const float w = (i % 2 ? tx : 1 - tx) * (i / 2 ? ty : 1 - ty);
        for (size_t k = 0; k < 3; k++) out[k] += from[size_t(py) * side + size_t(px)][k] * w;
    }
    return out;
}

// 0 to 1, another for each place
float Speck(uint32_t x, uint32_t y) {
    uint32_t h = x * 0x9E3779B1u ^ y * 0x85EBCA77u;
    h = (h ^ h >> 15) * 0x2C1B3C6Du;
    h = (h ^ h >> 12) * 0x297A2D39u;
    return float((h ^ h >> 15) >> 8) / float(1 << 24);
}

}  // namespace

bool DrawFlare(uint64_t picture, const std::vector<uint32_t>& texels, uint32_t side, uint32_t& scale, std::vector<uint32_t>& out) {
    const Flare* flare = std::ranges::find(kFlares, picture, &Flare::picture);
    if (flare == std::end(kFlares) || !side || side > kSide || texels.size() != size_t(side) * side) return false;
    scale = kSide / side;
    const float middle = flare->middle * float(side);
    const std::vector<Light> round = ByDistance(texels, side, middle);
    std::vector<Light> rays;  // what is brighter or darker than all as far out
    if (flare->rays) {
        rays.resize(texels.size());
        for (uint32_t i = 0; i < rays.size(); i++) {
            const Light own = Of(texels[i]), all = At(round, std::hypot(float(i % side) + 0.5f - middle, float(i / side) + 0.5f - middle));
            for (size_t k = 0; k < 3; k++) rays[i][k] = own[k] - all[k];
        }
    }
    out.resize(size_t(kSide) * kSide);
    for (uint32_t y = 0; y < kSide; y++) {
        for (uint32_t x = 0; x < kSide; x++) {
            const float dx = (float(x) + 0.5f) / float(scale) - middle, dy = (float(y) + 0.5f) / float(scale) - middle;
            const float far = std::hypot(dx, dy);
            Light light = At(round, far);
            if (flare->rays && far > 0.01f) {
                float all = 0;
                Light sum{};
                for (int i = -kAlong * 2; i <= kAlong * 2; i++) {
                    const float t = float(i) / 2, w = std::exp(-t * t / 6), to = far + t;
                    if (to < 0) continue;
                    const Light one = Between(rays, side, middle + dx / far * to, middle + dy / far * to);
                    for (size_t k = 0; k < 3; k++) sum[k] += one[k] * w;
                    all += w;
                }
                for (size_t k = 0; k < 3; k++) light[k] += sum[k] / all;
            }
            const float left = middle - far;
            const float shown = flare->rays ? 1 : std::clamp(left / kFade, 0.0f, 1.0f), speck = Speck(x, y);
            uint32_t c = texels[0] & 0xFF000000;
            for (size_t k = 0; k < 3; k++) {
                const float v = light[k] * shown;
                c |= uint32_t(std::clamp(v < 0.05f ? 0 : v + speck, 0.0f, 255.0f)) << (16 - 8 * k);
            }
            out[size_t(y) * kSide + x] = c;
        }
    }
    return true;
}

}  // namespace gpu::sharp
