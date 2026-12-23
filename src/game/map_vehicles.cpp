// Gun Game, Infection and One in the Chamber are played without the maps' remote controlled tanks and helicopters.
// The setup's Mini Vehicles row (0x10000228, on the page whose handler is 0x8A0A0) shows Off and cannot be changed
// while one of them is chosen; the choice the player made stays kept for the other modes.

#include "common/guest_call.h"
#include "core/log.h"
#include "game/gun_game.h"
#include "game/menu_widgets.h"
#include "game/round_modes.h"
#include "kernel/memory.h"

namespace {

using kernel::R32;
using kernel::W32;

constexpr uint32_t kMiniVehicles = 0x260064;  // 0 Off, 1 tanks, 2 helicopters, 3 random
constexpr uint32_t kRow = 0x10000228;
constexpr uint32_t kTellWidget = 0x72820;  // (player, id, message, a, b)
constexpr uint32_t kSelect = 0x1E;         // value
constexpr uint32_t kConfirmed = 0x4B, kOpened = 0x4C;

bool NoVehicles() { return game::GunGame() || game::Sharpshooter() || game::RoundModeOn(); }

}  // namespace

// the setup page with Mini Vehicles, cdecl (player, ..., message at the fourth)
X86_EXTERN_FUNC(__imp__sub_0008A0A0);
X86_FUNC(sub_0008A0A0) {
    const uint32_t player = R32(ctx.esp + 4), message = R32(ctx.esp + 0x10);
    const uint32_t kept = R32(kMiniVehicles);
    __imp__sub_0008A0A0(ctx, base);
    if (!NoVehicles()) return;
    if (message == kConfirmed) W32(kMiniVehicles, kept);  // the row said Off: the player's own choice stays
    if (message != kOpened) return;
    const X86Context keep = ctx;
    kernel::CallGuest(ctx, kTellWidget, {player, kRow, kSelect, 0, 0});
    kernel::CallGuest(ctx, kTellWidget, {player, kRow, game::widgets::kSetFlags, game::widgets::kStill, 0});
    ctx = keep;
    LOGR("vehicles: Mini Vehicles row locked at Off");
}

// places the remote controlled vehicles of a match's level; none when the setting is 0
X86_EXTERN_FUNC(__imp__sub_000266F0);
X86_FUNC(sub_000266F0) {
    if (!NoVehicles()) return __imp__sub_000266F0(ctx, base);
    const uint32_t kept = R32(kMiniVehicles);
    W32(kMiniVehicles, 0);
    __imp__sub_000266F0(ctx, base);
    W32(kMiniVehicles, kept);
    LOGR("vehicles: none in this mode");
}
