// The game's messages (0xD1D70) wait in lists by kind. What was picked up (kind 6) never gets there while its notices
// are drawn by the host; the subtitles (kinds 4 and 5) do, as the game splits and times them (src/game/game_options.cpp).
#include "common/captions.h"

#include <cstring>

#include "common/options.h"
#include "game/mission_notice.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

// 0xD1D70, cdecl (player, sub, kind, text, 0, frames)
constexpr uint32_t kPlayer = 4, kKind = 12, kText = 16, kFrames = 24;
constexpr uint32_t kPickedUp = 6;
constexpr uint32_t kMultiplayer = 0x260018, kHumans = 0x260044;
constexpr float kFrameRate = 60;
constexpr size_t kMostText = 400;

}  // namespace

X86_EXTERN_FUNC(__imp__sub_000D1D70);
X86_FUNC(sub_000D1D70) {
    constexpr uint32_t kOfKeypad = 0xD1B6A;  // a lock's code, which its page shows (code_page.cpp)
    if (R32(ctx.esp) == kOfKeypad) return kernel::Return(ctx, 0, 0);
    uint32_t text = R32(ctx.esp + kText);
    if (game::TakeMissionEnd(ctx, R32(ctx.esp + kKind), text)) return kernel::Return(ctx, 0, 0);
    // in split screen each has their own view to tell it in
    bool alone = !R32(kMultiplayer) || R32(kHumans) <= 1;
    if (!game::Opt().sharp_pickups || R32(ctx.esp + kKind) != kPickedUp || !text || !alone)
        return __imp__sub_000D1D70(ctx, base);
    if (G<int8_t>(ctx.esp + kPlayer) == 0)
        captions::Pickup({&G<char>(text), strnlen(&G<char>(text), kMostText)}, float(R32(ctx.esp + kFrames) & 0xFFFF) / kFrameRate);
    kernel::Return(ctx, 0, 0);
}
