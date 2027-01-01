// See match_arms.h.
#include "game/match_arms.h"

#include <cstring>

#include "common/match_slots.h"
#include "common/options.h"
#include "common/translations.h"
#include "common/ui_atlas.h"
#include "game/exploding_arrows.h"
#include "game/knife.h"
#include "game/pc_guns.h"
#include "game/random_weapons.h"

namespace slots = match_slots;

namespace {

using kernel::G;
using kernel::R32;

// weapon records
constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C;
constexpr uint32_t kRecordBase = 0x02, kRecordMode = 0x30, kRecordName = 0x38;
constexpr uint32_t kRecordAmmo = 0x90, kRecordClip = 0x92;
constexpr uint32_t kMostAmmo = 0x18CE0A, kAmmoSize = 12;
constexpr uint32_t kScopedSg552 = 0x19, kSilenced = 0x500000F;
constexpr uint32_t kText = 0x6D460;  // (id, 0)

// characters
constexpr uint32_t kState = 0xD0;
constexpr uint16_t kUp = 1;
constexpr uint32_t kBrain = 0x974;  // a computer player's, in its own
constexpr uint32_t kGive = 0xBA5E0, kGiveComputer = 0x1E6F0;  // (its own, weapon, rounds)
constexpr uint32_t kTakeOut = 0x1E470;                        // (its own, weapon, 0, 0)
constexpr uint32_t kIsDown = 0x1A190;                         // (a computer player)
constexpr uint32_t kRounds = 999;

}  // namespace

namespace game::arms {

uint32_t Record(uint32_t weapon) { return kRecords + weapon * kRecordSize; }
uint32_t BaseOf(uint32_t weapon) { return G<uint16_t>(Record(weapon) + kRecordBase); }
uint32_t ObjectIn(uint32_t slot) { return R32(slots::kObjects + slot * slots::kSize); }

void Pack::Take(uint32_t weapon) const {
    for (uint32_t w : {weapon, BaseOf(weapon)}) {
        G<uint16_t>(weapons + w * 12) = 0;
        G<uint8_t>(weapons + w * 12 + 2) = 0;
    }
}

void Pack::Fill(uint32_t weapon) const {
    uint32_t kind = G<uint8_t>(Record(weapon) + kRecordAmmo);
    uint16_t most = game::IsExpBow(weapon) ? game::kExpBowSpare : G<uint16_t>(kMostAmmo + kind * kAmmoSize);
    G<uint16_t>(rounds + kind * 2) = most;
    if (!most && weapon != kUnarmed) G<uint16_t>(weapons + BaseOf(weapon) * 12) = G<uint16_t>(Record(weapon) + kRecordClip);
}

void Pack::OneAlone(uint32_t weapon) const {
    G<uint16_t>(rounds + G<uint8_t>(Record(weapon) + kRecordAmmo) * 2) = 0;
    G<uint16_t>(weapons + BaseOf(weapon) * 12) = 1;
}

int Pack::Rounds(uint32_t weapon) const {
    return G<uint16_t>(weapons + BaseOf(weapon) * 12) + G<uint16_t>(rounds + G<uint8_t>(Record(weapon) + kRecordAmmo) * 2);
}

uint16_t& Pack::In(uint32_t weapon) const { return G<uint16_t>(weapons + BaseOf(weapon) * 12); }
uint16_t& Pack::Spare(uint32_t weapon) const { return G<uint16_t>(rounds + G<uint8_t>(Record(weapon) + kRecordAmmo) * 2); }
uint16_t Pack::Most(uint32_t weapon) const {
    return game::IsExpBow(weapon) ? game::kExpBowSpare : G<uint16_t>(kMostAmmo + G<uint8_t>(Record(weapon) + kRecordAmmo) * kAmmoSize);
}

Pack PackOf(uint32_t who, bool player) {
    uint32_t own = R32(who + kOwn);
    if (player) return {own + 0x15C, own + 0x114};
    uint32_t brain = R32(own + kBrain);
    return {brain + 0x138, brain + 0x68C};
}

bool Alive(X86Context& ctx, uint32_t who) {
    uint8_t type = G<uint8_t>(who + kType);
    if (type == kPlayer) return G<uint16_t>(who + kState) == kUp;
    return type == kComputer && R32(R32(who + kOwn) + kBrain) && !(kernel::CallGuest(ctx, kIsDown, {who}) & 0xFF);
}

void Give(X86Context& ctx, uint32_t who, bool player, uint32_t weapon) {
    if (!weapon) return;
    Pack pack = PackOf(who, player);
    if (!pack.Has(weapon)) kernel::CallGuest(ctx, player ? kGive : kGiveComputer, {R32(who + kOwn), weapon, kRounds});
    if (pack.Has(weapon)) pack.Fill(weapon);
}

void Hold(X86Context& ctx, uint32_t who, bool player, uint32_t weapon) {
    if (!weapon || !PackOf(who, player).Has(weapon)) return;
    if (player) G<uint8_t>(R32(who + kHandWeapon) + kWanted) = uint8_t(weapon);
    else kernel::CallGuest(ctx, kTakeOut, {R32(who + kOwn), weapon, 0, 0});
}

wheel::Item ItemOf(X86Context& ctx, uint32_t weapon) {
    wheel::Item item;
    if (!weapon) return item;
    item.record = int(weapon);
    if (weapon == game::kRandomize) {
        item.random = true;
        item.name = game::GameText("Randomize");
        return item;
    }
    if (weapon == kUnarmed) {
        item.name = "Melee";
        return item;
    }
    if (weapon == game::kKnife && game::KnifeOffered()) {  // its record is only lent in a match
        item.knife = true;
        if (uint32_t text = game::KnifeText(game::KnifeName()))
            item.name = ui::Utf8({&G<char>(text), strnlen(&G<char>(text), 40)});
        return item;
    }
    const X86Context before = ctx;
    uint32_t text = weapon == game::kExpBow ? game::ExpBowText(game::ExpBowName()) : kernel::CallGuest(ctx, kText, {R32(Record(weapon) + kRecordName), 0});
    ctx = before;
    if (text) item.name = ui::Utf8({&G<char>(text), strnlen(&G<char>(text), 40)});
    item.pc_gun = game::GunPictureAt(weapon);
    item.silenced = R32(Record(weapon) + kRecordMode) == kSilenced;
    item.pair = G<uint8_t>(Record(weapon) + kRecordBase) == wheel::kPairOfGlocks;
    if (item.pair && item.pc_gun < 0) item.name = game::GameText("Dual Glock 17");  // the game names it as the one
    item.scoped = item.pc_gun < 0 && G<uint8_t>(Record(weapon) + kRecordBase) == kScopedSg552;
    if (item.scoped) item.name += " " + game::GameText("Scoped");
    return item;
}

// the player's controller, as the menus' players list them, -1 for none
int PadOf(uint32_t p) {
    uint8_t port = G<uint8_t>(kPlayer1Actions + p * kPlayerBlock + kBlockPort);
    if (port >= game::kPlayers) return -1;
    return game::Opt().players[port].pad;
}

// Bomb Defusal: everyone has the knife in place of the fists, and what a loadout gave stays in hand
void AddKnife(X86Context& ctx, uint32_t who, bool player, uint32_t first) {
    constexpr uint32_t kDraw = 0x1F320;  // a computer player's (its own, weapon): that one, at once
    if (!game::KnifeInPlay() || game::HasKnife(who)) return;
    uint8_t& wanted = G<uint8_t>(R32(who + kHandWeapon) + kWanted);
    const uint8_t was = wanted;
    game::GiveKnife(ctx, who);
    if (player) wanted = was;
    else if (PackOf(who, player).Has(first)) kernel::CallGuest(ctx, kDraw, {R32(who + kOwn), first});
}

}  // namespace game::arms
