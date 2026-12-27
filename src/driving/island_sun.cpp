#include "d3d/sky.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// Island Infiltration's sun is in its sky (d3d/sky.h), so the game's own is not drawn there: a blob of sixteen texels
// with a turning cross, the same one in every driving mission whose level has no picture of a moon.
namespace {

constexpr uint32_t kSuns = 0x04;        // pointer, of the object that draws them
constexpr uint32_t kSunList = 0x21CC;   // which of its lists this frame's are in
constexpr uint32_t kSunCount = 0x21C0;  // a number for each list

}  // namespace

// draws this frame's suns, thiscall; 0x9E540 adds the cross to the ones counted here
X86_EXTERN_FUNC(__imp__sub_0009E720);
X86_FUNC(sub_0009E720) {
    if (gpu::sky::IslandLately()) {
        const uint32_t suns = kernel::R32(ctx.ecx + kSuns);
        kernel::W32(suns + kSunCount + kernel::R32(suns + kSunList) * 4, 0);
    }
    __imp__sub_0009E720(ctx, base);
}
