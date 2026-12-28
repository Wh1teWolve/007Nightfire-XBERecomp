// When a player may bring a scope up, apart from the game's rules:
// - The rifles worked by hand kept the scope down until the bolt was done, two seconds after a shot. Now it comes up at
//   once and the bolt is worked behind it, as when the shot was fired through the scope.
// - An empty weapon keeps its scope down: the game put it back down a moment later for the reload.
// - Flying the Sentinel's missile, the button does nothing. It aimed the launcher left behind, whose zoom began to move
//   the missile's camera before it was stopped.
#include "game/aim_input.h"

#include "game/exploding_arrows.h"
#include "game/pc_guns.h"
#include "game/scope_pictures.h"
#include "kernel/memory.h"

using kernel::G;
using kernel::R32;
using kernel::W32;

namespace {

constexpr uint32_t kPlayerObjects = 0x1F6654, kPlayerWeapon = 0xB8, kPlayerController = 0xBC;
constexpr uint32_t kAims = 0x50, kInHand = 0x52;                          // in what +0xB8 has
constexpr uint32_t kCamera = 0x8E0, kHand = 0x778, kHandState = 0xD0;     // in the controller
constexpr uint32_t kRounds = 0x15C;                                       // and there by weapon, 12 bytes each: the clip's
constexpr uint8_t kMissileCamera = 12;
constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C, kBase = 0x02, kFlags = 0x68, kClip = 0x92, kToScope = 0xB8;
constexpr uint32_t kBoltAction = 0x8000;  // of its flags: no aiming while it fires

struct Holding {
    uint32_t weapon = 0, record = 0;
    bool aims = false, scoped = false, empty = false, fires = false;
};

Holding HoldingOf(uint32_t object) {
    Holding out;
    const uint32_t weapon = object ? R32(object + kPlayerWeapon) : 0, controller = object ? R32(object + kPlayerController) : 0;
    const int in_hand = weapon && controller ? G<int8_t>(weapon + kInHand) : 0;
    if (in_hand <= 0) return out;
    out.weapon = uint32_t(in_hand);
    out.record = kRecords + out.weapon * kRecordSize;
    out.aims = G<uint8_t>(weapon + kAims) & 1;
    out.scoped = game::HasScope(out.weapon);
    out.empty = G<uint16_t>(out.record + kClip) && !G<uint16_t>(controller + kRounds + G<uint16_t>(out.record + kBase) * 12u);
    const uint32_t hand = R32(controller + kHand);
    out.fires = hand && G<int16_t>(hand + kHandState) == game::kHandFiring;
    return out;
}

bool g_was_aiming[4] = {};  // before the button was read, which holding it clears first

}  // namespace

bool game::AimHeldBack(uint32_t player) {
    if (player >= 4) return false;
    const uint32_t object = R32(kPlayerObjects + player * 4), controller = object ? R32(object + kPlayerController) : 0;
    if (!controller) return false;
    if (G<uint8_t>(controller + kCamera) == kMissileCamera) return true;
    const Holding held = HoldingOf(object);
    return held.scoped && held.empty && !g_was_aiming[player];
}

// a player's buttons for what is in hand, cdecl (player)
X86_EXTERN_FUNC(__imp__sub_000BA8F0);
X86_FUNC(sub_000BA8F0) {
    const uint32_t object = R32(ctx.esp + 4);
    game::BowKeys(ctx, object);
    const Holding held = HoldingOf(object);
    for (uint32_t i = 0; i < 4; i++)
        if (R32(kPlayerObjects + i * 4) == object) g_was_aiming[i] = held.aims;
    const uint32_t flags = held.record ? R32(held.record + kFlags) : 0;
    if (!held.scoped || !held.fires || held.aims || !(flags & kBoltAction)) return __imp__sub_000BA8F0(ctx, base);
    // no animation up to the eye: it would take the bolt's place
    const uint32_t raising = R32(held.record + kToScope);
    W32(held.record + kFlags, flags & ~kBoltAction);
    W32(held.record + kToScope, 0);
    __imp__sub_000BA8F0(ctx, base);
    W32(held.record + kFlags, flags);
    W32(held.record + kToScope, raising);
}
