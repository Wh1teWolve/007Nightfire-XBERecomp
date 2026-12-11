#include "xdk/hle.h"

// Walking while zoomed. The walk (0xA9CF0, cdecl (controller, object)) drops the forward and turn values while the
// player's mode has its zoom bit (+0xB8, +0x50 bit 0, which also lets 0xB7190 read the zoom), so a scoped player only
// strafed. The walk runs with the bit cleared and the turn value held at 0, so the turn still stays with the scope's
// look and only forward and back come back.
namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMode = 0xB8;  // in the player's object
constexpr uint32_t kModeFlags = 0x50;
constexpr uint8_t kZoomed = 1;
constexpr uint32_t kControllerPlayer = 0x8DE;  // the action block the walk reads
constexpr uint32_t kActions = 0x1FE6E4;  // player 1's action values, floats; the others' blocks follow
constexpr uint32_t kActionBlock = 0x158;
constexpr int8_t kPlayers = 4;
constexpr uint32_t kTurn = 0;

}  // namespace

X86_EXTERN_FUNC(__imp__sub_000A9CF0);
X86_FUNC(sub_000A9CF0) {
    uint32_t controller = R32(ctx.esp + 4);
    uint32_t object = R32(ctx.esp + 8);
    uint32_t mode = object ? R32(object + kMode) : 0;
    int8_t player = controller ? G<int8_t>(controller + kControllerPlayer) : -1;
    if (!mode || !(G<uint8_t>(mode + kModeFlags) & kZoomed) || player < 0 || player >= kPlayers) {
        __imp__sub_000A9CF0(ctx, base);
        return;
    }
    float& turn = G<float>(kActions + uint32_t(player) * kActionBlock + kTurn * 4);
    float held = turn;
    turn = 0.0f;
    G<uint8_t>(mode + kModeFlags) &= uint8_t(~kZoomed);
    __imp__sub_000A9CF0(ctx, base);
    G<uint8_t>(mode + kModeFlags) |= kZoomed;
    turn = held;
}
