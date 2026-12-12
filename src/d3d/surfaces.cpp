#include "d3d/surfaces.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

#include "d3d/picture.h"
#include "gpu/shaders.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

// The classes by colour and evenness come from 007 Nightfire Remastered (MIT, third_party/nightfire_remastered).
namespace gpu::surfaces {

namespace {

constexpr uint32_t kSmallest = 32;
constexpr uint32_t kLargest = 1024;

// by the texture pack's name of the texture, where its pixels do not tell
const std::unordered_map<uint64_t, Kind> kListed = {
#include "d3d/surface_list.inc"
};

struct Colour {
    float r, g, b;
};

Colour At(const Picture& p, uint32_t x, uint32_t y) {
    uint32_t v = p.px[size_t(y) * p.w + x];
    return {float(v >> 16 & 0xFF) / 255, float(v >> 8 & 0xFF) / 255, float(v & 0xFF) / 255};
}

float Apart(Colour a, Colour b) { return std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b); }

// its opposite edges meet: a wall's or a floor's, not a sign's or a character's
bool Tiles(const Picture& p) {
    float seam = 0;
    for (uint32_t y = 0; y < p.h; y++) seam += Apart(At(p, 0, y), At(p, p.w - 1, y));
    for (uint32_t x = 0; x < p.w; x++) seam += Apart(At(p, x, 0), At(p, x, p.h - 1));
    seam /= float(p.w + p.h);
    float inner = 0;
    for (uint32_t y = 1; y < p.h; y++) {
        for (uint32_t x = 1; x < p.w; x++) inner += Apart(At(p, x, y), At(p, x - 1, y));
    }
    inner /= float((p.w - 1) * (p.h - 1));
    constexpr float kRougher = 1.6f;
    constexpr float kSlack = 0.03f;
    return seam <= inner * kRougher + kSlack;
}

bool Solid(const Picture& p) {
    constexpr uint32_t kOpaque = 250;
    constexpr size_t kMostClear = 50;  // one in this many
    auto clear = std::count_if(p.px.begin(), p.px.end(), [](uint32_t v) { return v >> 24 < kOpaque; });
    return size_t(clear) * kMostClear <= p.px.size();
}

struct Look {
    Colour mean{};
    float brightness = 0;
    float uneven = 0;  // the brightness's standard deviation
    float saturation = 0;
    float hue = 0;  // 0 to 1 from red
};

Look LookOf(const Picture& p) {
    Look l;
    float squares = 0;
    for (uint32_t y = 0; y < p.h; y++) {
        for (uint32_t x = 0; x < p.w; x++) {
            Colour c = At(p, x, y);
            float v = 0.299f * c.r + 0.587f * c.g + 0.114f * c.b;
            l.mean.r += c.r;
            l.mean.g += c.g;
            l.mean.b += c.b;
            l.brightness += v;
            squares += v * v;
        }
    }
    float n = float(p.px.size());
    l.mean = {l.mean.r / n, l.mean.g / n, l.mean.b / n};
    l.brightness /= n;
    l.uneven = std::sqrt(std::max(0.0f, squares / n - l.brightness * l.brightness));
    auto [r, g, b] = l.mean;
    float most = std::max({r, g, b});
    float spread = most - std::min({r, g, b});
    if (spread <= 0) return l;
    l.saturation = spread / most;
    float sixth = most == r ? (g - b) / spread + 6 : most == g ? (b - r) / spread + 2 : (r - g) / spread + 4;
    l.hue = std::fmod(sixth, 6.0f) / 6;
    return l;
}

Kind Judge(const Look& l) {
    if (l.brightness > 0.58f && l.saturation < 0.2f) return l.mean.b >= l.mean.r ? Kind::Snow : Kind::None;
    bool green = l.hue > 0.16f && l.hue < 0.45f && l.mean.g >= l.mean.r && l.mean.g >= l.mean.b;
    if (l.saturation > 0.15f && green) return Kind::Ground;
    bool brown = l.hue > 0.02f && l.hue < 0.15f && l.saturation < 0.75f && l.brightness < 0.6f;
    if (l.saturation > 0.15f && brown) return Kind::Ground;
    return l.saturation < 0.2f && l.brightness > 0.08f ? Kind::Stone : Kind::None;
}

Kind Look(const TextureDesc& d, const uint8_t* guest, const uint32_t* palette) {
    auto fits = [](uint32_t side) { return side >= kSmallest && side <= kLargest; };
    if (d.cube || d.depth > 1 || d.linear || Format(d.format).depth || !fits(d.width) || !fits(d.height)) {
        return Kind::None;
    }
    // the name texturedumper::Key gives it, with no pack in use too
    uint32_t shape[] = {d.format, d.width, d.height};
    uint64_t key = Hash(guest, LevelSize(d, 0), Hash(shape, sizeof(shape)));
    if (palette) key = Hash(palette, 256 * sizeof(uint32_t), key);
    if (auto it = kListed.find(key); it != kListed.end()) return it->second;
    static std::unordered_map<uint64_t, Kind> seen;
    auto [it, fresh] = seen.try_emplace(key, Kind::None);
    Picture p;
    if (fresh && DecodePicture(d, guest, palette, p) && Solid(p) && Tiles(p)) it->second = Judge(LookOf(p));
    return it->second;
}

}  // namespace

Kind Of(Found& found, const TextureDesc& d, const uint32_t* palette) {
    if (!found.known) {
        found = {true, Look(d, static_cast<const uint8_t*>(kernel::HostPtr(d.data)), palette)};
    }
    return found.kind;
}

void Weather::Saw(Kind kind, uint64_t present) {
    if (kind == Kind::Flake) seen_[0] = present;
    if (kind == Kind::Ripple) seen_[1] = present;
}

float Weather::Share(int which, uint64_t present) {
    constexpr uint64_t kLately = 30;  // presents
    constexpr float kEase = 0.02f;    // of the way, a present
    bool on = seen_[which] && present - seen_[which] < kLately;
    if (eased_[which] != present) share_[which] += (float(on) - share_[which]) * kEase;
    eased_[which] = present;
    return share_[which];
}

}  // namespace gpu::surfaces
