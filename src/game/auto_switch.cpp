// Whether a player takes out a better weapon as they pick it up. The game asks the codename's Weapon Auto Switch, on
// unless it was turned off, each player's own in a match. Missions have a setting here instead, which the game's
// Advanced Options page shows and changes as well, and a match one for everyone in it (weapon_sets.cpp). What is better
// stays the game's: its list at 0x181AD8 (0xB9120), without the thrown and placed ones.
#include "game/auto_switch.h"

#include "app/app.h"
#include "common/options.h"
#include "game/weapon_sets.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kSwitch = 0x1FE6DA, kPlayerStep = 0x158;  // byte, a player's
constexpr uint32_t kPlayerNumber = 0x8DE;                    // byte, of what a player has of their own

}  // namespace

game::AutoSwitchRule::AutoSwitchRule(uint32_t own) {
    uint32_t player = G<uint8_t>(own + kPlayerNumber);
    if (player >= 4) return;
    at_ = kSwitch + player * kPlayerStep;
    was_ = G<uint8_t>(at_);
    G<uint8_t>(at_) = kernel::R32(kMultiplayer) ? MatchAutoSwitch() : Opt().weapon_auto_switch;
}

game::AutoSwitchRule::~AutoSwitchRule() {
    if (at_) G<uint8_t>(at_) = was_;
}

// the main menu's Advanced Options page's handler, which reads player 1's as it opens and writes it once confirmed
X86_EXTERN_FUNC(__imp__sub_0008D0F0);
X86_FUNC(sub_0008D0F0) {
    uint8_t& shown = G<uint8_t>(kSwitch);
    shown = game::Opt().weapon_auto_switch;
    __imp__sub_0008D0F0(ctx, base);
    if ((shown != 0) == game::Opt().weapon_auto_switch) return;
    game::Opt().weapon_auto_switch = shown != 0;
    app::Save();
}
