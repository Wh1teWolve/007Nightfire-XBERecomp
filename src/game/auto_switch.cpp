// Whether a player takes out a better weapon as they pick it up. The game asks the codename's Weapon Auto Switch, on
// unless it was turned off, each player's own in a match. Missions have a setting here instead, which the game's
// Advanced Options page shows and changes as well, and a match one for everyone in it (weapon_sets.cpp). What is better
// stays the game's: its list at 0x181AD8 (0xB9120), without the thrown and placed ones.
//
// Apart from that setting, a player left on the fists (or the knife in their place) as every gun ran dry takes a gun
// out as soon as something they pick up gives it rounds, a weapon or only its ammo. The game never did: ammo for a
// weapon one has goes another way (0xBA790) than a new weapon, which alone asks for a switch.
#include "game/auto_switch.h"

#include <array>
#include <bitset>

#include "app/app.h"
#include "common/options.h"
#include "common/save_keep.h"
#include "game/exploding_arrows.h"
#include "game/knife.h"
#include "game/medic_box.h"
#include "game/round_modes.h"
#include "game/spawn_weapons.h"
#include "game/weapon_sets.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kSwitch = 0x1FE6DA, kPlayerStep = 0x158;  // byte, a player's
constexpr uint32_t kPlayerNumber = 0x8DE;                    // byte, of what a player has of their own

constexpr uint32_t kPlayerObjects = 0x1F6654, kOwn = 0xBC, kHand = 0xB8;  // the players' objects, 4
constexpr uint32_t kWanted = 0x53;                       // signed byte, in the hand
constexpr uint32_t kCarried = 0x15C, kCarriedSize = 12;  // in their own, by weapon: the rounds in it a word, +2 whether
constexpr uint32_t kSpare = 0x114;                       // a word for each kind of rounds
constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C, kRecordBase = 0x02, kRecordAmmo = 0x90;
constexpr uint32_t kUnarmed = 0x01, kWeapons = 0x47;  // the gadgets come after

using Weapons = std::bitset<kWeapons>;

uint32_t Record(uint32_t weapon) { return kRecords + weapon * kRecordSize; }
uint32_t BaseOf(uint32_t weapon) { return G<uint16_t>(Record(weapon) + kRecordBase); }

// the weapons a player has rounds for, by the weapon each is a mode of. The fists and the knife take none.
Weapons Loaded(uint32_t own) {
    Weapons loaded;
    for (uint32_t w = kUnarmed + 1; w < kWeapons; w++) {
        const uint32_t base = BaseOf(w), kind = G<uint8_t>(Record(w) + kRecordAmmo);
        if (!kind || base <= kUnarmed || base >= kWeapons || !G<uint8_t>(own + kCarried + base * kCarriedSize + 2)) continue;
        // a mode with rounds of its own kind has its own in the gun
        const uint32_t in_gun = kind == G<uint8_t>(Record(base) + kRecordAmmo) ? base : w;
        if (G<uint16_t>(own + kCarried + in_gun * kCarriedSize) || G<uint16_t>(own + kSpare + kind * 2)) loaded.set(base);
    }
    return loaded;
}

bool Bare(int weapon) { return weapon == int(kUnarmed) || (weapon == int(game::kKnifeRecord) && game::KnifeInPlay()); }

int Player(uint32_t object) {
    for (uint32_t i = 0; object && i < 4; i++)
        if (kernel::R32(kPlayerObjects + i * 4) == object) return int(i);
    return -1;
}

// what is in hand, or about to be
int Wanted(uint32_t player) {
    const uint32_t hand = kernel::R32(player + kHand);
    return hand ? G<int8_t>(hand + kWanted) : 0;
}

// The players the game itself put on the fists, which it does with only grenades, mines or launchers left as well. It
// ends as they take anything else out.
std::array<bool, 4> g_ran_dry{};
save::Keep g_keep{g_ran_dry};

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

void game::RanDryFrame(uint32_t player) {
    const int i = Player(player);
    if (i >= 0 && !Bare(Wanted(player))) g_ran_dry[i] = false;
}

// takes out the best gun with rounds as one runs dry, cdecl (player): the fists are the last of its list
X86_EXTERN_FUNC(__imp__sub_000BA1F0);
X86_FUNC(sub_000BA1F0) {
    const uint32_t player = kernel::R32(ctx.esp + 4);
    if (game::BowOutOfArrows(player)) return kernel::Return(ctx, ctx.eax, 0);
    __imp__sub_000BA1F0(ctx, base);
    const int i = Player(player);
    if (i >= 0 && Bare(Wanted(player))) g_ran_dry[i] = true;
}

// someone gets what lies there, cdecl (pickup, who), the pickup's own in edi. A person another copy plays is a computer
// player here: their own copy switches for them.
X86_EXTERN_FUNC(__imp__sub_000A7710);
X86_FUNC(sub_000A7710) {
    constexpr uint32_t kTakeOutBest = 0xBA1F0, kUsable = 0xB9EB0;  // (player), (their own, weapon)
    const uint32_t who = kernel::R32(ctx.esp + 8);
    if (kernel::R32(kMultiplayer) && game::BombDefusal()) return kernel::Return(ctx, 0, 0);  // by the action key alone (bomb_guns.h)
    if (game::TouchMedicBox(ctx, kernel::R32(ctx.esp + 4), ctx.edi, who)) return kernel::Return(ctx, 0, 0);
    const game::BowFound bow(ctx.edi, who);
    const int i = Player(who);
    const uint32_t own = i >= 0 ? kernel::R32(who + kOwn) : 0;
    // the modes with weapons of their own say themselves what is in hand
    if (!own || (kernel::R32(kMultiplayer) && game::ModeSpawnWeapons())) return __imp__sub_000A7710(ctx, base);
    const Weapons before = Loaded(own);
    __imp__sub_000A7710(ctx, base);

    const Weapons gained = Loaded(own) & ~before;
    const int wanted = Wanted(who);
    if (gained.none() || wanted <= 0 || wanted >= int(kWeapons)) return;
    const X86Context after = ctx;
    // fists taken out by choice stay, and so does a weapon that still works (a mine's detonator without mines, too)
    const bool stays = Bare(wanted) ? before.any() && !g_ran_dry[i] : (kernel::CallGuest(ctx, kUsable, {own, uint32_t(wanted)}) & 0xFF) != 0;
    ctx = after;
    if (stays || game::BowOutOfArrows(who)) return;  // the crossbow's other arrows go in by a reload
    kernel::CallGuest(ctx, kTakeOutBest, {who});
    ctx = after;
    if (const int now = Wanted(who); !Bare(now) && now != wanted) return;
    for (uint32_t w = 0; w < kWeapons; w++) {  // a launcher or a thrown weapon, which are not in the game's list
        if (!gained[w]) continue;
        G<uint8_t>(kernel::R32(who + kHand) + kWanted) = uint8_t(w);
        return;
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
