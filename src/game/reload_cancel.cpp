// Switching weapons stops a reload. The first-person weapon (the controller's +0x778) keeps what it is busy with in
// +0xD0: 0 nothing, 1 and 2 putting away, 3 and 4 taking out, 5 to 7 reloading (its start, the magazine or one shell,
// its end). Next weapon and next gadget (0xBA280) do nothing during a reload, and a weapon asked for another way waits
// in +0x53 for state 0.
//
// Here 0xBA280 takes a reload as state 0, and the weapon's update (0xBCAA0) leaves the reload for state 0 once another
// weapon is asked for, where it starts the stock switch on the same frame. The rounds only move to the clip when a
// reload's animation ends (0xB6FE0), so a stopped magazine leaves clip and spare as they were and a shotgun keeps the
// shells already in. An animation that is over is left to the game, so a reload done on this frame still counts.
//
// Both run for each player on his own weapon, and in the level's own update: split screen players share one state.
#include <cstdint>

#include "game/auto_switch.h"
#include "game/exploding_arrows.h"
#include "game/weapon_sway.h"
#include "game/crouch_height.h"
#include "game/decryptor_model.h"
#include "game/mp9_silencer.h"
#include "game/pc_guns.h"
#include "game/phone_gadget.h"
#include "game/reload_cancel.h"
#include "game/shaver.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kPlayerWeapon = 0xB8;
constexpr uint32_t kPlayerController = 0xBC;
constexpr uint32_t kWeaponInHand = 0x52;  // signed byte: the record
constexpr uint32_t kWeaponWanted = 0x53;
constexpr uint32_t kControllerHand = 0x778;
constexpr uint32_t kHandState = 0xD0;

constexpr uint32_t kRecords = 0x18CFA0;
constexpr uint32_t kRecordSize = 0x10C;
constexpr uint32_t kRecordBase = 0x02;    // u16: the weapon the record is a mode of
constexpr uint32_t kRecordReload = 0xA4;  // the reload's animation; without one the rounds move at once
constexpr int16_t kLoading = 6;

constexpr uint32_t kAnimationOver = 0x12780;  // cdecl (object)

// the player's first-person weapon while it reloads, or 0
uint32_t ReloadingHand(uint32_t player) {
    uint32_t controller = player ? R32(player + kPlayerController) : 0;
    uint32_t hand = controller ? R32(controller + kControllerHand) : 0;
    return hand && game::Reloading(G<int16_t>(hand + kHandState)) ? hand : 0;
}

uint32_t Record(int8_t r) { return kRecords + uint32_t(r) * kRecordSize; }

// another weapon is asked for, not another mode of this one
bool OtherWeaponWanted(uint32_t weapon) {
    int8_t in_hand = G<int8_t>(weapon + kWeaponInHand);
    int8_t wanted = G<int8_t>(weapon + kWeaponWanted);
    if (in_hand <= 0 || wanted <= 0) return false;
    return G<uint16_t>(Record(in_hand) + kRecordBase) != G<uint16_t>(Record(wanted) + kRecordBase);
}

}  // namespace

// next weapon or gadget, cdecl (player, step, 0 weapons or 1 gadgets)
X86_EXTERN_FUNC(__imp__sub_000BA280);
X86_FUNC(sub_000BA280) {
    const game::PhoneStep phone(R32(ctx.esp + 4), int8_t(G<uint8_t>(ctx.esp + 8)), G<uint8_t>(ctx.esp + 12) == 1);
    const game::OneBow bow(R32(ctx.esp + 4) ? R32(R32(ctx.esp + 4) + kPlayerController) : 0);
    uint32_t hand = ReloadingHand(R32(ctx.esp + 4));
    if (!hand) {
        __imp__sub_000BA280(ctx, base);
        return;
    }
    int16_t state = G<int16_t>(hand + kHandState);
    G<int16_t>(hand + kHandState) = 0;
    __imp__sub_000BA280(ctx, base);
    G<int16_t>(hand + kHandState) = state;
}

// the first-person weapon's update, cdecl (player, sway)
X86_EXTERN_FUNC(__imp__sub_000BCAA0);
X86_FUNC(sub_000BCAA0) {
    uint32_t player = R32(ctx.esp + 4);
    uint32_t hand = ReloadingHand(player);
    uint32_t weapon = hand ? R32(player + kPlayerWeapon) : 0;
    if (weapon && OtherWeaponWanted(weapon)) {
        bool at_once = G<int16_t>(hand + kHandState) == kLoading &&
                       !R32(Record(G<int8_t>(weapon + kWeaponInHand)) + kRecordReload);
        if (!at_once && !kernel::CallGuest(ctx, kAnimationOver, {hand})) G<int16_t>(hand + kHandState) = 0;
    }
    __imp__sub_000BCAA0(ctx, base);
    game::SlowPcGunReload(player);
    game::Mp9Frame(ctx, player);
    game::DecryptorFrame(player);
    game::SwayWeapon(player);
    game::TrailCrouch(player);
    game::PhoneFrame(ctx, player);
    game::RanDryFrame(player);
    game::DropShaver(player);
}
