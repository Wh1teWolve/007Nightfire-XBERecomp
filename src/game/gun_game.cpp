// Gun Game: see gun_game.h. A player's points (a score's +0x18) are the weapons left behind, so the weapon to hold follows
// from them alone, for people, computer players and the players of a LAN match alike. Nothing lies about but armour, and
// the dead drop nothing.
#include "game/gun_game.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <random>
#include <span>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "common/guest_call.h"
#include "common/lan.h"
#include "common/save_keep.h"
#include "common/translations.h"
#include "common/ui_atlas.h"
#include "core/log.h"
#include "game/drawn_texture.h"
#include "game/gun_game_picture.h"
#include "game/level_start.h"
#include "game/match_banner.h"
#include "game/random_weapons.h"
#include "game/sharpshooter_picture.h"
#include "game/knife.h"
#include "game/lan_match.h"
#include "game/pc_guns.h"
#include "game/round_modes.h"
#include "game/spawn_weapons.h"
#include "game/weapon_sets.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kMultiplayer = 0x260018, kMode = 0x26003C, kArena = 1;
constexpr uint32_t kScoreLimit = 0x260034, kWeaponSet = 0x26004C, kRandomSet = 10;
constexpr uint32_t kRandomWeapons = 0x17E63C;  // words, the starting weapon first
constexpr uint32_t kMatchStep = 0x262920;      // 0 while it is played
constexpr uint32_t kPlayed = 0x262928;         // float, seconds
constexpr uint32_t kLevel = 0x1F658C, kMenusLevel = 0x07000048;

constexpr uint32_t kUnarmed = 0x01;
constexpr uint32_t kOrder[] = {
    0x06,                           // Walther P99
    game::kKnife,                   // the fists where its file is missing
    0x0A,                           // Glock 17
    0x12,                           // Ruger MP9
    0x14,                           // MP5K
    game::kPcGun,                   // P90; the PC version's guns only where a match may have them
    game::kPcGun + game::kFamas,    // FAMAS
    0x1A,                           // AIMS-20
    0x1C,                           // SPAS-12
    0x19,                           // SG 552 with a scope
    game::kPcGun + 2,               // minigun
    0x2A,                           // grenade launcher
    0x2E,                           // AT-600 Scorpion
    0x2C,                           // AT-420 Sentinel, the guided one
    0x33,                           // Phoenix Samurai
    0x1E,                           // winter sniper rifle
    0x11,                           // crossbow
    0x34,                           // fragmentation grenades
    0x0E,                           // Desert Eagle .357
    0x10,                           // Desert Eagle .50
    0x02,                           // Walther PPK
    0x42,                           // Golden Gun
};

// RetroWars's, those that look it with WEAPON MODELS among them: from the weakest to the strongest, the knife last
constexpr uint32_t kRetroGun = game::kPcGun + uint32_t(game::kPcGuns);  // in the order of g_guns (pc_guns.cpp)
constexpr uint32_t kRetroOrder[] = {
    kRetroGun + 7,                // Colt
    0x10,                         // Desert Eagle .50
    kRetroGun + 5,                // TMP9
    kRetroGun + 4,                // MP7
    kRetroGun + 3,                // MP5
    game::kPcGun,                 // P90
    kRetroGun + 6,                // Winchester 1300
    kRetroGun + 2,                // G36C
    kRetroGun + 1,                // M4A1
    kRetroGun + 15,               // XM8
    game::kPcGun + game::kFamas,  // FAMAS
    kRetroGun + 11,               // TAR-21
    kRetroGun + 9,                // AUG
    kRetroGun + 10,               // L85A1
    kRetroGun,                    // AK-47
    kRetroGun + 8,                // M249
    kRetroGun + 14,               // RPG-7
    0x34,                         // fragmentation grenades
    kRetroGun + 12,               // Dragunov SVD
    0x1E,                         // tactical sniper rifle
    kRetroGun + 13,               // AW50F
    game::kKnife,
};

// both orders in one, every weapon of either once, from the weakest to the strongest. It takes every record there is to
// lend (kSpareRecords, pc_guns.cpp).
constexpr uint32_t kMixedOrder[] = {
    0x02,                         // Walther PPK
    0x06,                         // Walther P99
    kRetroGun + 7,                // Colt
    0x0A,                         // Glock 17
    0x0E,                         // Desert Eagle .357
    0x10,                         // Desert Eagle .50
    kRetroGun + 5,                // TMP9
    0x12,                         // Ruger MP9
    kRetroGun + 4,                // MP7
    0x14,                         // MP5K
    kRetroGun + 3,                // MP5
    game::kPcGun,                 // P90
    kRetroGun + 6,                // Winchester 1300
    0x1C,                         // SPAS-12
    kRetroGun + 2,                // G36C
    kRetroGun + 1,                // M4A1
    kRetroGun + 15,               // XM8
    game::kPcGun + game::kFamas,  // FAMAS
    0x19,                         // SG 552 with a scope
    kRetroGun + 11,               // TAR-21
    kRetroGun + 9,                // AUG
    kRetroGun + 10,               // L85A1
    0x1A,                         // AIMS-20
    kRetroGun,                    // AK-47
    kRetroGun + 8,                // M249
    game::kPcGun + 2,             // minigun
    0x2A,                         // grenade launcher
    kRetroGun + 14,               // RPG-7
    0x2E,                         // AT-600 Scorpion
    0x2C,                         // AT-420 Sentinel, the guided one
    0x33,                         // Phoenix Samurai
    kRetroGun + 12,               // Dragunov SVD
    0x1E,                         // tactical sniper rifle
    kRetroGun + 13,               // AW50F
    0x11,                         // crossbow
    0x34,                         // fragmentation grenades
    game::kKnife,
    0x42,                         // Golden Gun
};

bool g_on = false, g_sharpshooter = false;
game::GunGameSet g_set = game::GunGameSet::Nightfire;
std::vector<uint32_t> g_picked;   // the PC guns by their own numbers
std::vector<uint32_t> g_weapons;  // and by the records lent to them, none until a match is set up
std::array<float, match_slots::kAll> g_lost{};

std::vector<uint32_t> Order() {
    std::vector<uint32_t> order;
    const game::GunGameSet set = game::GunGameGuns();
    for (uint32_t weapon : set == game::GunGameSet::RetroWars ? std::span<const uint32_t>(kRetroOrder)
                           : set == game::GunGameSet::Mixed   ? std::span<const uint32_t>(kMixedOrder)
                                                              : kOrder) {
        if (weapon == game::kKnife && !game::KnifeOffered()) weapon = kUnarmed;
        if (weapon < game::kPcGun || game::PcGunOffered(weapon - game::kPcGun)) order.push_back(weapon);
    }
    return order;
}

// weapon records
constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C;
constexpr uint32_t kRecordBase = 0x02;  // word: the weapon it is a mode of
constexpr uint32_t kRecordAmmo = 0x90;  // byte: its kind of rounds
constexpr uint32_t kRecordClip = 0x92;  // word
constexpr uint32_t kMostAmmo = 0x18CE0A, kAmmoSize = 12;
constexpr uint32_t kLastRecord = 0x60;

// characters
constexpr uint32_t kHandWeapon = 0xB8, kOwn = 0xBC, kState = 0xD0, kType = 0xDB;
constexpr uint32_t kInHand = 0x52, kWanted = 0x53;
constexpr uint8_t kComputer = 2, kPlayer = 3;
constexpr uint16_t kUp = 1;
constexpr uint32_t kBrain = 0x974;  // a computer player's, in its own
constexpr uint32_t kLastWeapon = 0x8C0;  // u16, in a person's own: the gadget button's way back
constexpr uint32_t kGrapple = 0x50;

uint32_t Record(uint32_t weapon) { return kRecords + weapon * kRecordSize; }
uint32_t BaseOf(uint32_t weapon) { return G<uint16_t>(Record(weapon) + kRecordBase); }

// the match gives everyone the weapon to hold; Gun Game's points and steps besides
bool Arming() { return (game::GunGame() || game::Sharpshooter()) && R32(kMultiplayer) && R32(kLevel) != kMenusLevel && !g_weapons.empty(); }
bool InMatch() { return game::GunGame() && Arming(); }

uint32_t Steps() { return uint32_t(InMatch() ? g_weapons.size() : Order().size()); }

uint32_t ScoreAt(uint32_t slot) { return match_slots::kScores + slot * match_slots::kSize + 0x18; }
uint32_t ObjectIn(uint32_t slot) { return R32(match_slots::kObjects + slot * match_slots::kSize); }
uint32_t StepOf(uint32_t slot) {
    float points = G<float>(ScoreAt(slot));
    return points > 0 ? std::min(uint32_t(points), uint32_t(g_weapons.size()) - 1) : 0;
}

// Computer players never come close enough to punch, so they keep the weapon before for that kill. With the knife they run
// at whoever they fight (knife_rush.cpp).
bool KeepsLast(uint32_t slot, uint32_t step) {
    return step && g_picked[step] == kUnarmed && slot >= match_slots::kPeople && !game::LanPerson(int(slot));
}
// ---- Sharpshooter's weapon ----

uint32_t g_turn_chosen = 90;    // seconds a weapon, as the page has it
float g_each = 90;              // and in this match
constexpr int kCounted = 5;     // the last seconds, told one by one
constexpr float kNamed = 3;     // seconds its name is shown
struct Turn {
    uint32_t level = 0;
    uint32_t number = 0;  // from 0; never back, though a guest's clock is put right by the host's
    bool named = false;
    int counted = 0;
} g_turn;

uint32_t TurnWeapon() { return g_turn.number % uint32_t(g_weapons.size()); }

void KeepTurn() {
    if (g_turn.level != game::LevelStarts()) g_turn = {game::LevelStarts()};
    const float played = G<float>(kPlayed);
    const uint32_t number = played > 0 && played < 1e6f ? uint32_t(played / g_each) : 0;
    if (number > g_turn.number) g_turn.number = number, g_turn.named = false, g_turn.counted = 0;
}

// those of Gun Game's that are aimed and fired: no fists, knife or grenades, nor the missile one steers, which would lose
// its launcher on the way. Drawn again with the same seed they come out the same, on every copy.
std::vector<uint32_t> Shuffled(std::vector<uint32_t> weapons) {
    constexpr uint32_t kNot[] = {kUnarmed, game::kKnife, 0x34, 0x2C};
    std::erase_if(weapons, [&](uint32_t w) { return std::ranges::find(kNot, w) != std::end(kNot); });
    std::mt19937 random{game::RandomWeaponsSeed()};
    for (size_t i = weapons.size(); i > 1; i--) std::swap(weapons[i - 1], weapons[random() % i]);
    return weapons;
}

uint32_t ToHold(uint32_t slot) {
    if (game::Sharpshooter()) return TurnWeapon();
    uint32_t step = StepOf(slot);
    return step - KeepsLast(slot, step);
}

struct Pack {  // what a character carries
    uint32_t weapons;  // 12 bytes each: the rounds in it, a word, then whether he has it
    uint32_t rounds;   // a word for each kind
    bool Has(uint32_t weapon) const { return G<uint8_t>(weapons + weapon * 12 + 2) != 0; }
    void Take(uint32_t weapon) const {
        for (uint32_t w : {weapon, BaseOf(weapon)}) {
            G<uint16_t>(weapons + w * 12) = 0;
            G<uint8_t>(weapons + w * 12 + 2) = 0;
        }
    }
    void Fill(uint32_t weapon) const {
        // every mode's rounds: the AIMS-20's grenades are a kind of their own
        for (uint32_t mode = BaseOf(weapon); mode < kLastRecord && BaseOf(mode) == BaseOf(weapon); mode++) {
            uint32_t kind = G<uint8_t>(Record(mode) + kRecordAmmo);
            G<uint16_t>(rounds + kind * 2) = G<uint16_t>(kMostAmmo + kind * kAmmoSize);
        }
        uint32_t kind = G<uint8_t>(Record(weapon) + kRecordAmmo);
        uint16_t most = G<uint16_t>(kMostAmmo + kind * kAmmoSize);
        G<uint16_t>(rounds + kind * 2) = most;
        if (!most && weapon != kUnarmed && weapon != game::kKnife)  // the Samurai has what is in it and no more
            G<uint16_t>(weapons + BaseOf(weapon) * 12) = G<uint16_t>(Record(weapon) + kRecordClip);
    }
};
Pack PackOf(uint32_t who, bool player) {
    uint32_t own = R32(who + kOwn);
    if (player) return {own + 0x15C, own + 0x114};
    uint32_t brain = R32(own + kBrain);
    return {brain + 0x138, brain + 0x68C};
}

bool Holds(uint32_t who, uint32_t weapon) {
    uint32_t hand = who ? R32(who + kHandWeapon) : 0;
    return hand && G<int8_t>(hand + kInHand) > 0 && BaseOf(G<uint8_t>(hand + kInHand)) == BaseOf(weapon);
}

// what a person chose, though it may not be out yet; 0 for nothing
uint32_t Chosen(uint32_t who) {
    const uint32_t hand = who ? R32(who + kHandWeapon) : 0;
    if (!hand) return 0;
    const int8_t wanted = G<int8_t>(hand + kWanted), held = G<int8_t>(hand + kInHand);
    return uint32_t(std::max<int>(wanted > 0 ? wanted : held, 0));
}

// A person who took out the grapple keeps it till they put it away, and in Sharpshooter their fists or knife too: the
// weapon to hold is only given, whatever they pick up meanwhile and though it changes. Gun Game's steps draw it.
bool Keeps(uint32_t who) {
    if (game::GrappleOut(who)) return true;
    const uint32_t chosen = Chosen(who);
    return game::Sharpshooter() && (chosen == kUnarmed || chosen == game::kKnife);
}

bool Alive(X86Context& ctx, uint32_t who) {
    constexpr uint32_t kIsDown = 0x1A190;  // (a computer player)
    uint8_t type = G<uint8_t>(who + kType);
    if (type == kPlayer) return G<uint16_t>(who + kState) == kUp;
    return type == kComputer && R32(R32(who + kOwn) + kBrain) && !(kernel::CallGuest(ctx, kIsDown, {who}) & 0xFF);
}

void Arm(X86Context& ctx, uint32_t who, uint32_t weapon) {
    constexpr uint32_t kGive = 0xBA5E0, kGiveComputer = 0x1E6F0;  // (its own, weapon, rounds)
    constexpr uint32_t kTakeOut = 0x1E470;                        // (its own, weapon, 0, 0)
    constexpr uint32_t kDraw = 0x1F320;                           // (its own, weapon): that one, at once
    constexpr uint32_t kRounds = 999;
    bool player = G<uint8_t>(who + kType) == kPlayer;
    uint32_t own = R32(who + kOwn);
    Pack pack = PackOf(who, player);
    bool had = pack.Has(BaseOf(weapon));
    if (!had && weapon == game::kKnife) game::GiveKnife(ctx, who);
    else if (!had) kernel::CallGuest(ctx, player ? kGive : kGiveComputer, {own, weapon, kRounds});
    if (!pack.Has(BaseOf(weapon))) return;  // better an old one than none
    bool others = false;
    for (uint32_t other : g_weapons) {
        if (other == kUnarmed || BaseOf(other) == BaseOf(weapon) || !pack.Has(BaseOf(other))) continue;
        pack.Take(other);
        others = true;
    }
    pack.Fill(weapon);
    const bool keeps = player && Keeps(who);
    if (keeps) G<uint16_t>(own + kLastWeapon) = uint16_t(weapon);  // to go back to
    if (had && !others) {
        // a person in the middle of a reload may miss it too, as Sharpshooter changes it whatever they do; a computer player in the middle of a burst does not change its weapon when told to: again until it has
        using Clock = std::chrono::steady_clock;
        constexpr std::chrono::milliseconds kWait{700};  // longer than the change takes
        static std::map<uint32_t, Clock::time_point> told;
        const auto now = Clock::now();
        auto& last = told[who];
        if ((player && !game::Sharpshooter()) || Holds(who, weapon) || keeps) last = now;
        else if (now - last > kWait) {
            last = now;
            if (player) G<uint8_t>(R32(who + kHandWeapon) + kWanted) = uint8_t(weapon);
            else kernel::CallGuest(ctx, kDraw, {own, weapon});
        }
        return;
    }
    if (keeps) return;
    if (player) G<uint8_t>(R32(who + kHandWeapon) + kWanted) = uint8_t(weapon);
    else if (weapon == game::kKnife) kernel::CallGuest(ctx, kDraw, {own, weapon});  // its best may be one just taken
    else kernel::CallGuest(ctx, kTakeOut, {own, weapon, 0, 0});
}

// the starting weapon of the match's set is this character's own meanwhile
template <class F>
void Spawn(uint32_t who, bool player, F make) {
    uint32_t slot = 0;
    while (slot < match_slots::kAll && ObjectIn(slot) != who) slot++;
    bool arming = who && (game::GunGame() || game::Sharpshooter()) && R32(kMultiplayer) && !g_weapons.empty();
    if (arming) KeepTurn();
    // otherwise a loadout's first weapon (spawn_weapons.h), 0 for the set's starting weapon
    uint32_t weapon = arming ? g_weapons[slot < match_slots::kAll ? ToHold(slot) : 0] : 0;
    if (!weapon && who) weapon = game::RoundModeSpawnWeapon(slot);
    if (!weapon && who) weapon = game::SpawnFirstWeapon(slot);
    if (!weapon) return make();
    uint32_t set = R32(kWeaponSet);
    uint16_t first = G<uint16_t>(kRandomWeapons);
    W32(kWeaponSet, kRandomSet);
    G<uint16_t>(kRandomWeapons) = uint16_t(weapon);
    make();
    W32(kWeaponSet, set);
    G<uint16_t>(kRandomWeapons) = first;
    const Pack pack = PackOf(who, player);  // a person about to come back has the type of the dead still
    pack.Fill(weapon);
    if (game::OneInTheChamber() && R32(kMultiplayer))  // the round in it and no more
        G<uint16_t>(pack.rounds + G<uint8_t>(Record(weapon) + kRecordAmmo) * 2) = 0;
}

// ---- the menus ----

// ours after Arena and Team Arena: Gun Game, Infection, One in the Chamber (round_modes.cpp), Sharpshooter, Bomb Defusal
constexpr uint32_t kOurCount = 5;
constexpr uint32_t kModeRows = 0x17C7A8, kRowSize = 24, kGameModes = 13, kModes = kGameModes + kOurCount;
constexpr uint32_t kArenaRow = 1, kTeamArenaRow = 2, kOurRow = 3, kInfectionRow = 4, kChamberRow = 5, kSharpshooterRow = 6, kBombRow = 7;
constexpr uint32_t kTeamArena = 0x20000002;
constexpr uint32_t kRowName = 4, kRowAbout = 8, kRowMode = 12, kRowUnlocked = 16;
constexpr uint32_t kFirstText = 0x1000A00;  // past the game's texts and our others: its name, then what it is
constexpr const char* kTexts[] = {"Gun Game", "Every kill gets you the next weapon. Win with the Golden Gun.",
                                   "Sharpshooter", "Everyone has the same weapon. It keeps changing to another."};
constexpr uint32_t kSharpshooterText = kFirstText + 2;
constexpr const char* kRetroAbout = "Every kill gets you the next weapon. Win with the knife.";
constexpr uint32_t kTell = 0x72630, kGetRow = 0x40, kSetRange = 0x27;  // (list, message, a, b)
constexpr uint32_t kRowPicked = 0x4B, kListMade = 0x51;

uint32_t Text(std::string_view english) {
    static std::map<std::string, uint32_t, std::less<>> texts;
    if (auto found = texts.find(english); found != texts.end()) return found->second;
    std::string text = game::GameText(english);
    uint32_t at = mem::AllocSystem(uint32_t(text.size()) + 1);
    std::memcpy(&G<char>(at), text.c_str(), text.size() + 1);
    return texts[std::string(english)] = at;
}

// the game's rows as they are now, ours among them
uint32_t Rows() {
    static const uint32_t at = mem::AllocSystem(kModes * kRowSize);
    uint32_t ours = at + kOurRow * kRowSize;
    std::memcpy(&G<uint8_t>(at), &G<uint8_t>(kModeRows), kOurRow * kRowSize);
    std::memcpy(&G<uint8_t>(ours + kOurCount * kRowSize), &G<uint8_t>(kModeRows + kOurRow * kRowSize),
                (kGameModes - kOurRow) * kRowSize);
    auto row = [&](uint32_t place, uint32_t like, uint32_t picture, uint32_t name, uint32_t about, bool open) {
        uint32_t r = at + place * kRowSize;
        std::memcpy(&G<uint8_t>(r), &G<uint8_t>(kModeRows + like * kRowSize), kRowSize);
        W32(r, picture);
        W32(r + kRowName, name);
        W32(r + kRowAbout, about);
        G<uint8_t>(r + kRowUnlocked) = open;
    };
    using game::RoundMode;
    row(kOurRow, kArenaRow, game::kGunGamePicture, kFirstText, kFirstText + 1, true);
    // the rounds are not counted across the network yet
    row(kInfectionRow, kTeamArenaRow, game::kInfectionPicture, game::RoundModeNameText(RoundMode::Infection),
        game::RoundModeAboutText(RoundMode::Infection), true);
    row(kChamberRow, kArenaRow, game::kChamberPicture, game::RoundModeNameText(RoundMode::Chamber),
        game::RoundModeAboutText(RoundMode::Chamber), true);
    row(kSharpshooterRow, kArenaRow, game::kSharpshooterPicture, kSharpshooterText, kSharpshooterText + 1, true);
    row(kBombRow, kTeamArenaRow, game::kBombPicture, game::RoundModeNameText(RoundMode::Bomb), game::RoundModeAboutText(RoundMode::Bomb), true);
    return at;
}

// the row of the mode chosen among ours, 0 for none
uint32_t OurChosenRow() {
    if (game::GunGame()) return kOurRow;
    if (game::Infection()) return kInfectionRow;
    if (game::OneInTheChamber()) return kChamberRow;
    if (game::Sharpshooter()) return kSharpshooterRow;
    if (game::BombDefusal()) return kBombRow;
    return 0;
}

}  // namespace

bool game::GrappleOut(uint32_t who) {
    const uint32_t chosen = Chosen(who);
    return chosen && BaseOf(chosen) == kGrapple;
}

bool game::GunGame() { return g_on && R32(kMode) == kArena; }
void game::SetGunGame(bool on) { g_on = on; }
bool game::Sharpshooter() { return g_sharpshooter && R32(kMode) == kArena; }
void game::SetSharpshooter(bool on) { g_sharpshooter = on; }
uint32_t game::SharpshooterTurn() { return g_turn_chosen; }
void game::SetSharpshooterTurn(uint32_t seconds) { g_turn_chosen = std::clamp(seconds / 10 * 10, kLeastTurn, kMostTurn); }
bool game::GunGameRetroOffered() { return RetroGunsOffered(); }
game::GunGameSet game::GunGameGuns() { return GunGameRetroOffered() ? g_set : GunGameSet::Nightfire; }
void game::SetGunGameGuns(GunGameSet set) { g_set = set; }

void game::ArmGunGame() {
    g_each = float(SharpshooterTurn());
    g_picked = Sharpshooter() ? Shuffled(Order()) : Order();
    g_weapons = g_picked;
    LendPcGuns(g_weapons);
    g_lost = {};
}

namespace {

// the weapon's name as it changes, and the seconds before the next
void TellTurn(X86Context& ctx) {
    game::MatchBannerFrame();
    if (!g_turn.named) {
        g_turn.named = true;
        const X86Context before = ctx;
        const uint32_t name = game::MatchWeaponName(ctx, g_picked[TurnWeapon()]);
        ctx = before;
        if (name) game::ShowMatchBanner(&G<char>(name), kNamed);
    }
    const int left = int(std::ceil(float(g_turn.number + 1) * g_each - G<float>(kPlayed)));
    if (left < 1 || left > kCounted || left == g_turn.counted) return;
    g_turn.counted = left;
    char line[64];
    std::snprintf(line, sizeof line, game::GameText("Next weapon in %d").c_str(), left);
    game::ShowMatchBanner(line, 1.2f);
}

}  // namespace

void game::GunGameFrame(X86Context& ctx) {
    if (!Arming()) return;
    if (R32(kMatchStep)) {
        if (Sharpshooter()) HideMatchBanner();
        return;
    }
    if (Sharpshooter()) {
        if (g_turn.level != LevelStarts()) HideMatchBanner();
        KeepTurn();
        TellTurn(ctx);
    }
    const X86Context before = ctx;
    for (uint32_t slot = 0; slot < match_slots::kAll; slot++) {
        uint32_t who = ObjectIn(slot);
        if (who && R32(who + kOwn) && R32(who + kHandWeapon) && !LanPuppet(who) && Alive(ctx, who))
            Arm(ctx, who, g_weapons[ToHold(slot)]);
    }
    ctx = before;
}

game::GunGameCount::GunGameCount() : on_(InMatch()) {
    for (uint32_t s = 0; on_ && s < match_slots::kAll; s++) before_[s] = G<float>(ScoreAt(s));
}

game::GunGameCount::~GunGameCount() {
    for (uint32_t s = 0; on_ && s < match_slots::kAll; s++) {
        float& points = G<float>(ScoreAt(s));
        float was = before_[s], change = std::clamp(points - was, -1.0f, 1.0f);
        if (lan::Guest() && LanMatchOn()) change = 0;
        bool last = was + change >= float(g_weapons.size());
        points = last && !Holds(ObjectIn(s), g_weapons.back()) ? was : std::max(was + change, 0.0f);
        if (change < 0) g_lost[s] = was - points;
    }
}

float game::GunGameLost(int slot) { return g_lost[size_t(slot)]; }

game::GunGameLimit::GunGameLimit() : on_(GunGame()) {
    if (!on_) return;
    chosen_ = R32(kScoreLimit);
    W32(kScoreLimit, Steps());
}

game::GunGameLimit::~GunGameLimit() {
    if (on_) W32(kScoreLimit, chosen_);
}

std::string game::GunGameWeapon(X86Context& ctx, uint32_t slot) {
    if (g_weapons.empty()) return {};
    uint32_t weapon = g_picked[ToHold(slot)], name = weapon == kUnarmed ? Text("Melee") : MatchWeaponName(ctx, weapon);
    return name ? ui::Utf8({&G<char>(name), strnlen(&G<char>(name), 64)}) : std::string();
}

static game::XrayPicture Dial(std::span<const uint32_t> colours, uint32_t side) {
    game::paint::Image image{side, side, {colours.begin(), colours.end()}};
    for (uint32_t& colour : image.px) colour |= 0xFF000000;
    std::vector<uint32_t> texels = game::Texels(std::move(image));
    auto* from = reinterpret_cast<const uint8_t*>(texels.data());
    return {side, side, {from, from + texels.size() * 4}, true};
}
game::XrayPicture game::GunGamePicture() { return Dial(gun_game_picture::kColours, gun_game_picture::kSide); }
// with two of the games' guns over it where tools/mode_icon/make_sharpshooter.py has made that from the player's own files
game::XrayPicture game::SharpshooterPicture() {
    if (XrayPicture own = ReadXrayPicture(kSharpshooterPictureName); !own.dxt.empty()) return own;
    return Dial(sharpshooter_picture::kColours, sharpshooter_picture::kSide);
}

uint32_t game::GunGameHostPicture() { return R32(kModeRows + kArenaRow * kRowSize); }

uint32_t game::GunGameText(uint32_t id) {
    if (id == kFirstText + 1 && GunGameGuns() == GunGameSet::RetroWars) return Text(kRetroAbout);
    return id - kFirstText < std::size(kTexts) ? Text(kTexts[id - kFirstText]) : 0;
}

uint32_t game::GunGameRow(uint32_t rows, uint32_t mode) {
    uint32_t ours = OurChosenRow();
    if (rows != kModeRows || !ours || mode != (ours == kInfectionRow || ours == kBombRow ? kTeamArena : kArena)) return 0;
    return Rows() + ours * kRowSize;
}

bool game::TellGunGamePoints(X86Context& ctx) {
    constexpr uint32_t kPoints = 0x100000F6, kAddRow = 0x10, kClearRows = 0x17, kSelect = 0x1E, kSelected = 0x35;
    static bool cleared = false;
    if (R32(ctx.esp + 8) != kPoints || !GunGame()) return false;
    uint32_t message = R32(ctx.esp + 12);
    if (message == kClearRows) cleared = true;
    if (message == kAddRow) {
        if (!std::exchange(cleared, false)) {
            kernel::Return(ctx, 0, 0);
            return true;
        }
        W32(ctx.esp + 16, Text(std::to_string(Steps())));
        W32(ctx.esp + 20, Steps());
    }
    if (message == kSelect) W32(ctx.esp + 16, Steps());
    if (message == kSelected) kernel::Return(ctx, R32(kScoreLimit), 0);  // the other modes keep theirs
    return message == kSelected;
}

// a player is given what he starts with, cdecl (object)
X86_EXTERN_FUNC(__imp__sub_0009D5B0);
X86_FUNC(sub_0009D5B0) {
    Spawn(R32(ctx.esp + 4), true, [&] { __imp__sub_0009D5B0(ctx, base); });
}

// and a computer player, cdecl (its data)
X86_EXTERN_FUNC(__imp__sub_0001EF90);
X86_FUNC(sub_0001EF90) {
    constexpr uint32_t kOwner = 0x0C;
    uint32_t data = R32(ctx.esp + 4);
    Spawn(data ? R32(data + kOwner) : 0, false, [&] { __imp__sub_0001EF90(ctx, base); });
}

// In the missions a dead one's weapon went after two minutes. It stays; only past so many the oldest goes, for the room
// that the game has for objects. (Matches keep their half minute.)
static std::unordered_map<uint32_t, uint32_t> g_left_weapons;  // the pickup, and the frame it is from
static save::Keep g_left_keep{g_left_weapons};

static void LeaveWeapon(uint32_t pickup) {
    constexpr uint32_t kObjects = 0x1DF34C, kNext = 0x14, kKind = 0xDB, kBorn = 0xC8, kData = 0xBC, kLife = 0x26;  // u16, frames; 0 stays
    constexpr uint8_t kPickup = 0x2F;
    constexpr size_t kMostLeft = 60;
    if (!pickup || R32(kMultiplayer)) return;
    auto life = [](uint32_t object) -> uint16_t& { return G<uint16_t>(R32(object + kData) + kLife); };
    std::unordered_map<uint32_t, uint32_t> still;
    for (uint32_t object = R32(kObjects); object; object = R32(object + kNext)) {
        const auto left = g_left_weapons.find(object);
        if (left == g_left_weapons.end() || object == pickup || G<uint8_t>(object + kKind) != kPickup || R32(object + kBorn) != left->second) continue;
        if (R32(object + kData) && !life(object)) still.insert(*left);
    }
    if (still.size() >= kMostLeft) {
        const auto oldest = std::ranges::min_element(still, {}, [](const auto& left) { return left.second; });
        life(oldest->first) = 1;
        still.erase(oldest);
    }
    if (R32(pickup + kData)) life(pickup) = 0, still[pickup] = R32(pickup + kBorn);
    g_left_weapons = std::move(still);
}

// a weapon is dropped by the dead, cdecl (matrix, weapon, rounds, 0): the pickup, 0 for none
X86_EXTERN_FUNC(__imp__sub_000A7F10);
X86_FUNC(sub_000A7F10) {
    if (Arming() || (game::RoundModeOn() && R32(kMultiplayer))) return kernel::Return(ctx, 0, 0);
    __imp__sub_000A7F10(ctx, base);
    LeaveWeapon(ctx.eax);
}

// what the results go by, cdecl (slot): in Arena the kills
X86_EXTERN_FUNC(__imp__sub_0007FFA0);
X86_FUNC(sub_0007FFA0) {
    uint32_t slot = G<uint8_t>(ctx.esp + 4);
    if (game::GunGame() && slot < match_slots::kAll) return kernel::Return(ctx, uint32_t(std::lround(G<float>(ScoreAt(slot)))), 0);
    __imp__sub_0007FFA0(ctx, base);
}

// what a player's display tells of him, cdecl (slot): his kills and, under them, his deaths, mostly a
// line down to be beside their signs; here how far he has come in the place of the kills
X86_EXTERN_FUNC(__imp__sub_0009D8D0);
X86_FUNC(sub_0009D8D0) {
    constexpr size_t kRoom = 16;
    uint32_t slot = G<uint16_t>(ctx.esp + 4);
    __imp__sub_0009D8D0(ctx, base);
    if (!InMatch() || slot >= match_slots::kAll || !ctx.eax) return;
    const char* down = G<char>(ctx.eax) == '\n' ? "\n" : "";
    std::snprintf(&G<char>(ctx.eax), kRoom, "%s%d/%u\n%u", down, int(G<float>(ScoreAt(slot))), Steps(),
                  R32(ScoreAt(slot) - 0x18 + 8));
}

// the match menu is opened, cdecl (player, page, id, message, a, b), and its list put on the mode's row (0x759D0,
// pc_maps.cpp)
bool game::PlaceModeList(X86Context& ctx, uint8_t* base, void (*place)(X86Context&, uint8_t*)) {
    if (R32(ctx.esp + 8) != kModeRows) return false;
    uint32_t rows = Rows();
    constexpr uint32_t kNone = ~0u;  // Arena's and Team Arena's come first, so ours have their own for the search
    for (uint32_t i = 0; i < kOurCount; i++) W32(rows + (kOurRow + i) * kRowSize + kRowMode, kNone - i);
    W32(ctx.esp + 8, rows);
    W32(ctx.esp + 12, kModes);
    if (uint32_t ours = OurChosenRow()) W32(ctx.esp + 16, kNone - (ours - kOurRow));
    place(ctx, base);
    return true;
}

// its messages, cdecl (player, list, ..., message): it reads the rows by number, so ours lie over the game's meanwhile,
// the last where another table starts
void game::ModeList(X86Context& ctx, uint8_t* base, void (*tell)(X86Context&, uint8_t*)) {
    uint32_t list = R32(ctx.esp + 8), message = R32(ctx.esp + 16);
    const X86Context before = ctx;
    if (message == kRowPicked) {
        uint32_t row = kernel::CallGuest(ctx, kTell, {list, kGetRow, 0, 0}) & 0xFF;
        g_on = row == kOurRow;
        const bool sharpshooter_before = g_sharpshooter;
        g_sharpshooter = row == kSharpshooterRow;
        const bool infection_before = RoundModeChosen() == RoundMode::Infection;
        const bool bomb_before = RoundModeChosen() == RoundMode::Bomb;
        SetRoundMode(row == kInfectionRow ? RoundMode::Infection : row == kChamberRow ? RoundMode::Chamber : row == kBombRow ? RoundMode::Bomb : RoundMode::None);
        // Bomb Defusal has limits of its own, which the other modes' wait for: 12 rounds, which the points are there, of 2
        // minutes, until the host chooses others
        constexpr uint32_t kRoundLimit = 0x260034, kMinuteLimit = 0x260038, kNone = ~0u, kMostMinutes = 60;
        static uint32_t bomb_rounds = kBombRounds, bomb_minutes = kBombMinutes, other_points = 10, other_minutes = 10;
        if (row != kBombRow && bomb_before) {
            const uint32_t minutes = R32(kMinuteLimit);
            bomb_rounds = R32(kRoundLimit);
            bomb_minutes = minutes == kNone || minutes <= kMostMinutes ? minutes : kBombMinutes;
            W32(kRoundLimit, other_points);
            W32(kMinuteLimit, other_minutes);
        }
        // Infection's rounds are 5 minutes unless the host chooses: the menus keep the time limit in minutes, the game's
        // own 10 at first
        constexpr uint32_t kTimeLimit = 0x260038, kGameDefault = 10, kInfectionMinutes = 5;
        if (row == kInfectionRow && !infection_before && R32(kTimeLimit) == kGameDefault) W32(kTimeLimit, kInfectionMinutes);
        if (row != kInfectionRow && infection_before && R32(kTimeLimit) == kInfectionMinutes) W32(kTimeLimit, kGameDefault);
        // and Sharpshooter is to 20 points, where the game's own is 10 as well
        constexpr uint32_t kPointLimit = 0x260034, kSharpshooterPoints = 20;
        if (g_sharpshooter && !sharpshooter_before && R32(kPointLimit) == kGameDefault) W32(kPointLimit, kSharpshooterPoints);
        if (!g_sharpshooter && sharpshooter_before && R32(kPointLimit) == kSharpshooterPoints) W32(kPointLimit, kGameDefault);
        if (row == kBombRow && !bomb_before) {
            other_points = R32(kRoundLimit), other_minutes = R32(kMinuteLimit);
            W32(kRoundLimit, bomb_rounds);
            W32(kMinuteLimit, bomb_minutes);
        }
        ctx = before;
    }
    uint32_t rows = Rows();
    uint8_t saved[kModes * kRowSize];
    std::memcpy(saved, &G<uint8_t>(kModeRows), sizeof saved);
    std::memcpy(&G<uint8_t>(kModeRows), &G<uint8_t>(rows), sizeof saved);
    tell(ctx, base);
    std::memcpy(&G<uint8_t>(kModeRows), saved, sizeof saved);
    if (message != kListMade) return;
    const X86Context after = ctx;
    kernel::CallGuest(ctx, kTell, {list, kSetRange, 0, kModes - 1});
    ctx = after;
}
