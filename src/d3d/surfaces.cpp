#include "d3d/surfaces.h"

#include <atomic>
#include <cstring>
#include <unordered_map>
#include <utility>

#include "common/options.h"
#include "core/log.h"
#include "d3d/occlusion.h"
#include "gpu/shaders.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

namespace gpu::surfaces {

namespace {

constexpr uint32_t kSmallest = 16;
constexpr uint32_t kLargest = 4096;
// tools/retrowars/retro_maps.py makes these pictures; the mark is their first block
constexpr uint32_t kTiledWidth = 2048, kTiledHeight = 1024;
constexpr char kTiledMark[] = "RWGROUND";
constexpr uint32_t kPondSide = 256;  // and its fountain's water (tools/pc_maps/convert.py's POND_MARK)
constexpr char kPondMark[] = "\x86\x19\x65\x11POND";

// by the texture pack's name of the texture; tools/surfaces/make_list.py makes the list
const std::unordered_map<uint64_t, Kind> kListed = {
#include "d3d/surface_list.inc"
};

// the chrome walls of Sub Pen's lit tunnel to bays 12 and 13 (METALTHIN_chromeflat, of its own there): a glare of
// mirrors under its lamps (his ask)
constexpr uint32_t kLevel = 0x1F658C;
constexpr uint32_t kCountdown = 0x07000014, kCountdownEnd = 0x07000016;  // its first and last part
constexpr uint32_t kSubPen = 0x07000025;
constexpr uint64_t kSubPenTunnel = 0xce179724a7672b0c;
// Chain Reaction's old power station: grime all over, so nothing of it mirrors the scene (their ask); water still does
constexpr uint32_t kChainReaction = 0x0700000C, kChainReactionTwo = 0x0700000D;
// the water of Phoenix Base's pool, the pit in its middle, and of Sub Pen's pens round the submarines (his ask): the
// twelve frames of the grey ripples the game turns through, and the pool's bottom. Water on these two maps alone.
constexpr uint32_t kPhoenixBase = 0x07000026;
constexpr uint64_t kPenWater[] = {0x1c73959ce06f586f, 0x2c7efd69736ccaa2, 0x4c011b753173c98e, 0x4f6fb420954bf751,
                                  0x5270e55dc0e0074e, 0x536af01d8e590dc3, 0x541672bd58638b19, 0x55cad55835410d28,
                                  0x584d9717cf0b4f1a, 0xbd5deca496455b88, 0xe672ec70a9ad4253, 0xfdcaa083ae3f2408,
                                  0x4fe3a0e83bc8b852};
enum Bound : uint8_t { kAll, kSubPenMatte, kPenWaterBound };

// what Add brought
struct Added {
    Kind kind;
    std::atomic<uint64_t> key{0};
} g_added[] = {{Kind::Gold}, {Kind::Gold}, {Kind::Steel}, {Kind::SteelHeldFamas}, {Kind::SteelSight}, {Kind::SteelPcP99}, {Kind::LensP90},
                 {Kind::Glow}, {Kind::Glow}, {Kind::Glow}, {Kind::Glow}, {Kind::SteelSg}, {Kind::LensSg}, {Kind::LensBow}, {Kind::LensMgl}, {Kind::LensXm}, {Kind::LensLauncher}, {Kind::LensLauncher}, {Kind::Glow}, {Kind::LensAiAw}, {Kind::LensAw50f}, {Kind::LensDragunov},
                 {Kind::LensAug}, {Kind::LensL85a1}, {Kind::LensTar21}, {Kind::LensRpg7}, {Kind::LensXm8},
                 {Kind::LensRwP90}, {Kind::LensGrapple}, {Kind::SteelRwEagle}, {Kind::SteelOwn}, {Kind::SteelOwn},
                 {Kind::Glow}, {Kind::Glow}, {Kind::Glow}};

Kind Look(const TextureDesc& d, const uint8_t* guest, const uint32_t* palette, uint8_t& bound) {
    auto fits = [](uint32_t side) { return side >= kSmallest && side <= kLargest; };
    if (d.width == kTiledWidth && d.height == kTiledHeight && !d.cube && !std::memcmp(guest, kTiledMark, 8)) return Kind::TiledGround;
    if (d.width == kPondSide && d.height == kPondSide && !d.cube && !std::memcmp(guest, kPondMark, 8)) return Kind::Water;
    if (d.cube || d.depth > 1 || d.linear || Format(d.format).depth || !fits(d.width) || !fits(d.height)) {
        return Kind::None;
    }
    // the name texturedumper::Key gives it, with no pack in use too
    uint32_t shape[] = {d.format, d.width, d.height};
    uint64_t key = Hash(guest, LevelSize(d, 0), Hash(shape, sizeof(shape)));
    if (palette) key = Hash(palette, 256 * sizeof(uint32_t), key);
    bound = key == kSubPenTunnel ? kSubPenMatte : kAll;
    for (uint64_t water : kPenWater)
        if (key == water) bound = kPenWaterBound;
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
        if (added.kind != kind || (added.key && added.key != key && (kind == Kind::Gold || kind == Kind::Glow || kind == Kind::SteelOwn || kind == Kind::LensLauncher))) continue;
        added.key = key;
        return;
    }
    LOGR("surfaces: no room for a picture of kind %u", uint32_t(kind));
}

Kind Of(Found& found, const TextureDesc& d, const uint32_t* palette) {
    if (!found.known) {
        found.kind = Look(d, static_cast<const uint8_t*>(kernel::HostPtr(d.data)), palette, found.bound);
        found.known = true;
    }
    if (found.kind == Kind::Polished || found.kind == Kind::Metal || found.kind == Kind::Pane || found.kind == Kind::Ice) {
        const uint32_t level = kernel::R32(kLevel);
        if (level == kChainReaction || level == kChainReactionTwo) return Kind::None;
    }
    // the walls of Phoenix Base and of Countdown are metal and painted panels from end to end, Countdown's doors too:
    // none mirrors the room (their ask)
    if (found.kind == Kind::Polished || found.kind == Kind::Metal) {
        const uint32_t level = kernel::R32(kLevel);
        if (level == kPhoenixBase || (level >= kCountdown && level <= kCountdownEnd)) return Kind::None;
    }
    if (found.bound == kSubPenMatte && kernel::R32(kLevel) == kSubPen) return Kind::None;
    if (found.bound == kPenWaterBound) {
        uint32_t level = kernel::R32(kLevel);
        return level == kPhoenixBase || level == kSubPen ? Kind::Water : found.kind;
    }
    return found.kind;
}

// none for the kinds past the last bit, which nobody asks after
static constexpr uint64_t SeenBit(Kind kind) { return uint32_t(kind) < 64 ? 1ull << uint32_t(kind) : 0; }

void Seen::Saw(Kind kind, uint64_t present) {
    kinds_ |= SeenBit(kind);
    if (kind == Kind::Flake) seen_[0] = present;
    if (kind == Kind::Ripple) seen_[1] = present;
}

bool Seen::Work(float* more, uint64_t present) {
    constexpr float kOpenSea = 4000;      // drawn by the pass alone, whatever the level draws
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
    if (on[1] > kOpenSea) return true;  // the view's surfaces are still to have theirs
    return (std::exchange(kinds_, 0) & wanted) || weather[1] > 0;
}

bool Seen::Drew(Kind kind) {
    uint64_t bit = SeenBit(kind);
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

// Under the windows of Countdown's first corridors the daylight on the floor is the water's own picture, faintly added.
bool OnlySheen(uint32_t kind, const Assembled& a) {
    constexpr uint8_t kFaint = 64;  // the sheen's are up to 52, the least of its water's draws have 255 somewhere
    if (kind != uint32_t(Kind::Water) || kernel::R32(kLevel) != kCountdown || !a.vertex_count) return false;
    for (size_t r = 0; r < std::size(a.elements); r++) {
        const auto& e = a.elements[r];
        if (!(a.regs >> r & 1) || e.format != kBgra) continue;
        const auto& vb = a.buffers[e.buffer];
        if (!vb.src || !vb.stride || uint64_t(a.vertex_count) * vb.stride > vb.bytes) return false;
        for (uint32_t v = 0; v < a.vertex_count; v++)
            if (vb.src[size_t(v) * vb.stride + e.offset + 3] >= kFaint) return false;
        return true;
    }
    return false;
}

bool CountsWater(uint32_t kind) {
    return kind == uint32_t(Kind::Water) && game::Opt().water && game::SurfaceQuality() != game::kSurfaceHigh;
}

bool UnderSea(uint32_t kind) { return kind == uint32_t(Kind::IslandSeaFar) && game::Opt().water; }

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
