#include "d3d/surfaces.h"

#include <unordered_map>

#include "gpu/shaders.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

namespace gpu::surfaces {

namespace {

constexpr uint32_t kSmallest = 32;
constexpr uint32_t kLargest = 1024;

// by the texture pack's name of the texture; tools/surfaces/make_list.py makes the list
const std::unordered_map<uint64_t, Kind> kListed = {
#include "d3d/surface_list.inc"
};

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
    return Kind::None;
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
