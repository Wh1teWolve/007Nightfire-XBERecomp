// Countdown's last part has a guard come into the corridor behind the hall's door each time the last one is killed, with
// no end to them until Bond steps through the door: the level gives their maker no number of waves, which the game takes
// as 32000 (0x30625). They end after a few here, as the level's other makers' do.
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kLevel = 0x1F658C, kCountdownEnd = 0x07000016;
constexpr uint32_t kObjectData = 0xBC;
constexpr uint32_t kId = 0x04, kWaves = 0x0C;  // of the maker's data
constexpr uint32_t kCorridor = 2;
constexpr uint16_t kNoEnd = 0x7D00, kGuards = 5;  // one a wave

}  // namespace

// a guards' maker each frame, cdecl (its object)
X86_EXTERN_FUNC(__imp__sub_000324D0);
X86_FUNC(sub_000324D0) {
    const uint32_t object = R32(ctx.esp + 4), data = object ? R32(object + kObjectData) : 0;
    if (data && R32(kLevel) == kCountdownEnd && R32(data + kId) == kCorridor && G<uint16_t>(data + kWaves) == kNoEnd)
        G<uint16_t>(data + kWaves) = kGuards;
    __imp__sub_000324D0(ctx, base);
}
