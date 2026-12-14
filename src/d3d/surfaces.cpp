#include "d3d/surfaces.h"

#include <atomic>
#include <unordered_map>
#include <utility>

#include "common/options.h"
#include "d3d/occlusion.h"
#include "gpu/shaders.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

namespace gpu::surfaces {

namespace {

constexpr uint32_t kSmallest = 16;
constexpr uint32_t kLargest = 1024;

// by the texture pack's name of the texture; tools/surfaces/make_list.py makes the list
const std::unordered_map<uint64_t, Kind> kListed = {
#include "d3d/surface_list.inc"
};

// what Add brought
struct Added {
    Kind kind;
    std::atomic<uint64_t> key{0};
} g_added[] = {{Kind::Gold}, {Kind::Gold}, {Kind::Steel}, {Kind::SteelHeldFamas}, {Kind::SteelSight}, {Kind::SteelPcP99}, {Kind::LensP90}};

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
    for (const Added& added : g_added)
        if (added.key == key) return added.kind;
    return Kind::None;
}

}  // namespace

void Add(Kind kind, uint32_t width, uint32_t height, const uint8_t* dxt) {
    constexpr uint32_t kDxt1 = 0x0C;
    uint32_t shape[] = {kDxt1, width, height};
    uint64_t key = Hash(dxt, width * height / 2, Hash(shape, sizeof(shape)));
    for (Added& added : g_added) {
        if (added.kind != kind || (added.key && added.key != key && kind == Kind::Gold)) continue;
        added.key = key;
        return;
    }
}

Kind Of(Found& found, const TextureDesc& d, const uint32_t* palette) {
    if (!found.known) {
        found = {true, Look(d, static_cast<const uint8_t*>(kernel::HostPtr(d.data)), palette)};
    }
    return found.kind;
}

void Seen::Saw(Kind kind, uint64_t present) {
    kinds_ |= 1ull << uint32_t(kind);
    if (kind == Kind::Flake) seen_[0] = present;
    if (kind == Kind::Ripple) seen_[1] = present;
}

bool Seen::Work(float* more, uint64_t present) {
    constexpr float kNoWeather = 0.01f;  // the eased share never quite gets to none
    constexpr auto bit = [](Kind kind) { return 1ull << uint32_t(kind); };
    constexpr uint64_t kSolid = bit(Kind::Ice) | bit(Kind::Polished) | bit(Kind::Snow) | bit(Kind::Ground) |
                                bit(Kind::Stone) | bit(Kind::Metal);
    const float* on = more + (kSurfaceWeatherAt - 1) * 4;
    float* weather = more + kSurfaceWeatherAt * 4;
    for (int i = 0; i < 2; i++) {
        float share = Share(i, present);
        weather[1 + i] *= share < kNoWeather ? 0 : share;
    }
    uint64_t wanted = 0;
    if (on[1] > 0) wanted |= bit(Kind::Water);
    if (on[2] > 0) wanted |= bit(Kind::Ice) | bit(Kind::Polished) | bit(Kind::Metal);
    if (weather[2] > 0) wanted |= bit(Kind::Ground) | bit(Kind::Stone);
    if (weather[0] > 0) wanted |= bit(Kind::Snow);
    if (on[3] > 0) wanted |= kSolid;
    return (std::exchange(kinds_, 0) & wanted) || weather[1] > 0;
}

bool Seen::Drew(Kind kind) {
    uint64_t bit = 1ull << uint32_t(kind);
    bool drawn = kinds_ & bit;
    kinds_ &= ~bit;
    return drawn;
}

float Seen::Share(int which, uint64_t present) {
    constexpr uint64_t kLately = 30;  // presents
    constexpr float kEase = 0.02f;    // of the way, a present
    bool on = seen_[which] && present - seen_[which] < kLately;
    if (eased_[which] != present) share_[which] += (float(on) - share_[which]) * kEase;
    eased_[which] = present;
    return share_[which];
}

bool CountsWater(uint32_t kind) {
    return kind == uint32_t(Kind::Water) && game::Opt().water && game::SurfaceQuality() != game::kSurfaceHigh;
}

bool WaterSight::Drawn(uint64_t present) {
    constexpr uint64_t kGap = 2;    // frames without any: water that comes back is taken as seen until it is counted
    constexpr uint64_t kHold = 30;  // more than the counts are late by
    if (present > drawn_ + kGap) seen_ = present;
    drawn_ = present;
    return present - seen_ < kHold;
}

void WaterSight::Counted(bool any) {
    if (any) seen_ = drawn_;
}

}  // namespace gpu::surfaces
