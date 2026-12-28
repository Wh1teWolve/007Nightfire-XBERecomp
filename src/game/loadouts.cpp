// Loadouts: see loadouts.h. The spawn hooks in gun_game.cpp give a player the loadout's first weapon in place of the
// set's starting weapon (SpawnFirstWeapon); its second comes in the next frame here, and a loadout taken from the list
// takes the last one's two away and gives its own.
#include "game/loadouts.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <iterator>
#include <random>
#include <string>
#include <utility>
#include <windows.h>

#include "app/app.h"
#include "common/loadouts_ui.h"
#include "common/match_slots.h"
#include "common/menu.h"
#include "common/mouse_keyboard.h"
#include "common/options.h"
#include "common/saved_loadouts.h"
#include "common/pad_binds.h"
#include "common/translations.h"
#include "common/ui_atlas.h"
#include "core/log.h"
#include "game/bomb_mode.h"
#include "game/exploding_arrows.h"
#include "game/hud_corner.h"
#include "game/knife.h"
#include "game/lan_match.h"
#include "game/mp9_silencer.h"
#include "game/pc_guns.h"
#include "game/random_weapons.h"
#include "game/round_modes.h"
#include "game/spawn_weapons.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;
using Clock = std::chrono::steady_clock;
namespace slots = match_slots;

constexpr uint32_t kMultiplayer = 0x260018, kHumans = 0x260044, kMatchStep = 0x262920;
constexpr uint32_t kLevel = 0x1F658C, kMenusLevel = 0x07000048;

// weapon records
constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C;
constexpr uint32_t kRecordBase = 0x02, kRecordMode = 0x30, kRecordName = 0x38;
constexpr uint32_t kRecordAmmo = 0x90, kRecordClip = 0x92;
constexpr uint32_t kMostAmmo = 0x18CE0A, kAmmoSize = 12;
constexpr uint32_t kScopedSg552 = 0x19, kSilenced = 0x500000F, kUnarmed = 0x01;
constexpr uint32_t kText = 0x6D460;  // (id, 0)

// characters
constexpr uint32_t kHandWeapon = 0xB8, kOwn = 0xBC, kState = 0xD0, kType = 0xDB;
constexpr uint32_t kInHand = 0x52, kWanted = 0x53;
constexpr uint8_t kComputer = 2, kPlayer = 3;
constexpr uint16_t kUp = 1;
constexpr uint32_t kBrain = 0x974;  // a computer player's, in its own
constexpr uint32_t kGive = 0xBA5E0, kGiveComputer = 0x1E6F0;  // (its own, weapon, rounds)
constexpr uint32_t kTakeOut = 0x1E470;                        // (its own, weapon, 0, 0)
constexpr uint32_t kIsDown = 0x1A190;                         // (a computer player)
constexpr uint32_t kRounds = 999;

// the players' input, a block each (keyboard.cpp)
constexpr uint32_t kPlayer1Actions = 0x1FE6E4, kPlayerBlock = 0x158, kBlockPort = 0x142;
constexpr uint32_t kFirstHeldBack = 6;  // the values after moving and looking: they wait while the list is open

// the players' views on the 640 by 480 frame
constexpr uint32_t kViews = 0x1F661C, kViewLeft = 0xDC, kViewRight = 0xE0, kViewTop = 0xE4, kViewBottom = 0xE8;
constexpr float kFrameWidth = 640, kFrameHeight = 480;

constexpr float kPromptSeconds = 8;

uint32_t Record(uint32_t weapon) { return kRecords + weapon * kRecordSize; }
uint32_t BaseOf(uint32_t weapon) { return G<uint16_t>(Record(weapon) + kRecordBase); }
uint32_t ObjectIn(uint32_t slot) { return R32(slots::kObjects + slot * slots::kSize); }

// what is chosen here, and a match's
bool g_on = false;
bool g_map_weapons = true;
std::optional<game::LoadoutRules> g_given;

// the match's: records, the first loadout's taken from the set, or kRandomize
struct Two {
    uint32_t first = 0, second = 0;
};
std::vector<Two> g_match;
bool g_active = false;
bool g_bomb = false;  // Bomb Defusal's: each player has some of them in each round
std::vector<loadouts_ui::Loadout> g_items;  // as the list shows them, named once in the match
bool g_named = false;

// which of the match's a player may have now
struct Offer {
    int first = 0, count = 0;
    const Two& operator[](int i) const { return g_match[size_t(first + i)]; }
};
Offer OfferOf(uint32_t slot) {
    const int all = int(g_match.size());
    if (!g_bomb) return {0, all};
    const game::BombOffer offer = game::BombOffered(slot);
    return {offer.first, (std::min)(offer.count, all - offer.first)};
}

// what a loadout gives this time
Two Drawn(const Two& of) {
    Two two = of;
    if (two.first == game::kRandomize) two.first = game::RandomWeapon(true, of.second);
    if (two.second == game::kRandomize) two.second = game::RandomWeapon(false, two.first);
    return two;
}

struct Player {
    int choice = 0;         // the loadout it comes in with
    Two has;                // what the last one gave
    int armed = -1;         // the loadout it has now, -1 none yet
    bool alive = false;     // in the match last frame: a new life starts when it comes up again
    bool from_spawn = false;  // the spawn hook gave the first weapon of its choice already
    uint32_t hold = 0;        // a person's weapon to be taken out, asked for again until it is in hand
    Clock::time_point hold_until{};
    Clock::time_point spawned{};
    bool open = false;
    bool letting_go = false;  // closed by a button still held, which does nothing else until it is let go
    int highlight = 0;
    // the buttons and keys as they were last frame
    bool toggle = false, up = false, down = false, take = false, close = false;
    std::array<bool, game::kMostOffered> digits{};
    bool offered = false;  // Bomb Defusal: the list was opened by itself in this round
};
std::array<Player, slots::kAll> g_players;
bool g_views_shown = false;

struct Pack {  // what a character carries
    uint32_t weapons;  // 12 bytes each: the rounds in it, a word, then whether it has it
    uint32_t rounds;   // a word for each kind
    bool Has(uint32_t weapon) const { return G<uint8_t>(weapons + BaseOf(weapon) * 12 + 2) != 0; }
    void Take(uint32_t weapon) const {
        for (uint32_t w : {weapon, BaseOf(weapon)}) {
            G<uint16_t>(weapons + w * 12) = 0;
            G<uint8_t>(weapons + w * 12 + 2) = 0;
        }
    }
    void Fill(uint32_t weapon) const {
        uint32_t kind = G<uint8_t>(Record(weapon) + kRecordAmmo);
        uint16_t most = game::IsExpBow(weapon) ? game::kExpBowSpare : G<uint16_t>(kMostAmmo + kind * kAmmoSize);
        G<uint16_t>(rounds + kind * 2) = most;
        if (!most && weapon != kUnarmed) G<uint16_t>(weapons + BaseOf(weapon) * 12) = G<uint16_t>(Record(weapon) + kRecordClip);
    }
};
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

bool InMatch() { return R32(kMultiplayer) && R32(kLevel) != kMenusLevel && R32(slots::kObjects); }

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

// from one loadout to another: what the last one gave goes, unless the new one has it too
uint32_t g_set_start = 0;  // the set's starting weapon, which the game gives at each spawn
uint32_t g_lay_start = 0;  // the first loadout's first, laid in the starting weapon's places, 0 for the set's

void Rearm(X86Context& ctx, uint32_t who, const Two& last, const Two& next) {
    bool player = G<uint8_t>(who + kType) == kPlayer;
    Pack pack = PackOf(who, player);
    for (uint32_t w : {last.first, last.second})
        if (w && w != game::kRandomize && w != kUnarmed && BaseOf(w) != BaseOf(next.first) && (!next.second || BaseOf(w) != BaseOf(next.second)) && pack.Has(w))
            pack.Take(w);
    Give(ctx, who, player, next.first);
    Give(ctx, who, player, next.second);
    Hold(ctx, who, player, next.first);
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

bool Edge(bool now, bool& was) {
    bool before = std::exchange(was, now);  // on a key let go too, or it would only ever count once
    return now && !before;
}

// a person's keys or buttons this frame: the list opened, moved through and taken from
void TakeInput(X86Context& ctx, uint32_t p, Player& pl, float prompt) {
    bool keyboard = int(p) == input::KeyboardPlayer();
    int pad_slot = PadOf(p);
    input::Pad pad = pad_slot >= 0 ? game::ControllerPad(pad_slot) : input::Pad{};
    constexpr uint16_t kUpBit = 0x01, kDownBit = 0x02;
    constexpr uint8_t kPressed = 0x40;
    bool pad_toggle = pad_slot >= 0 && input::PadHeld("change_loadout", pad);
    bool toggle = pad_toggle || (keyboard && input::Held("loadout"));
    bool up = (pad.buttons & kUpBit) || (keyboard && input::KeyHeld(VK_UP));
    bool down = (pad.buttons & kDownBit) || (keyboard && input::KeyHeld(VK_DOWN));
    bool take = pad.analog[0] > kPressed || (keyboard && (input::KeyHeld(VK_RETURN) || input::Held("action")));
    bool close = pad.analog[1] > kPressed || (keyboard && input::KeyHeld(VK_ESCAPE));
    std::array<bool, game::kMostOffered> digits{};
    const Offer offer = OfferOf(p);
    for (size_t i = 0; keyboard && i < digits.size(); i++) digits[i] = input::KeyHeld(int('1' + i));
    bool toggled = Edge(toggle, pl.toggle), upped = Edge(up, pl.up), downed = Edge(down, pl.down);
    bool taken = Edge(take, pl.take), closed = Edge(close, pl.close);
    int direct = -1;
    for (size_t i = 0; i < digits.size(); i++)
        if (Edge(digits[i], pl.digits[i]) && int(i) < offer.count) direct = int(i);
    uint32_t actions = kPlayer1Actions + p * kPlayerBlock;
    auto hold_back = [&] {
        for (uint32_t v = kFirstHeldBack; v < input::kActionValues; v++) G<float>(actions + v * 4) = 0.0f;
    };
    pl.letting_go = pl.letting_go && !pl.open && (take || close || toggle);
    if (pl.letting_go) hold_back();
    if (!pl.open) {
        if (prompt <= 0) return;
        // the button opens the list while the line shows, not what it does otherwise (BACK's vision modes)
        if (pad_toggle) {
            size_t count = 0;
            const input::PadAction* pads = input::PadActions(&count);
            int button = -1;
            for (size_t i = 0; i < count; i++)
                if (std::string_view(pads[i].id) == "change_loadout") button = input::PadBinding(i);
            for (size_t i = 0; i < count; i++)
                if (!pads[i].host && input::PadBinding(i) == button) G<float>(actions + pads[i].value * 4) = 0.0f;
        }
        if (toggled) {
            pl.open = true;
            pl.highlight = pl.armed >= 0 ? pl.armed : pl.choice;
        }
        return;
    }
    // while it is open the player moves and looks but does nothing else, and the list's keys do neither
    hold_back();
    if (keyboard) input::KeepKeys({VK_UP, VK_DOWN, VK_RETURN, VK_ESCAPE, '1', '2', '3', '4', '5', '6', '7'}, {"action", "loadout"});
    pl.letting_go = true;
    int count = offer.count;
    if (upped) pl.highlight = (pl.highlight + count - 1) % count;
    if (downed) pl.highlight = (pl.highlight + 1) % count;
    if (direct >= 0) {
        pl.highlight = direct;
        taken = true;
    }
    if (toggled || closed) pl.open = false;
    if (!taken) return;
    pl.open = false;
    pl.choice = pl.highlight;
    uint32_t who = ObjectIn(p);
    if (pl.armed != pl.choice) {
        const Two next = Drawn(offer[pl.choice]);
        Rearm(ctx, who, pl.has, next);
        pl.has = next;
        pl.hold = next.first;
        pl.hold_until = Clock::now() + std::chrono::seconds(1);
    }
    pl.armed = pl.choice;
}

// the loadout a player comes in with: its own, a computer player's at random each time
void Choose(uint32_t slot, Player& pl) {
    const int count = OfferOf(slot).count;
    if (slot >= slots::kPeople) {
        static std::mt19937 random{std::random_device{}()};
        pl.choice = int(std::uniform_int_distribution<int>(0, count - 1)(random));
    }
    pl.choice = std::clamp(pl.choice, 0, count - 1);
}

// Bomb Defusal: what a round before left in the pack, all but the hands, the knife and the grapple
void Empty(uint32_t who, const Two& next) {
    constexpr uint32_t kLastRecord = 0x60, kGrapple = 0x50, kWatch = 0x45;
    const Pack pack = PackOf(who, G<uint8_t>(who + kType) == kPlayer);
    for (uint32_t w = kUnarmed + 1; w < kLastRecord; w++) {
        if (w == game::kKnife || w == kGrapple || w == kWatch || !G<uint8_t>(pack.weapons + w * 12 + 2)) continue;
        if (BaseOf(w) != BaseOf(next.first) && (!next.second || BaseOf(w) != BaseOf(next.second))) pack.Take(w);
    }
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

void Name(X86Context& ctx) {
    if (g_named) return;
    g_items.clear();
    for (const Two& two : g_match) g_items.push_back({ItemOf(ctx, two.first), ItemOf(ctx, two.second)});
    g_named = true;
}

}  // namespace

std::vector<game::Loadout> game::OwnLoadouts() {
    const std::vector<uint32_t>& saved = SavedLoadouts();
    std::vector<Loadout> loadouts;
    for (size_t i = 0; i + 1 < saved.size() && loadouts.size() < kMostLoadouts; i += 2) loadouts.push_back({WithoutPcMp9(saved[i]), WithoutPcMp9(saved[i + 1])});
    if (loadouts.empty()) loadouts.push_back({});
    return loadouts;
}

void game::SetOwnLoadouts(const std::vector<Loadout>& loadouts) {
    std::vector<uint32_t> saved;
    for (size_t i = 0; i < loadouts.size() && i < kMostLoadouts; i++) {
        saved.push_back(loadouts[i].first);
        saved.push_back(loadouts[i].first ? loadouts[i].second : 0);
    }
    if (saved.empty()) saved = {0, 0};
    SavedLoadouts() = saved;
}

bool game::OwnLoadoutsOn() { return g_on; }
void game::SetOwnLoadoutsOn(bool on) { g_on = on; }
bool game::OwnMapWeapons() { return g_map_weapons; }
void game::SetOwnMapWeapons(bool on) { g_map_weapons = on; }

game::LoadoutRules game::OwnLoadoutRules() { return {g_on, g_map_weapons, OwnLoadouts()}; }
void game::SetMatchLoadoutRules(std::optional<LoadoutRules> rules) { g_given = std::move(rules); }
bool game::MatchMapWeapons() { return g_given ? g_given->map_weapons : g_map_weapons; }

std::vector<uint32_t> game::LoadoutConsoleWeapons() {
    LoadoutRules rules = g_given.value_or(OwnLoadoutRules());
    std::vector<uint32_t> weapons;
    if (!rules.on || ModeSpawnWeapons()) return weapons;
    for (const Loadout& l : rules.loadouts)
        for (uint32_t w : {WithoutPcMp9(l.first), WithoutPcMp9(l.second)})
            if (w && w < kPcGun) weapons.push_back(w);
    return weapons;
}

bool game::LoadoutsRandomize() {
    return g_active && std::ranges::any_of(g_match, [](const Two& two) { return two.first == kRandomize || two.second == kRandomize; });
}

void game::LoadoutsNewRound() {
    for (Player& pl : g_players) {
        pl.alive = pl.open = pl.from_spawn = pl.offered = false;
        pl.armed = -1;
        pl.hold = 0;
    }
}

void game::PrepareLoadouts(const MatchWeapons& set) {
    LoadoutRules rules = g_given.value_or(OwnLoadoutRules());
    g_bomb = BombDefusal() && R32(kMultiplayer);
    if (g_bomb) {
        rules = {true, false, {}};
        for (const BombLoadout& l : BombLoadouts()) rules.loadouts.push_back({l.first, l.second});
    }
    g_match.clear();
    g_items.clear();
    g_named = false;
    g_players = {};
    g_lay_start = 0;
    g_active = rules.on && (g_bomb || !ModeSpawnWeapons()) && R32(kMultiplayer);
    if (!g_active) return;
    // the PC guns among them, by their numbers, become records lent them; the set's and the console weapons the
    // loadouts have keep theirs
    std::vector<uint32_t> weapons(set.begin(), set.end());
    std::vector<uint32_t> wanted;
    for (const Loadout& l : rules.loadouts) {
        for (uint32_t w : {WithoutPcMp9(l.first), WithoutPcMp9(l.second)}) {
            if (w >= kPcGun && w - kPcGun < kAllGuns && PcGunOffered(w - kPcGun) && !PcGunRecord(w - kPcGun)) wanted.push_back(w);
            else if (w && w < kPcGun) weapons.push_back(w);
        }
    }
    weapons.insert(weapons.end(), wanted.begin(), wanted.end());
    if (g_bomb) weapons.push_back(kKnife);  // everyone's, though no loadout lists it
    // the knife's record is empty unless lent: the stock sets never lend it, so a loadout with it lends it here
    bool knife = std::ranges::find(weapons, kKnife) != weapons.end();
    if (!wanted.empty()) LendPcGuns(weapons);  // the knife with them; none of the others' records is lent
    else if (knife && !KnifeInPlay()) LendKnife(weapons);
    LendExpBow(weapons);
    auto record = [](uint32_t w) -> uint32_t {
        w = WithoutPcMp9(w);
        if (w < kPcGun || w == kRandomize) return w;
        uint32_t lent = w - kPcGun < kAllGuns ? PcGunRecord(w - kPcGun) : 0;
        return lent ? lent : 0x06;  // a gun this copy can't have: the P99
    };
    for (const Loadout& l : rules.loadouts) {
        Two two = l.first ? Two{record(l.first), record(l.second)} : Two{set[0], 0};
        if (!two.first) two.first = 0x06;
        g_match.push_back(two);
        if (!g_bomb && g_match.size() == kMostLoadouts) break;
    }
    if (g_match.empty()) g_match.push_back({set[0], 0});
    g_set_start = set[0];
    // the knife lies nowhere: its places keep the set's
    bool knife_first = !rules.loadouts.empty() && rules.loadouts[0].first == kKnife;
    g_lay_start = g_match[0].first != set[0] && !knife_first ? g_match[0].first : 0;
    LOGR("loadouts: %zu in the match, the first %X and %X", g_match.size(), g_match[0].first, g_match[0].second);
}

uint32_t game::LoadoutStartWeapon() { return g_active ? g_lay_start : 0; }

uint32_t game::SpawnFirstWeapon(uint32_t slot) {
    if (slot >= slots::kAll || !InMatch()) return 0;
    if (!g_active || g_match.empty()) return SetStartsRandom() ? RandomWeapon(true) : 0;
    Player& pl = g_players[slot];
    Choose(slot, pl);
    pl.from_spawn = true;
    pl.has = Drawn(OfferOf(slot)[pl.choice]);
    return pl.has.first;
}

void game::LoadoutsFrame(X86Context& ctx) {
    bool match = g_active && InMatch() && !R32(kMatchStep);
    if (!match) {
        if (std::exchange(g_views_shown, false)) loadouts_ui::ShowViews({});
        return;
    }
    const X86Context before = ctx;
    Name(ctx);
    auto now = Clock::now();
    std::vector<loadouts_ui::View> views;
    uint32_t humans = (std::min)(R32(kHumans), slots::kPeople);
    for (uint32_t slot = 0; slot < slots::kAll; slot++) {
        uint32_t who = ObjectIn(slot);
        Player& pl = g_players[slot];
        if (!who || !R32(who + kOwn) || !R32(who + kHandWeapon) || LanPuppet(who) || !Alive(ctx, who)) {
            pl.open = false;
            pl.alive = false;
            continue;
        }
        bool player = G<uint8_t>(who + kType) == kPlayer;
        if (!pl.alive) {  // a new life: the spawn hook may have given the first weapon, or the set's start is there
            pl.alive = true;
            if (g_bomb && pl.from_spawn) Empty(who, pl.has);
            if (pl.from_spawn) {
                Give(ctx, who, player, pl.has.second);
            } else {
                Choose(slot, pl);
                pl.has = Drawn(OfferOf(slot)[pl.choice]);
                Rearm(ctx, who, {g_set_start, 0}, pl.has);
                if (g_bomb) Empty(who, pl.has);
            }
            pl.from_spawn = false;
            pl.hold = 0;
            pl.armed = pl.choice;
            pl.spawned = now;
            pl.open = false;
            LOGR("loadouts: slot %u comes in with loadout %d", slot, pl.choice + 1);
        }
        if (g_bomb) AddKnife(ctx, who, player, pl.has.first);
        // the game takes out what it had in mind for a frame or so after the pack changes: ask again
        if (pl.hold && player) {
            uint32_t hand = R32(who + kHandWeapon);
            if (now > pl.hold_until || BaseOf(G<uint8_t>(hand + kInHand)) == BaseOf(pl.hold)) pl.hold = 0;
            else if (PackOf(who, true).Has(pl.hold)) G<uint8_t>(hand + kWanted) = uint8_t(pl.hold);
        }
        if (slot >= humans || !player || app::MenuOpen() || input::InMenu()) continue;  // not over a menu
        float since = std::chrono::duration<float>(now - pl.spawned).count();
        float prompt = since < kPromptSeconds ? 1.0f - since / kPromptSeconds : 0.0f;
        if (g_bomb) {  // only while everyone chooses, when the list is there by itself
            const bool choosing = BombChoosing();
            if (!choosing) pl.open = false;
            if (choosing && !std::exchange(pl.offered, true)) pl.open = true, pl.highlight = pl.choice;
            prompt = choosing && !pl.open ? 1.0f : 0.0f;
        }
        TakeInput(ctx, slot, pl, prompt);
        if (prompt <= 0 && !pl.open) continue;
        uint32_t view = R32(kViews + slot * 4);
        if (!view) continue;
        loadouts_ui::View v;
        v.left = G<float>(view + kViewLeft) / kFrameWidth;
        v.right = G<float>(view + kViewRight) / kFrameWidth;
        v.top = G<float>(view + kViewTop) / kFrameHeight;
        v.bottom = G<float>(view + kViewBottom) / kFrameHeight;
        if (!(v.right > v.left && v.bottom > v.top)) continue;
        Corner corner = ScoreCorner(slot);
        float tall = v.bottom - v.top;
        v.x = corner.found && !corner.right ? corner.x : v.left + 0.03f * (v.right - v.left);
        v.y = (corner.found ? corner.y : v.top + 0.12f * tall) + 0.03f * tall;
        v.prompt = prompt;
        bool keyboard = int(slot) == input::KeyboardPlayer() && input::KeyboardActive();
        v.key = keyboard ? input::FirstKey("loadout") : input::PadButtonOf("change_loadout");
        v.change_text = GameText("Change loadout");
        v.open = pl.open;
        v.chosen = pl.highlight;
        v.title = GameText("CHOOSE LOADOUT");
        if (keyboard) v.keys = {{"UP DOWN", GameText("Choose")}, {"ENTER", GameText("Take")}, {v.key, GameText("Close")}};
        else v.keys = {{"D-PAD UP DOWN", GameText("Choose")}, {"A", GameText("Take")}, {"B", GameText("Close")}};
        v.pad = !keyboard;
        const Offer offer = OfferOf(slot);
        v.loadouts.assign(g_items.begin() + offer.first, g_items.begin() + offer.first + offer.count);
        views.push_back(std::move(v));
    }
    ctx = before;
    g_views_shown = !views.empty();
    loadouts_ui::ShowViews(std::move(views));
}
