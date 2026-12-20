// Whether a player takes out a better weapon as they pick it up. The game asks the codename's Weapon Auto Switch, on
// unless it was turned off, each player's own in a match. Missions have a setting here instead, which the game's
// Advanced Options page shows and changes as well, and a match one for everyone in it (weapon_sets.cpp). What is better
// stays the game's: its list at 0x181AD8 (0xB9120), without the thrown and placed ones. A player whose weapons are all
// out of rounds takes out any they get, the setting on or off.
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

constexpr uint32_t kPlayerObjects = 0x1F6654, kOwn = 0xBC, kHand = 0xB8;  // the players' objects, 4
constexpr uint32_t kInHand = 0x52, kWanted = 0x53;                  // signed bytes, in the hand
constexpr uint32_t kCarried = 0x15C, kCarriedSize = 12;  // in their own, by weapon: the rounds in it a word, +2 whether
constexpr uint32_t kSpare = 0x114;                       // a word for each kind of rounds
constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C, kRecordBase = 0x02, kRecordAmmo = 0x90;
constexpr uint32_t kUnarmed = 0x01, kWeapons = 0x60;

uint32_t Record(uint32_t weapon) { return kRecords + weapon * kRecordSize; }

// a weapon that takes rounds, and whether it has any left
bool Shoots(uint32_t weapon) { return weapon != kUnarmed && G<uint8_t>(Record(weapon) + kRecordAmmo) != 0; }
bool Loaded(uint32_t own, uint32_t weapon) {
    uint32_t kind = G<uint8_t>(Record(weapon) + kRecordAmmo);
    return G<uint16_t>(own + kCarried + weapon * kCarriedSize) || G<uint16_t>(own + kSpare + kind * 2);
}
bool Has(uint32_t own, uint32_t weapon) { return G<uint8_t>(own + kCarried + weapon * kCarriedSize + 2) != 0; }

// with a weapon, and none with rounds
bool AllEmpty(uint32_t own) {
    bool any = false;
    for (uint32_t w = 0; w < kWeapons; w++) {
        if (!Has(own, w) || !Shoots(w)) continue;
        if (Loaded(own, w)) return false;
        any = true;
    }
    return any;
}

}  // namespace

game::AutoSwitchRule::AutoSwitchRule(uint32_t own, uint32_t weapon) : own_(own), weapon_(weapon) {
    if (own && weapon < kWeapons && Shoots(weapon)) empty_ = AllEmpty(own);
    uint32_t player = G<uint8_t>(own + kPlayerNumber);
    if (player >= 4) return;
    at_ = kSwitch + player * kPlayerStep;
    was_ = G<uint8_t>(at_);
    G<uint8_t>(at_) = kernel::R32(kMultiplayer) ? MatchAutoSwitch() : Opt().weapon_auto_switch;
}

game::AutoSwitchRule::~AutoSwitchRule() {
    if (at_) G<uint8_t>(at_) = was_;
    if (!empty_ || !Has(own_, weapon_) || !Loaded(own_, weapon_)) return;
    for (uint32_t i = 0; i < 4; i++) {
        uint32_t who = kernel::R32(kPlayerObjects + i * 4), hand = who ? kernel::R32(who + kHand) : 0;
        if (!hand || kernel::R32(who + kOwn) != own_) continue;
        int held = G<int8_t>(hand + kInHand);
        uint16_t base = G<uint16_t>(Record(weapon_) + kRecordBase);
        if (held <= 0 || G<uint16_t>(Record(uint32_t(held)) + kRecordBase) != base) G<uint8_t>(hand + kWanted) = uint8_t(weapon_);
    }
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
