// Bomb Defusal's shop: see bomb_shop.h. There is no satchel charge in it, which looks too much like the bomb.
#include "game/bomb_shop.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>
#include <windows.h>

#include "app/app.h"
#include "common/bomb_icons.h"
#include "common/bomb_shop_ui.h"
#include "common/match_slots.h"
#include "common/menu.h"
#include "common/chat.h"
#include "common/captions.h"
#include "common/mouse_keyboard.h"
#include "common/options.h"
#include "common/pad_binds.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/bomb_announce.h"
#include "game/weapon_sets.h"
#include "game/bomb_guns.h"
#include "game/bomb_mode.h"
#include "game/bones.h"
#include "game/bot_routes.h"
#include "game/exploding_arrows.h"
#include "game/knife.h"
#include "game/lan_match.h"
#include "game/match_arms.h"
#include "game/match_stats.h"
#include "game/pc_guns.h"
#include "game/pc_maps.h"
#include "game/round_modes.h"
#include "kernel/memory.h"

namespace {

using namespace game::arms;
using Clock = std::chrono::steady_clock;
namespace slots = match_slots;

constexpr uint32_t kHumans = 0x260044;
constexpr uint32_t kPlayerArmour = 0x840;  // of its own
constexpr float kFullArmour = game::kBombArmour;
constexpr uint32_t kViews = 0x1F661C, kViewLeft = 0xDC, kViewRight = 0xE0, kViewTop = 0xE4, kViewBottom = 0xE8;
constexpr uint32_t kStart = 30;  // the pause's value

constexpr int kFirstCredits = 800, kMostCredits = 10000;
constexpr int kWin = 1900, kWinByBomb = 2100, kPlantedAndLost = 400, kDied = 100;
constexpr int kLoss[] = {1000, 1300, 1600, 1900};  // in a row
constexpr size_t kMostGuns = 2, kNone = ~size_t(0);

enum class Kind : uint8_t { Pistol, Smg, Shotgun, Rifle, Sniper, Power, Thrown, Armour, Kit, Grapple };
constexpr bool IsGun(Kind kind) { return kind < Kind::Thrown; }
int KillPays(Kind kind) {
    switch (kind) {
        case Kind::Smg: return 300;
        case Kind::Shotgun: return 400;
        case Kind::Sniper: return 100;
        default: return 200;
    }
}
constexpr int kKnifePays = 800;

enum : uint8_t { kAttackers = 1, kDefenders = 2, kBoth = 3 };
enum : uint8_t { kEquipment, kPistols, kSmall, kRifles, kPowers, kGrenades, kColumns };
constexpr const char* kColumnNames[kColumns] = {"EQUIPMENT", "PISTOLS", "SMGS & SHOTGUNS", "RIFLES", "POWER WEAPONS", "GRENADES & MINES"};

constexpr uint32_t Retro(uint32_t gun) { return game::kPcGun + uint32_t(game::kPcGuns) + gun; }
constexpr uint32_t kGrappleGun = 0x50;  // and the longer one after it, of the same kind
struct Ware {
    uint8_t sides, column;
    Kind kind;
    uint32_t weapon;  // as the weapon sets have them
    int price;
    uint32_t instead = 0;  // of the console's, for who has no RetroWars guns; without one it is not sold there
    const char* name = nullptr;
};
constexpr Ware kWares[] = {
    {kAttackers, kPistols, Kind::Pistol, 0x0A, 0},                          // Glock
    {kDefenders, kPistols, Kind::Pistol, 0x06, 0},                          // Walther P99
    {kAttackers, kPistols, Kind::Pistol, 0x0D, 500, 0, "Dual Glock 17"},
    {kDefenders, kPistols, Kind::Pistol, 0x02, 300},                        // Walther PPK
    {kDefenders, kPistols, Kind::Pistol, Retro(7), 500},                    // Colt
    {kBoth, kPistols, Kind::Pistol, 0x0E, 600},                             // Desert Eagles
    {kBoth, kPistols, Kind::Pistol, 0x10, 900},
    {kAttackers, kPistols, Kind::Power, 0x42, 5000},                        // Golden Gun
    {kAttackers, kSmall, Kind::Smg, 0x12, 1050},                            // Ruger MP9
    {kAttackers, kSmall, Kind::Shotgun, Retro(6), 1100, 0x1C},              // Winchester 1300
    {kAttackers, kSmall, Kind::Smg, Retro(5), 1250},                        // TMP9
    {kDefenders, kSmall, Kind::Smg, Retro(4), 1250},                        // MP7
    {kBoth, kSmall, Kind::Smg, 0x14, 1400},                                 // MP5K
    {kDefenders, kSmall, Kind::Smg, Retro(3), 1500},                        // MP5
    {kDefenders, kSmall, Kind::Shotgun, 0x1C, 1800},                        // SPAS-12
    {kBoth, kSmall, Kind::Smg, game::kPcGun, 2350},                         // P90
    {kAttackers, kRifles, Kind::Rifle, Retro(11), 2000},                    // TAR-21
    {kAttackers, kRifles, Kind::Rifle, Retro(10), 2400},                    // L85A1
    {kAttackers, kRifles, Kind::Rifle, Retro(0), 2700, 0x16},               // AK-47, or the SG 552
    {kAttackers, kRifles, Kind::Rifle, 0x19, 3000},                         // SG 552 with its sight
    {kAttackers, kRifles, Kind::Sniper, Retro(12), 4300, 0x1E},             // Dragunov
    {kDefenders, kRifles, Kind::Rifle, game::kPcGun + game::kFamas, 2050},
    {kDefenders, kRifles, Kind::Rifle, Retro(2), 2400},                     // G36C
    {kDefenders, kRifles, Kind::Rifle, Retro(1), 2900, 0x16},               // M4A1
    {kDefenders, kRifles, Kind::Rifle, Retro(9), 3300},                     // AUG
    {kDefenders, kRifles, Kind::Sniper, 0x1E, 4700},                        // AI AW
    {kAttackers, kPowers, Kind::Power, game::kExpBow, 4500},
    {kAttackers, kPowers, Kind::Power, Retro(8), 5200},                     // M249
    {kAttackers, kPowers, Kind::Power, 0x2A, 6000},                         // Milkor MGL
    {kAttackers, kPowers, Kind::Power, Retro(14), 7000, 0x2E},              // RPG-7
    {kAttackers, kPowers, Kind::Power, 0x33, 8000},                         // Phoenix Samurai
    {kDefenders, kPowers, Kind::Power, 0x1A, 5600},                         // XM29
    {kDefenders, kPowers, Kind::Power, 0x2E, 6000},                         // AT-600 Scorpion
    {kDefenders, kPowers, Kind::Power, game::kPcGun + game::kMinigun, 6500},
    {kDefenders, kPowers, Kind::Power, 0x2C, 7000},                         // AT-420 Sentinel, guided
    {kDefenders, kPowers, Kind::Sniper, Retro(13), 7500, 0x24},             // AW50F
    {kBoth, kEquipment, Kind::Armour, 0, 650, 0, "Armor"},
    {kDefenders, kEquipment, Kind::Kit, 0, 400, 0, "Defuse Kit"},
    {kBoth, kEquipment, Kind::Grapple, kGrappleGun, 500},                   // where there is something to hold on to
    {kBoth, kGrenades, Kind::Thrown, 0x34, 300},                           // frag
    {kBoth, kGrenades, Kind::Thrown, 0x35, 200},                           // stun
    {kBoth, kGrenades, Kind::Thrown, 0x36, 300},                           // smoke
    {kBoth, kGrenades, Kind::Thrown, 0x37, 400},                           // remote mine
    {kBoth, kGrenades, Kind::Thrown, 0x3A, 500},                           // laser trip mine
};
constexpr size_t kWareCount = std::size(kWares);

std::array<uint32_t, kWareCount> g_records{};  // 0 for what is not sold in this match
std::array<wheel::Item, kWareCount> g_items;
bool g_named = false;
bool g_hooks = false;  // this level has places for the grapple

struct Has {
    size_t ware;
    bool bought = false;  // in this round: its price comes back, and nothing for any other
    size_t instead = kNone;  // the gun of an earlier round it replaced, theirs again if this one is given back
};
struct Buyer {
    int credits = kFirstCredits, losses = 0;
    std::vector<Has> has;
    float armour = 0, armour_before = 0;  // what is left of it, and was before it was made whole this round
    bool alive = false, from_spawn = false;
    uint32_t hold = 0;  // a weapon to be taken out, asked for again until it is in hand
    Clock::time_point hold_until{};
    // the shop
    bool open = false, offered = false;
    size_t column = 0, row = 0;
    bool pointer = false;
    float px = bomb_shop_ui::kWide / 2, py = bomb_shop_ui::kHigh / 2;
    std::string paid;  // what they were last given, shown until then
    Clock::time_point paid_until{};
    float at_x = -1, at_y = -1;  // the arrow as last seen, of the window
    size_t swap = kNone, swap_for = 0;  // a third gun is being bought: which, and the place in has of the one it may replace
    std::string note;
    Clock::time_point note_until{};
    bool up = false, down = false, left = false, right = false, buy = false, back = false, toggle = false, close = false, click = false, click_back = false;
    // the gun that falls if it dies now, as it was last in hand, and where
    size_t out = kNone;
    game::BombGun falls;
    std::optional<game::BombGun> dropped;  // the gun it put down, not picked up again until it has gone from there
    std::string lies;  // what the prompt says of one lying there
    bool takes = false;
    float presses = 0;  // seconds a pad's button has been down by it, which reloads too: held it takes the gun
    Clock::time_point looks{};  // a computer player, about for a better one
};
std::array<Buyer, slots::kAll> g_buyers;
bool g_second_half = false;  // in the last round
bool g_shown = false;
std::mt19937 g_random{std::random_device{}()};

uint8_t SideOf(uint32_t slot) { return game::BombAttacks(R32(slots::kTeams + slot * slots::kSize)) ? kAttackers : kDefenders; }
size_t Free(uint8_t side) {
    for (size_t i = 0; i < kWareCount; i++)
        if (!kWares[i].price && kWares[i].sides == side) return i;
    return 0;
}
bool Sold(size_t ware, uint8_t side) { return (kWares[ware].kind != Kind::Grapple || g_hooks) && (kWares[ware].sides & side) && (g_records[ware] || !kWares[ware].weapon); }
auto Find(Buyer& b, size_t ware) { return std::ranges::find(b.has, ware, &Has::ware); }
bool Owns(const Buyer& b, size_t ware) { return std::ranges::find(b.has, ware, &Has::ware) != b.has.end(); }
// armour of an earlier round, with a part of it gone: a new one may be bought in its place
bool Worn(const Buyer& b, size_t ware) { return kWares[ware].kind == Kind::Armour && Owns(b, ware) && b.armour < kFullArmour; }
int ArmourPercent(const Buyer& b) { return (std::max)(int(std::lround(b.armour / kFullArmour * 100)), 1); }
size_t Guns(const Buyer& b) { return size_t(std::ranges::count_if(b.has, [](const Has& h) { return IsGun(kWares[h.ware].kind); })); }
// The order of what one has: guns from the dearest down, then frag, stun and smoke grenades, mines, the grapple gun, the
// kit and the armour. The bomb comes after them all.
int Place(size_t ware) {
    const Ware& w = kWares[ware];
    if (IsGun(w.kind)) return -w.price;
    switch (w.weapon) {
        case 0x34: return 1;
        case 0x35: return 2;
        case 0x36: return 3;
        case 0x37: return 4;
        case 0x3A: return 5;
    }
    return w.kind == Kind::Grapple ? 6 : w.kind == Kind::Kit ? 7 : 8;
}
void Add(Buyer& b, Has has) {
    b.has.push_back(has);
    std::ranges::stable_sort(b.has, {}, [](const Has& h) { return Place(h.ware); });
}
std::vector<size_t> InColumn(uint8_t side, size_t column) {
    std::vector<size_t> all;
    for (size_t i = 0; i < kWareCount; i++)
        if (kWares[i].column == column && Sold(i, side)) all.push_back(i);
    return all;
}
// what it comes in with in hand: its dearest gun
uint32_t Best(const Buyer& b) {
    const Has* best = nullptr;
    for (const Has& h : b.has)
        if (IsGun(kWares[h.ware].kind) && (!best || kWares[h.ware].price > kWares[best->ware].price)) best = &h;
    return best ? g_records[best->ware] : 0;
}

std::string Thousands(int n) {
    std::string s = std::to_string(n);
    if (s.size() > 3) s.insert(s.size() - 3, ",");
    return s;
}

void Pay(uint32_t slot, int credits) {
    if (slot >= slots::kAll) return;
    Buyer& b = g_buyers[slot];
    const int before = std::exchange(b.credits, std::clamp(b.credits + credits, 0, kMostCredits)), got = b.credits - before;
    const uint32_t who = ObjectIn(slot), people = R32(kHumans);
    if (got <= 0 || slot >= (std::min)(people, slots::kPeople) || !who || game::LanPuppet(who)) return;
    char text[96];
    std::snprintf(text, sizeof text, game::GameText("%s credits").c_str(), ("+" + Thousands(got)).c_str());
    if (people == 1) return captions::Pickup(text, 3);  // where the game says what is picked up
    const bool more = Clock::now() < b.paid_until;  // each in their own view (bomb_mode.cpp)
    b.paid = more ? b.paid + "  " + text : text;
    b.paid_until = Clock::now() + std::chrono::seconds(3);
}

void Say(Buyer& b, std::string_view words) {
    b.note = game::GameText(words);
    b.note_until = Clock::now() + std::chrono::milliseconds(2500);
}

// ---- in the hands ----

void GiveWare(X86Context& ctx, uint32_t who, bool player, size_t ware) {
    const uint32_t record = g_records[ware];
    if (!record) return;
    Give(ctx, who, player, record);
    if (kWares[ware].kind == Kind::Thrown && PackOf(who, player).Has(record)) PackOf(who, player).OneAlone(record);
}

void TakeOut(X86Context& ctx, uint32_t who, bool player, Buyer& b, uint32_t record) {
    Hold(ctx, who, player, record);
    b.hold = record;
    b.hold_until = Clock::now() + std::chrono::seconds(1);
}

// what a round before left in the pack or the match's rules put there, all but the hands, the knife and what it has
void Empty(uint32_t who, bool player, const Buyer& b) {
    constexpr uint32_t kLastRecord = 0x60, kWatch = 0x45;
    const Pack pack = PackOf(who, player);
    for (uint32_t w = kUnarmed + 1; w < kLastRecord; w++) {
        if (w == game::kKnife || w == kWatch || !G<uint8_t>(pack.weapons + w * 12 + 2)) continue;
        if (std::ranges::none_of(b.has, [&](const Has& h) { return g_records[h.ware] && BaseOf(g_records[h.ware]) == BaseOf(w); })) pack.Take(w);
    }
}

// ---- buying ----

constexpr int kArmourAgain = 300;  // in place of a worn one
int Price(const Buyer& b, size_t ware) { return Worn(b, ware) ? kArmourAgain : kWares[ware].price; }
int PaidBack(const Buyer& b, const Has& h) {
    if (!h.bought) return 0;
    return kWares[h.ware].kind == Kind::Armour && b.armour_before > 0 ? kArmourAgain : kWares[h.ware].price;
}

// With who the character it is for, or 0 for one not in the match yet; and which of theirs it is to replace, by its place
// in what they have. A person with two guns is asked, a computer player gives away its cheaper one.
bool Buy(X86Context& ctx, uint32_t slot, size_t ware, uint32_t who, size_t instead = kNone) {
    Buyer& b = g_buyers[slot];
    const Ware& w = kWares[ware];
    if (!Sold(ware, SideOf(slot)) || (Owns(b, ware) && !Worn(b, ware))) return false;
    if (w.kind == Kind::Armour) {
        const int price = Price(b, ware);
        if (price > b.credits) return Say(b, "Not enough credits"), false;
        b.credits -= price;
        b.armour_before = Owns(b, ware) ? b.armour : 0;
        b.armour = kFullArmour;
        std::erase_if(b.has, [&](const Has& h) { return h.ware == ware; });
        Add(b, {ware, true});
        return true;
    }
    // theirs from an earlier round, and given for one bought in this: it comes back as it was
    const auto gave = std::ranges::find(b.has, ware, &Has::instead);
    const bool returns = gave != b.has.end();
    const int price = returns ? 0 : w.price;
    if (price > b.credits) return Say(b, "Not enough credits"), false;
    const bool player = who && G<uint8_t>(who + kType) == kPlayer;
    size_t replaced = kNone;
    if (IsGun(w.kind) && Guns(b) >= kMostGuns) {
        size_t cheap = kNone;
        for (size_t i = 0; i < b.has.size(); i++)
            if (IsGun(kWares[b.has[i].ware].kind) && (cheap == kNone || kWares[b.has[i].ware].price < kWares[b.has[cheap].ware].price)) cheap = i;
        if (instead == kNone && who && slot < slots::kPeople) {
            b.swap = ware, b.swap_for = cheap, b.pointer = false;
            return false;
        }
        const size_t goes = instead < b.has.size() && IsGun(kWares[b.has[instead].ware].kind) ? instead : cheap;
        if (who) PackOf(who, player).Take(g_records[b.has[goes].ware]);
        replaced = b.has[goes].bought ? b.has[goes].instead : b.has[goes].ware;
        b.credits = (std::min)(b.credits + PaidBack(b, b.has[goes]), kMostCredits);
        b.has.erase(b.has.begin() + ptrdiff_t(goes));
    }
    b.credits -= price;
    if (returns)
        for (Has& h : b.has)
            if (h.instead == ware) h.instead = replaced;
    Add(b, returns ? Has{ware} : Has{ware, true, replaced});
    if (who) {
        GiveWare(ctx, who, player, ware);
        if (IsGun(w.kind)) TakeOut(ctx, who, player, b, g_records[ware]);
    }
    return true;
}

// what was bought this round, for all of its price
bool GiveBack(X86Context& ctx, uint32_t slot, size_t ware, uint32_t who) {
    Buyer& b = g_buyers[slot];
    const auto it = Find(b, ware);
    const Ware& w = kWares[ware];
    if (it == b.has.end()) return false;
    const bool gun = IsGun(w.kind), player = who && G<uint8_t>(who + kType) == kPlayer;
    if (gun && !w.price && Guns(b) == 1) return false;  // never without one
    if (!it->bought) return Say(b, "Only what you bought this round can be given back"), false;
    const size_t instead = it->instead;
    b.credits = (std::min)(b.credits + PaidBack(b, *it), kMostCredits);
    b.has.erase(it);
    if (w.kind == Kind::Armour && (b.armour = std::exchange(b.armour_before, 0.0f)) > 0) Add(b, {ware});  // the worn one again
    if (who && g_records[ware]) PackOf(who, player).Take(g_records[ware]);
    if (!gun) return true;
    if (instead != kNone && !Owns(b, instead)) {
        Add(b, {instead});
        if (who) GiveWare(ctx, who, player, instead);
    }
    if (!Guns(b)) {
        const size_t free = Free(SideOf(slot));
        Add(b, {free});
        if (who) GiveWare(ctx, who, player, free);
    }
    if (who) TakeOut(ctx, who, player, b, Best(b));
    return true;
}

// those of hands a computer player knows how to use: nothing to guide, nor what bursts at its own feet
bool BotCanUse(size_t ware) {
    const Ware& w = kWares[ware];
    return w.kind != Kind::Power || w.weapon == Retro(8) || w.weapon == game::kPcGun + game::kMinigun || w.weapon == 0x1A;
}

// A computer player buys as a person would: the best gun it can have with armour, or none while it saves
void BotBuys(X86Context& ctx, uint32_t slot) {
    Buyer& b = g_buyers[slot];
    const uint8_t side = SideOf(slot);
    auto chance = [](int percent) { return int(g_random() % 100) < percent; };
    int has = 0;
    for (const Has& h : b.has)
        if (IsGun(kWares[h.ware].kind)) has = (std::max)(has, kWares[h.ware].price);
    if (has < 2000) {
        std::vector<size_t> can;
        const int keep = b.credits > 2700 ? 650 : 0;
        for (size_t i = 0; i < kWareCount; i++) {
            const Ware& w = kWares[i];
            if (Sold(i, side) && IsGun(w.kind) && BotCanUse(i) && !Owns(b, i) && w.price > has && w.price <= b.credits - keep) can.push_back(i);
        }
        const bool saves = b.credits < 2000 && chance(b.credits < 1000 ? 65 : 45);
        if (!saves && !can.empty()) {
            std::ranges::sort(can, std::greater{}, [](size_t i) { return kWares[i].price; });
            const size_t of = (std::min)(can.size(), size_t(4));  // among the dearest
            Buy(ctx, slot, can[g_random() % of], 0);
        }
    }
    for (size_t i = 0; i < kWareCount; i++) {
        const Ware& w = kWares[i];
        if (IsGun(w.kind) || !Sold(i, side) || (Owns(b, i) && !(Worn(b, i) && b.armour < kFullArmour / 2)) || Price(b, i) > b.credits) continue;
        const bool grenade = w.weapon == 0x34 || w.weapon == 0x35 || w.weapon == 0x36;
        if (w.kind == Kind::Armour ? chance(85) : w.kind == Kind::Kit ? chance(60) : grenade && b.credits > 700 && chance(30)) Buy(ctx, slot, i, 0);
    }
}

// what one who lived has now: guns may have been picked up, dropped or used up since
void Carries(Buyer& b, uint32_t slot, uint32_t who, uint8_t side) {
    const bool player = G<uint8_t>(who + kType) == kPlayer;
    b.armour = std::clamp(player ? G<float>(R32(who + kOwn) + kPlayerArmour) : game::BombBotArmour(slot), 0.0f, kFullArmour);
    const Pack pack = PackOf(who, player);
    std::vector<Has> had = std::exchange(b.has, {});
    std::vector<size_t> guns;
    auto its = [&](uint8_t of) {
        for (size_t i = 0; i < kWareCount; i++) {
            const Ware& w = kWares[i];
            const uint32_t record = g_records[i];
            if (!(w.sides & of) || !record || !pack.Has(record)) continue;
            auto same = [&](size_t other) { return BaseOf(g_records[other]) == BaseOf(record); };
            if (IsGun(w.kind) && std::ranges::none_of(guns, same)) guns.push_back(i);
            else if (w.kind == Kind::Thrown && pack.Rounds(record) > 0 && !Owns(b, i)) Add(b, {i});
        }
    };
    its(side), its(kBoth);
    std::ranges::stable_sort(guns, std::greater{}, [](size_t i) { return kWares[i].price; });
    if (guns.size() > kMostGuns) guns.resize(kMostGuns);
    for (size_t i : guns) Add(b, {i});
    for (const Has& h : had) {
        const Kind kind = kWares[h.ware].kind;
        if (kind == Kind::Kit || kind == Kind::Grapple || (kind == Kind::Armour && b.armour > 0)) Add(b, {h.ware});
    }
}

// ---- guns lying about ----

// the gun a character has in hand, or its dearest while it is something else
size_t GunOut(const Buyer& b, const Pack& pack, uint32_t in_hand) {
    size_t best = kNone;
    for (const Has& h : b.has) {
        const uint32_t record = g_records[h.ware];
        if (!IsGun(kWares[h.ware].kind) || !record || !pack.Has(record)) continue;
        if (in_hand && BaseOf(record) == BaseOf(in_hand)) return h.ware;
        if (best == kNone || kWares[h.ware].price > kWares[best].price) best = h.ware;
    }
    return best;
}

constexpr uint32_t kPosition = 0x24, kYaw = 0x40;  // of an object
game::BombGun Falls(uint32_t who, const Pack& pack, size_t ware) {
    game::BombGun gun;
    const uint32_t record = g_records[ware];
    gun.ware = uint8_t(ware);
    gun.rounds = pack.In(record), gun.spare = pack.Spare(record);
    gun.at = G<std::array<float, 3>>(who + kPosition);
    gun.turn = G<float>(who + kYaw) + 0.9f;
    return gun;
}

std::optional<game::BombGun> Reached(uint32_t who, bool player, float reach, std::optional<uint16_t> not_it = {}) {
    float from[3];
    for (uint32_t i = 0; i < 3; i++) from[i] = G<float>(who + kPosition + i * 4);
    const auto gun = game::BombGunNear(from, G<float>(who + kYaw), reach, not_it);
    if (!gun || gun->ware >= kWareCount || !g_records[gun->ware] || PackOf(who, player).Has(g_records[gun->ware])) return std::nullopt;
    return gun;
}

// out of the pack, with its rounds but those another gun there fires too
game::BombGun Leaves(uint32_t who, const Pack& pack, Buyer& b, size_t ware) {
    game::BombGun left = Falls(who, pack, ware);
    const uint32_t was = g_records[ware];
    pack.Take(was);
    std::erase_if(b.has, [&](const Has& h) { return h.ware == ware; });
    const bool shared = std::ranges::any_of(b.has, [&](const Has& h) { return g_records[h.ware] && IsGun(kWares[h.ware].kind) && &pack.Spare(g_records[h.ware]) == &pack.Spare(was); });
    if (shared) left.spare = 0;
    else pack.Spare(was) = 0;
    return left;
}

constexpr uint32_t kRecordClip = 0x92;  // u16
// it is theirs with the rounds it was left with, and with two already the one that was out lies there in its place
void TakeLying(X86Context& ctx, uint32_t slot, uint32_t who, bool player, Buyer& b, const game::BombGun& gun, bool into_hands = true) {
    const Pack pack = PackOf(who, player);
    const size_t out = Guns(b) >= kMostGuns ? GunOut(b, pack, G<uint8_t>(R32(who + kHandWeapon) + kInHand)) : kNone;
    if (Guns(b) >= kMostGuns && out == kNone) return;
    if (!game::TakeBombGun(ctx, gun.id, slot)) return;
    const uint32_t record = g_records[gun.ware];
    if (out != kNone) {
        game::BombGun left = Leaves(who, pack, b, out);
        left.at = gun.at, left.at[1] += 0.3f, left.turn = gun.turn;
        game::LayBombGun(ctx, left);
    }
    const uint16_t spare = uint16_t((std::min)(int(pack.Spare(record)) + gun.spare, int(pack.Most(record))));
    Give(ctx, who, player, record);
    pack.In(record) = (std::min)(gun.rounds, G<uint16_t>(game::arms::Record(record) + kRecordClip)), pack.Spare(record) = spare;
    Add(b, {gun.ware});
    if (into_hands) TakeOut(ctx, who, player, b, record);
    LOGR("bomb guns: slot %u takes ware %u, leaves %d", slot, gun.ware, out == kNone ? -1 : int(out));
}

// A person with less than two guns has one as they walk over it, the one in their hands staying there. With two they are
// told of it, and swap with the action key unless the bomb wants that. A computer
// player takes a better one than its best where it comes past, with nobody about.
void LyingGuns(X86Context& ctx, uint32_t slot, uint32_t who, bool player, Buyer& b) {
    constexpr uint32_t kAction = 14;
    constexpr float kReach = 1.5f, kBotReach = 1.3f;
    b.lies.clear();
    if (!player) {
        if (Clock::now() < b.looks) return;
        b.looks = Clock::now() + std::chrono::milliseconds(300);
        const auto gun = Reached(who, false, kBotReach);
        if (!gun || !BotCanUse(gun->ware) || gun->rounds + gun->spare < 5 || game::BotSeesEnemy(who)) return;
        for (const Has& h : b.has)
            if (IsGun(kWares[h.ware].kind) && kWares[h.ware].price >= kWares[gun->ware].price) return;
        return TakeLying(ctx, slot, who, false, b, *gun);
    }
    if (slot >= slots::kPeople) return;
    const bool keyboard = int(slot) == input::KeyboardPlayer();
    float& value = G<float>(kPlayer1Actions + slot * kPlayerBlock + kAction * 4);
    constexpr uint32_t kStepTime = 0x17C104;
    constexpr float kHeld = 0.3f;
    const bool by_key = keyboard && input::Held("action"), down = !by_key && value > 0.5f && !(keyboard && input::Held("reload"));
    b.presses = down ? b.presses + G<float>(kStepTime) : 0;
    const bool pressed = Edge(by_key || b.presses >= kHeld, b.takes);
    constexpr float kGoneFrom = 1.4f;
    if (b.dropped && std::hypot(b.dropped->at[0] - G<float>(who + kPosition), b.dropped->at[2] - G<float>(who + kPosition + 8)) > kGoneFrom) b.dropped.reset();
    if (app::MenuOpen() || input::InMenu()) return;
    if (Guns(b) < kMostGuns) {
        constexpr float kWalkedOver = 1.0f;
        const auto gun = Reached(who, true, kWalkedOver, b.dropped ? std::optional(b.dropped->id) : std::nullopt);
        if (!gun) return;
        TakeLying(ctx, slot, who, true, b, *gun, game::MatchAutoSwitch());
        if (R32(kHumans) == 1) captions::Pickup(g_items[gun->ware].name, 3);
        return;
    }
    if (game::BombWantsKey(slot)) return;
    const auto gun = Reached(who, true, kReach);
    if (!gun) return;
    if (by_key) value = 0;  // nothing else is done with it there
    const size_t out = GunOut(b, PackOf(who, true), G<uint8_t>(R32(who + kHandWeapon) + kInHand));
    if (out == kNone) return;
    const bool shown = keyboard && input::KeyboardActive();
    char text[160];
    std::snprintf(text, sizeof text, game::GameText(shown ? "Swap %s for %s" : "Hold to swap %s for %s").c_str(), g_items[out].name.c_str(), g_items[gun->ware].name.c_str());
    b.lies = text;
    if (pressed) TakeLying(ctx, slot, who, true, b, *gun);
}

// ---- the shop of a person ----

struct Pressed {
    int across = 0, along = 0;  // cards to the right and down
    bool buy = false, back = false, toggle = false, close = false;
};
Pressed Read(uint32_t p, Buyer& b) {
    const bool keyboard = int(p) == input::KeyboardPlayer();
    const int pad_slot = PadOf(p);
    const input::Pad pad = pad_slot >= 0 ? game::ControllerPad(pad_slot) : input::Pad{};
    constexpr uint16_t kUpBit = 0x01, kDownBit = 0x02, kLeftBit = 0x04, kRightBit = 0x08;
    constexpr uint8_t kPressed = 0x40;
    constexpr int16_t kPushed = 18000;
    auto key = [&](int vk, std::string_view id) { return keyboard && (input::KeyHeld(vk) || input::Held(id)); };
    Pressed r;
    r.along -= Edge((pad.buttons & kUpBit) || pad.ly > kPushed || key(VK_UP, "move_forward"), b.up);
    r.along += Edge((pad.buttons & kDownBit) || pad.ly < -kPushed || key(VK_DOWN, "move_back"), b.down);
    r.across -= Edge((pad.buttons & kLeftBit) || pad.lx < -kPushed || key(VK_LEFT, "strafe_left"), b.left);
    r.across += Edge((pad.buttons & kRightBit) || pad.lx > kPushed || key(VK_RIGHT, "strafe_right"), b.right);
    r.buy = Edge(pad.analog[0] > kPressed || key(VK_RETURN, "action"), b.buy);
    r.back = Edge(pad.analog[2] > kPressed || key(VK_BACK, "reload"), b.back);
    r.close = Edge(pad.analog[1] > kPressed, b.close);
    r.toggle = Edge((pad_slot >= 0 && input::PadHeld("change_loadout", pad)) || (keyboard && input::Held("loadout")), b.toggle);
    return r;
}

// Windows' own arrow: it chooses what is under it once it moves, until a key or the pad does
void MovePointer(Buyer& b, uint32_t p) {
    const uint32_t view = R32(kViews + p * 4);
    if (!view) return;
    bomb_shop_ui::View v;
    v.left = G<float>(view + kViewLeft) / 640, v.right = G<float>(view + kViewRight) / 640;
    v.top = G<float>(view + kViewTop) / 480, v.bottom = G<float>(view + kViewBottom) / 480;
    float x, y;
    if (!input::Pointer({(v.left + v.right) / 2, (v.top + v.bottom) / 2}, x, y)) return;
    if (b.at_x >= 0 && (x != b.at_x || y != b.at_y)) b.pointer = true;
    b.at_x = x, b.at_y = y;
    bomb_shop_ui::FromDisplay(v, x, y, b.px, b.py);
}

void Shop(X86Context& ctx, uint32_t p, Buyer& b, uint32_t who) {
    const Pressed pressed = Read(p, b);
    const bool keyboard = int(p) == input::KeyboardPlayer();
    const bool clicked = Edge(keyboard && (input::LeftButton() || input::ClickHeld(false)), b.click);
    const bool clicked_back = Edge(keyboard && input::ClickHeld(true), b.click_back);
    if (b.open && pressed.close && b.swap != kNone) return void(b.swap = kNone);
    if (pressed.toggle || (b.open && pressed.close)) {
        b.swap = kNone;
        b.open = !b.open;
        return;
    }
    if (!b.open) return void(b.at_x = -1);
    if (keyboard) MovePointer(b, p);
    if (keyboard) input::KeepKeys({VK_LBUTTON, VK_RBUTTON, VK_RETURN, VK_BACK}, {"action", "reload", "loadout", "fire", "aim"});

    if (b.swap != kNone) {  // which of the two goes for the new one
        std::vector<size_t> guns;
        for (size_t i = 0; i < b.has.size(); i++)
            if (IsGun(kWares[b.has[i].ware].kind)) guns.push_back(i);
        if (guns.size() < kMostGuns) return void(b.swap = kNone);
        size_t at = size_t(std::ranges::find(guns, b.swap_for) - guns.begin()) % guns.size();
        const int step = pressed.across ? pressed.across : pressed.along;
        if (step) at = (at + guns.size() + size_t(step + int(guns.size()))) % guns.size(), b.pointer = false;
        bool on = false;
        for (size_t i = 0; b.pointer && i < guns.size(); i++)
            if (bomb_shop_ui::EquippedBox(b.has.size() + game::BombCarriedBy(p), guns[i]).Has(b.px, b.py)) at = i, on = true;
        b.swap_for = guns[at];
        if (pressed.back || clicked_back) return void(b.swap = kNone);
        if (pressed.buy || (clicked && on)) {
            const size_t ware = std::exchange(b.swap, kNone);
            game::PlayShopSound(ctx, Buy(ctx, p, ware, who, b.swap_for) ? game::ShopSound::Buys : game::ShopSound::Refuses);
        }
        return;
    }
    const uint8_t side = SideOf(p);
    std::array<std::vector<size_t>, kColumns> columns;
    for (size_t c = 0; c < kColumns; c++) columns[c] = InColumn(side, c);
    b.column = (std::min)(b.column, size_t(kColumns) - 1);
    if (pressed.across) {
        const size_t before = columns[b.column].size(), to = (b.column + kColumns + size_t(pressed.across + int(kColumns))) % kColumns;
        // from a column of thin rows to one of large ones, and back, at the same height
        const float middle = bomb_shop_ui::WareBox(kColumns, b.column, before, b.row).y + bomb_shop_ui::WareBox(kColumns, b.column, before, b.row).high / 2;
        b.column = to, b.row = 0;
        float near_ = 1e9f;
        for (size_t r = 0; r < columns[to].size(); r++) {
            const auto box = bomb_shop_ui::WareBox(kColumns, to, columns[to].size(), r);
            if (const float away = std::abs(box.y + box.high / 2 - middle); away < near_) near_ = away, b.row = r;
        }
        b.pointer = false;
    }
    const size_t count = (std::max)(columns[b.column].size(), size_t(1));
    if (pressed.along) b.row = size_t(int(b.row) + int(count) + pressed.along) % count, b.pointer = false;
    b.row = (std::min)(b.row, count - 1);
    bool over = false;
    if (b.pointer)
        for (size_t c = 0; c < kColumns; c++)
            for (size_t r = 0; r < columns[c].size(); r++)
                if (bomb_shop_ui::WareBox(kColumns, c, columns[c].size(), r).Has(b.px, b.py)) b.column = c, b.row = r, over = true;
    if (columns[b.column].empty()) return;
    const size_t ware = columns[b.column][b.row];
    if (pressed.buy || (clicked && over)) {
        if (Buy(ctx, p, ware, who)) game::PlayShopSound(ctx, game::ShopSound::Buys);
        else if (b.swap == kNone) game::PlayShopSound(ctx, game::ShopSound::Refuses);  // else it asks which gun goes
    }
    if ((pressed.back || (clicked_back && over)) && Owns(b, ware)) game::PlayShopSound(ctx, GiveBack(ctx, p, ware, who) ? game::ShopSound::Returns : game::ShopSound::Refuses);
}

void Name(X86Context& ctx) {
    if (std::exchange(g_named, true)) return;
    for (size_t i = 0; i < kWareCount; i++) {
        wheel::Item& item = g_items[i];
        item = g_records[i] ? ItemOf(ctx, g_records[i]) : wheel::Item{};
        if (kWares[i].kind == Kind::Armour) item.bomb = bomb_icons::kVest;
        if (kWares[i].kind == Kind::Kit) item.bomb = bomb_icons::kKit;
        if (kWares[i].name) item.name = game::GameText(kWares[i].name);
    }
}

// keys of one letter each as a single one: WASD
std::vector<std::pair<std::string, std::string>> Together(std::initializer_list<const char*> ids, const std::string& what) {
    std::vector<std::pair<std::string, std::string>> keys;
    std::string all;
    for (const char* id : ids) keys.push_back({input::FirstKey(id), ""}), all += keys.back().first;
    if (all.size() == ids.size()) return {{all, what}};
    keys.back().second = what;
    return keys;
}

// as it is shown: armour with how much of it is left
wheel::Item ItemAs(const Buyer& b, size_t ware) {
    wheel::Item item = g_items[ware];
    if (kWares[ware].kind == Kind::Armour && Owns(b, ware)) item.name += " " + std::to_string(ArmourPercent(b)) + "%";
    return item;
}

bomb_shop_ui::View ViewOf(uint32_t p, const Buyer& b) {
    using game::GameText;
    bomb_shop_ui::View v;
    const uint32_t view = R32(kViews + p * 4);
    if (!view) return v;
    v.left = G<float>(view + kViewLeft) / 640, v.right = G<float>(view + kViewRight) / 640;
    v.top = G<float>(view + kViewTop) / 480, v.bottom = G<float>(view + kViewBottom) / 480;
    const uint8_t side = SideOf(p);
    v.title = GameText("LOADOUT");
    char text[96];
    std::snprintf(text, sizeof text, GameText("%s credits").c_str(), Thousands(b.credits).c_str());
    v.credits = text;
    const int seconds = game::BombChoosingLeft();
    v.seconds = std::to_string(seconds);
    v.share = game::BombChoosingShare();
    v.late = seconds <= 5;
    v.owned_text = GameText("Owned"), v.free_text = GameText("Free"), v.equipped_title = GameText("EQUIPPED");
    if (Clock::now() < b.note_until) v.note = b.note;
    for (size_t c = 0; c < kColumns; c++) {
        bomb_shop_ui::Column column{GameText(kColumnNames[c]), {}};
        for (size_t i : InColumn(side, c)) {
            const int price = std::ranges::find(b.has, i, &Has::instead) != b.has.end() ? 0 : Price(b, i);  // its own from before
            column.wares.push_back({ItemAs(b, i), price, Owns(b, i) && !Worn(b, i), price <= b.credits});
        }
        v.columns.push_back(std::move(column));
    }
    v.column = b.column, v.row = b.row;
    for (const Has& h : b.has) v.equipped.push_back(ItemAs(b, h.ware));
    if (game::BombCarriedBy(p)) {
        wheel::Item bomb;
        bomb.bomb = bomb_icons::kBomb;
        bomb.name = GameText("Bomb");
        v.equipped.push_back(bomb);
    }
    if (b.swap != kNone) {
        std::snprintf(text, sizeof text, GameText("Which gun do you give for the %s?").c_str(), g_items[b.swap].name.c_str());
        v.equipped_title = text;
        v.swap = int(b.swap_for);
        for (const Has& h : b.has)
            v.back.push_back(!IsGun(kWares[h.ware].kind) ? "" : "+" + Thousands(PaidBack(b, h)));
    }
    const bool keyboard = int(p) == input::KeyboardPlayer() && input::KeyboardActive();
    v.pad = !keyboard;
    if (b.swap != kNone && keyboard) {
        v.keys = Together({"strafe_left", "strafe_right"}, GameText("Choose"));
        v.keys.insert(v.keys.end(), {{input::FirstKey("action"), ""}, {"LMB", GameText("Replace")}, {input::FirstKey("reload"), ""}, {"RMB", GameText("Cancel")}});
    } else if (b.swap != kNone) {
        v.keys = {{"D-PAD", GameText("Choose")}, {"A", GameText("Replace")}, {"B", GameText("Cancel")}};
    } else if (keyboard) {
        v.keys = Together({"move_forward", "strafe_left", "move_back", "strafe_right"}, GameText("Choose"));
        v.keys.insert(v.keys.end(), {{input::FirstKey("action"), ""}, {"LMB", GameText("Select")}, {input::FirstKey("reload"), ""}, {"RMB", GameText("Return")}, {input::FirstKey("loadout"), GameText("Close")}});
    } else {
        v.keys = {{"D-PAD", GameText("Choose")}, {"A", GameText("Select")}, {"X", GameText("Return")}, {"B", GameText("Close")}};
    }
    return v;
}

}  // namespace

void game::ReadyBombShop() {
    ReadyAnnouncer();
    g_records = {};
    g_buyers = {};
    g_named = false;
    g_second_half = false;
    std::array<uint32_t, kWareCount> sold{};
    std::vector<uint32_t> weapons, lent;
    for (size_t i = 0; i < kWareCount; i++) {
        uint32_t w = kWares[i].weapon;
        if (w >= kPcGun && !PcGunOffered(w - kPcGun)) w = kWares[i].instead;
        sold[i] = w;
        if (!w) continue;
        if (w < kPcGun) weapons.push_back(w);
        else if (!PcGunRecord(w - kPcGun)) lent.push_back(w);
    }
    weapons.insert(weapons.end(), lent.begin(), lent.end());
    weapons.push_back(kKnife);  // everyone's, though the shop does not show it
    if (!lent.empty()) LendPcGuns(weapons);  // the knife with them
    else if (!KnifeInPlay()) LendKnife(weapons);
    LendExpBow(weapons);
    int count = 0;
    for (size_t i = 0; i < kWareCount; i++) {
        g_records[i] = sold[i] < kPcGun ? sold[i] : PcGunRecord(sold[i] - kPcGun);
        count += g_records[i] != 0;
    }
    LOGR("bomb shop: %d weapons sold", count);
}

// the grapple's places, among the level's things
static bool Hooks() {
    constexpr uint32_t kFirstThing = 0x1DF34C, kNext = 0x14, kUsed = 0xD8;
    constexpr uint8_t kHook = 0x51;
    for (uint32_t thing = R32(kFirstThing); thing; thing = R32(thing + kNext))
        if (G<uint8_t>(thing + kUsed) && G<uint8_t>(thing + kType) == kHook) return true;
    return false;
}

// mines and grenades still about from the round before
static void ClearRounds() {
    constexpr uint32_t kObjects = 0x1DF34C, kNext = 0x14, kMost = 20000;
    constexpr uint32_t kFlagsOut = 0xDA;
    constexpr uint8_t kRound = 5, kLeaves = 1;
    int cleared = 0;
    for (uint32_t o = R32(kObjects), i = 0; o && i < kMost; o = R32(o + kNext), i++)
        if (G<uint8_t>(o + kType) == kRound) G<uint8_t>(o + kFlagsOut) |= kLeaves, cleared++;
    if (cleared) LOGR("bomb shop: %d mines and grenades of the last round go", cleared);
}

void game::BombShopRound(X86Context& ctx, int round) {
    ClearBombGuns(ctx);
    ClearRounds();
    g_hooks = Hooks();
    const bool anew = round <= 1 || g_second_half != BombSwapped();
    g_second_half = BombSwapped();
    for (uint32_t slot = 0; slot < slots::kAll; slot++) {
        Buyer& b = g_buyers[slot];
        const uint32_t who = ObjectIn(slot);
        const uint8_t side = SideOf(slot);
        const bool here = who && R32(who + kOwn) && !LanPuppet(who);
        if (anew) b.credits = kFirstCredits, b.losses = 0, b.has.clear();
        else if (here && Alive(ctx, who)) Carries(b, slot, who, side);
        else b.has.clear();
        if (!Guns(b)) Add(b, {Free(side)});
        b.armour_before = 0;
        b.alive = b.from_spawn = b.open = b.offered = false;
        b.hold = 0, b.swap = b.out = kNone;
        b.lies.clear();
        b.column = kRifles, b.row = 0, b.pointer = false, b.at_x = -1;
        b.px = bomb_shop_ui::kWide / 2, b.py = bomb_shop_ui::kHigh / 2;
        if (!here) continue;
        const int before = b.credits;
        if (slot >= slots::kPeople) BotBuys(ctx, slot);
        std::string has;
        for (const Has& h : b.has) has += " " + std::to_string(h.ware);
        LOGR("bomb shop: slot %u has %d credits, %d after buying, wares%s", slot, before, b.credits, has.c_str());
    }
}

uint32_t game::BombShopFirstWeapon(uint32_t slot) {
    if (slot >= slots::kAll) return 0;
    Buyer& b = g_buyers[slot];
    if (!Guns(b)) Add(b, {Free(SideOf(slot))});
    b.from_spawn = true;
    return Best(b);
}

void game::BombShopFrame(X86Context& ctx, bool match) {
    constexpr float kMenuAfter = 1;  // seconds of the map alone
    std::vector<bomb_shop_ui::View> views;
    const uint32_t people = (std::min)(R32(kHumans), slots::kPeople);
    const bool choosing = match && BombChoosing();
    if (choosing && !g_hooks) g_hooks = Hooks();  // the level's things come in after the first round is set
    if (match) {
        const X86Context before = ctx;
        Name(ctx);
        const auto now = Clock::now();
        for (uint32_t slot = 0; slot < slots::kAll; slot++) {
            const uint32_t who = ObjectIn(slot);
            Buyer& b = g_buyers[slot];
            if (!who || !R32(who + kOwn) || !R32(who + kHandWeapon) || LanPuppet(who) || !Alive(ctx, who)) {
                b.alive = b.open = false;
                b.lies.clear();
                continue;
            }
            const bool player = G<uint8_t>(who + kType) == kPlayer;
            if (!b.alive) {
                b.alive = true, b.from_spawn = false;
                if (!Guns(b)) Add(b, {Free(SideOf(slot))});
                Empty(who, player, b);
                for (const Has& h : b.has) GiveWare(ctx, who, player, h.ware);
                TakeOut(ctx, who, player, b, Best(b));
            }
            AddKnife(ctx, who, player, Best(b));
            if (b.hold && player) {  // the game takes out what it had in mind for a frame or so after the pack changes
                const uint32_t hand = R32(who + kHandWeapon);
                if (now > b.hold_until || BaseOf(G<uint8_t>(hand + kInHand)) == BaseOf(b.hold)) b.hold = 0;
                else if (PackOf(who, true).Has(b.hold)) G<uint8_t>(hand + kWanted) = uint8_t(b.hold);
            }
            if (!choosing) {
                b.open = b.offered = false, b.swap = kNone;
                LyingGuns(ctx, slot, who, player, b);
            }
            const Pack pack = PackOf(who, player);
            b.out = GunOut(b, pack, G<uint8_t>(R32(who + kHandWeapon) + kInHand));
            if (b.out != kNone) b.falls = Falls(who, pack, b.out);
            if (!choosing || slot >= people || !player) continue;
            // a button still held from the last round's fight, its bomb, a menu or a line of the chat buys nothing
            auto held = [&] { b.up = b.down = b.left = b.right = b.buy = b.back = b.toggle = b.close = b.click = b.click_back = true; };
            if (app::MenuOpen() || input::InMenu()) {
                held();
                continue;
            }
            if (!b.offered && !b.open && BombChoosingFor() >= kMenuAfter) b.open = true, held();
            b.offered |= b.open;
            if (chat::Typing() && int(slot) == input::KeyboardPlayer()) held();
            else Shop(ctx, slot, b, who);
            if (b.open) views.push_back(ViewOf(slot, b));
        }
        ctx = before;
    }
    BombKeys(choosing || BombWaiting());
    if (!views.empty() || g_shown) {
        g_shown = !views.empty();
        bomb_shop_ui::Show(std::move(views));
    }
}

std::string game::BombShopPaid(uint32_t player) { return player < slots::kPeople && Clock::now() < g_buyers[player].paid_until ? g_buyers[player].paid : std::string(); }

bool game::BombShopOpen(uint32_t player) { return player < slots::kAll && g_buyers[player].open; }

bool game::BombShopOffered(uint32_t player) { return player < slots::kAll && g_buyers[player].offered; }

bool game::BombShopTakesMouse(int player) {
    return player >= 0 && player < int(slots::kPeople) && BombDefusal() && BombChoosing();
}

void game::BombShopKilled(X86Context& ctx, uint32_t by, uint32_t who) {
    if (who < slots::kAll) Pay(who, kDied);
    BombShopFell(ctx, who);
    if (by >= slots::kAll || who >= slots::kAll || by == who || SideOf(by) == SideOf(who)) return;
    const uint32_t held = KillWeapon(by, who);  // what killed, which need not be in hand any more
    int pays = 200;
    if (held == kKnife) pays = kKnifePays;
    for (size_t i = 0; held && i < kWareCount; i++)
        if (g_records[i] && BaseOf(g_records[i]) == BaseOf(held)) pays = KillPays(kWares[i].kind);
    LOGR("bomb shop: slot %u is paid %d for slot %u, weapon %X", by, pays, who, held);
    Pay(by, pays);
}

void game::BombShopFell(X86Context& ctx, uint32_t who) {
    if (who < slots::kAll && ObjectIn(who) && !LanPuppet(ObjectIn(who)) && std::exchange(g_buyers[who].out, kNone) != kNone) LayBombGun(ctx, g_buyers[who].falls);
}

bool game::DropBombGun(X86Context& ctx, uint32_t player) {
    constexpr float kAhead = 1.0f, kStop = 0.2f;
    const uint32_t who = player < slots::kPeople ? ObjectIn(player) : 0;
    if (!who || !R32(who + kHandWeapon) || !g_buyers[player].alive) return false;
    Buyer& b = g_buyers[player];
    const Pack pack = PackOf(who, true);
    const uint32_t in_hand = G<uint8_t>(R32(who + kHandWeapon) + kInHand);
    const size_t ware = in_hand ? GunOut(b, pack, in_hand) : kNone;
    if (ware == kNone || BaseOf(g_records[ware]) != BaseOf(in_hand)) return false;
    BombGun left = Leaves(who, pack, b, ware);
    // ahead, or up to the wall there
    const float yaw = G<float>(who + kYaw);
    const bones::V from{left.at[0], left.at[1] + 0.2f, left.at[2]}, way{std::sin(yaw), 0, std::cos(yaw)};
    const X86Context before = ctx;
    const bones::Hit wall = bones::Ray(ctx, who, from, from + way * (kAhead + kStop), bones::kLevelOnly);
    ctx = before;
    const float ahead = wall.met ? (std::max)(0.0f, bones::Length(wall.at - from) - kStop) : kAhead;
    left.at[0] += way.x * ahead, left.at[2] += way.z * ahead;
    left.turn = yaw + 1.2f;
    left.id = LayBombGun(ctx, left);
    b.dropped = left;
    const uint32_t next = Best(b);
    TakeOut(ctx, who, true, b, next ? next : KnifeOffered() ? uint32_t(kKnife) : kUnarmed);
    b.out = kNone;
    LOGR("bomb guns: slot %u drops ware %u", player, unsigned(ware));
    return true;
}

// one that another copy's player had first
void game::BombShopLoses(X86Context& ctx, uint32_t slot, uint8_t ware) {
    const uint32_t who = slot < slots::kAll ? ObjectIn(slot) : 0;
    if (!who || ware >= kWareCount || !g_records[ware] || !R32(who + kHandWeapon)) return;
    Buyer& b = g_buyers[slot];
    const bool player = G<uint8_t>(who + kType) == kPlayer;
    const Pack pack = PackOf(who, player);
    if (!Owns(b, ware) || !pack.Has(g_records[ware])) return;
    const uint32_t in_hand = G<uint8_t>(R32(who + kHandWeapon) + kInHand);
    const bool held = in_hand && BaseOf(in_hand) == BaseOf(g_records[ware]);
    Leaves(who, pack, b, ware);
    if (held) {
        const uint32_t next = Best(b);
        TakeOut(ctx, who, player, b, next ? next : KnifeOffered() ? uint32_t(kKnife) : kUnarmed);
    }
    LOGR("bomb guns: slot %u gives ware %u up, another had it first", slot, unsigned(ware));
}

void game::BombShopPays(uint32_t slot, int credits) { Pay(slot, credits); }

void game::BombShopOver(bool attackers, bool by_bomb, bool planted) {
    for (uint32_t slot = 0; slot < slots::kAll; slot++) {
        if (!ObjectIn(slot)) continue;
        Buyer& b = g_buyers[slot];
        const bool attacks = SideOf(slot) == kAttackers;
        if (attacks == attackers) {
            b.losses = 0;
            Pay(slot, by_bomb ? kWinByBomb : kWin);
            continue;
        }
        Pay(slot, kLoss[(std::min)(b.losses, int(std::size(kLoss)) - 1)] + (attacks && planted ? kPlantedAndLost : 0));
        b.losses++;
    }
}

uint32_t game::BombWareRecord(uint8_t ware) { return ware < kWareCount && IsGun(kWares[ware].kind) ? g_records[ware] : 0; }
std::string game::BombGunPrompt(uint32_t player) { return player < slots::kPeople ? g_buyers[player].lies : std::string(); }

bool game::HasDefuseKit(uint32_t slot) {
    return slot < slots::kAll && std::ranges::any_of(g_buyers[slot].has, [](const Has& h) { return kWares[h.ware].kind == Kind::Kit; });
}
float game::BombArmour(uint32_t slot) {
    const bool has = slot < slots::kAll && std::ranges::any_of(g_buyers[slot].has, [](const Has& h) { return kWares[h.ware].kind == Kind::Armour; });
    return has ? g_buyers[slot].armour : 0;
}
