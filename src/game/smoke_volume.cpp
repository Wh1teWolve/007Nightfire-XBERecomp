// VOLUMETRIC SMOKE: the smoke grenade makes a puff of the game's smoke sprite every few frames while it smokes
// (0xCD140, returning to 0x217DB), each from the can's place. Ours made again later from the puffs it made (to make the
// cloud last longer) are known by the same arguments: no other of the game's sprites grows from 0.2 to 5 m with that
// texture and those colours. With the option on, each is taken for the cloud (fx::SmokeCloud), which goes on while
// they come and fades out after (at least the puffs' own life, in frames), and the sprite itself is hidden.
#include "game/smoke_volume.h"

#include <cmath>
#include <cstdint>

#include "common/explosion_fx.h"
#include "common/options.h"
#include "kernel/memory.h"

namespace {

constexpr uint32_t kSmokeGrenade = 0x217DB;  // where the grenade's call returns to
// its arguments: a pointer to the can's place, sizes first and last, texture, a count, colours, the puff's life
constexpr uint32_t kPlace = 0x08, kSizes = 0x14, kTexture = 0x1C, kCount = 0x20, kColours = 0x24, kLife = 0x2C;
constexpr uint32_t kSmallest = 0x3E4CCCCD, kLargest = 0x40A00000, kSmoke = 0x200001F, kGrey = 0x404040FF;

bool GrenadePuff(X86Context& ctx) {
    using kernel::R32;
    if (R32(ctx.esp) == kSmokeGrenade) return true;
    return R32(ctx.esp + kTexture) == kSmoke && R32(ctx.esp + kSizes) == kSmallest && R32(ctx.esp + kSizes + 4) == kLargest &&
           R32(ctx.esp + kCount) == 0x0B && R32(ctx.esp + kColours) == kGrey && R32(ctx.esp + kColours + 4) == kGrey;
}
constexpr float kFramesASecond = 60;

}  // namespace

bool game::SmokeVolume(X86Context& ctx) {
    if (!VolumetricSmoke() || !GrenadePuff(ctx)) return false;
    uint32_t at = kernel::R32(ctx.esp + kPlace);
    if (at < 0x10000) return false;
    const float* p = &kernel::G<float>(at);
    float place[3] = {p[0], p[1], p[2]};
    if (!std::isfinite(place[0]) || !std::isfinite(place[1]) || !std::isfinite(place[2])) return false;
    float seconds = float(kernel::G<uint16_t>(ctx.esp + kLife)) / kFramesASecond;
    // steps through the cloud for each pixel: fewer for weaker cards
    uint32_t quality = g_smoke_key == 1 ? kSurfaceHigh : SurfaceQuality();  // Numpad 6's: the most
    // HIGH twice MEDIUM's: the wisps at its edge, thinner than a step of 18 through it, blurred into fuzz
    int steps = quality == kSurfaceLow ? 8 : quality == kSurfaceMedium ? 18 : 36;
    fx::SmokeCloud(place, seconds, steps);
    return true;
}
