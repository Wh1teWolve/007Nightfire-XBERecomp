// Infection, One in the Chamber and Bomb Defusal: see round_modes.h. Each frame of a match (keyboard.cpp) counts its deaths, arms
// whoever came into it and ends the round once its rule says so; three seconds later the next starts and everyone is put
// back at a spawn point: people and bots standing by 0x9F0B0, the dead bots who waited by 0x1B4F0 as the game makes
// them come back. The dead who wait are what Last Agent Standing makes of its losers: a bot's object becomes 0x11, a
// person's own frame is not let to put it back (mp_bodies.cpp's 0x9F0B0).
#include "game/round_modes.h"
#include "game/bomb_announce.h"
#include "game/bomb_shop.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <optional>
#include <random>
#include <string_view>
#include <utility>
#include <vector>

#include "common/guest_call.h"
#include "common/lan.h"
#include "common/match_slots.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/blood.h"
#include "game/bomb_picture.h"
#include "game/chamber_picture.h"
#include "game/drawn_texture.h"
#include "game/gun_game.h"
#include "game/infection_picture.h"
#include "game/knife.h"
#include "game/lan_match.h"
#include "game/level_start.h"
#include "game/loadouts.h"
#include "game/match_music.h"
#include "game/match_banner.h"
#include "game/pc_guns.h"
#include "game/scoreboard.h"
#include "game/scene_pass.h"
#include "game/stains.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;
using game::RoundMode;
namespace slots = match_slots;

constexpr uint32_t kMultiplayer = 0x260018, kMode = 0x26003C, kArena = 1, kTeamArena = 0x20000002;
constexpr uint32_t kTeamPlay = 0x260024, kFriendlyFire = 0x260030;
constexpr uint32_t kScoreLimit = 0x260034, kTimeLimit = 0x260038, kNoLimit = 0xFFFFFFFF;  // seconds
constexpr uint32_t kPlayed = 0x262928, kAllowed = 0x26292C;  // floats, seconds
constexpr uint32_t kReached = 0x1DF235, kTimeUp = 0x1DF236;  // bytes the rules set, and the step follows from
constexpr uint32_t kMatchStep = 0x262920, kPlaying = 0, kWon = 1, kTimeOver = 2;
constexpr uint32_t kTeamScores = 0x262918;  // floats
constexpr uint32_t kFrame = 0x1F65B4, kStepTime = 0x17C104;
constexpr uint32_t kLevel = 0x1F658C, kMenusLevel = 0x07000048;
constexpr uint32_t kHumans = 0x260044;

// a score's
constexpr uint32_t kKills = 0x04, kDeaths = 0x08, kScore = 0x18, kKiller = 0x28;

// characters
constexpr uint32_t kHandWeapon = 0xB8, kOwn = 0xBC, kDiedOn = 0xC8, kState = 0xD0, kType = 0xDB;
constexpr uint32_t kInHand = 0x52, kWanted = 0x53;
constexpr uint8_t kComputer = 2, kOut = 0x11, kPlayer = 3, kDeadPlayer = 0x12;
constexpr uint16_t kUp = 1;
constexpr uint32_t kBrain = 0x974, kHealth = 0x90;  // in a computer player's own

constexpr uint32_t kPutBack = 0x9F0B0;  // cdecl (object, slot): at a spawn point, standing; false if it may not be
constexpr uint32_t kBotBack = 0x1B4F0;  // cdecl (object, slot, 0): a dead bot made again
constexpr uint32_t kIsDown = 0x1A190;   // cdecl (a computer player)
constexpr uint32_t kGive = 0xBA5E0, kGiveComputer = 0x1E6F0;  // (its own, weapon, rounds)
constexpr uint32_t kTakeOut = 0x1E470;                        // a computer player's (its own, weapon, 0, 0): its best
constexpr uint32_t kDraw = 0x1F320;                           // a computer player's (its own, weapon): that one, at once

// weapons
constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C;
constexpr uint32_t kRecordBase = 0x02, kRecordAmmo = 0x90, kRecordClip = 0x92;
constexpr uint32_t kLastRecord = 0x60;
constexpr uint32_t kGrapple = 0x50;  // everyone keeps the match's: it is no weapon
constexpr uint32_t kUnarmed = 0x01, kP99 = 0x06, kSpas = 0x1C, kGoldenGun = 0x42;

constexpr uint32_t kInfected = 0, kSurvivors = 1;  // teams: Phoenix's red, MI6's blue
constexpr int kInfectionRounds = 2, kChamberRounds = 5;
constexpr float kRoundSeconds = 180;  // without a time chosen
constexpr float kBetween = 3;         // seconds from a round's end to the next
constexpr float kBombBetween = 5, kBombLate = 7.5f;
constexpr float kRoundPoints = 3;
constexpr float kLateOut = 2;  // seconds, more than the host is behind
constexpr float kSettle = 0.5f;  // seconds into a match before its first round
constexpr float kKnifeHealth = 2;  // Infection's knife team comes in with twice the health
constexpr uint32_t kPlayerHealth = 0x824;  // a player's own, float

// why a round ended, as the host tells it
enum Why : uint8_t { kNoWhy, kAllInfected, kHeldOut, kTimeUp_, kNobodyLeft, kLastStanding, kExploded, kDefused, kAttackersOut, kDefendersOut, kKept };

RoundMode g_chosen = RoundMode::None;

enum class Phase { Off, Playing, Over, Choosing };
struct State {
    Phase phase = Phase::Off;
    int round = 0;
    bool extra = false;  // Bomb Defusal: the sides were even after the last round, and one more decides
    float alone = 0;  // seconds before the first round with nobody to play against
    float left = 0;  // of the pause after a round, or before the first
    uint32_t level = 0;
    std::array<bool, slots::kAll> out{};             // waits for the next round
    std::array<float, slots::kAll> out_for{};        // a guest's: seconds it has been so here and not at the host
    std::array<bool, slots::kAll> first_knives{};    // the first round's knife team
    std::array<uint32_t, slots::kAll> armed{};       // the object armed for this life
    std::array<uint32_t, slots::kAll> deaths{};      // as last counted
    std::array<float, slots::kAll> health{};         // a bot's when it came in
    std::array<int, slots::kAll> bullets{};          // One in the Chamber: the Golden Gun's rounds each has earned and not fired
    std::array<float, slots::kAll> empty_for{};      // seconds its gun has been empty
    std::array<uint8_t, slots::kAll> in_hand{};      // the weapon in hand, as last seen
    uint8_t why = kNoWhy;
    int8_t why_slot = -1;
    bool points[2] = {};  // Bomb Defusal: the match points told of, by team
};
State g;
bool g_bringing_back = false;  // our own call of 0x1B4F0
std::array<bool, slots::kAll> g_setup_knives{};  // Infection's first knife team, chosen with the match's weapons
bool g_setup_picked = false;
std::array<bool, slots::kAll> g_held_out{};  // figures of another copy's players that were not made again when the game asked
game::RoundShare g_host;  // a guest's: what the host told last
bool g_host_heard = false;
std::array<uint32_t, slots::kAll> g_infected_at{};  // the frame a survivor turned, for what tells of the kill
// Infection plays with Friendly Fire off: the player's own setting, given back once the match is left
std::optional<uint32_t> g_friendly_fire;
bool g_friendly_fire_played = false;

uint32_t Record(uint32_t weapon) { return kRecords + weapon * kRecordSize; }
uint32_t BaseOf(uint32_t weapon) { return G<uint16_t>(Record(weapon) + kRecordBase); }
uint32_t ScoreOf(uint32_t slot) { return slots::kScores + slot * slots::kSize; }
uint32_t ObjectIn(uint32_t slot) { return R32(slots::kObjects + slot * slots::kSize); }
uint32_t& TeamOf(uint32_t slot) { return G<uint32_t>(slots::kTeams + slot * slots::kSize); }

bool InMatch() {
    return game::RoundModeOn() && R32(kMultiplayer) && R32(kLevel) != kMenusLevel;
}

// a LAN match's other copies follow the host's rounds
bool Guest() { return game::LanMatchOn() && !lan::Hosting(); }

// Bomb Defusal's are what the match goes to by points, but for the one more that decides an even match
int MostRounds() {
    const uint32_t chosen = R32(kScoreLimit);
    return chosen && chosen <= game::kMostRounds ? int(chosen) : int(game::kBombRounds);
}
int Rounds() {
    if (game::BombDefusal()) return MostRounds() + (Guest() ? int(g_host.round) > MostRounds() : g.extra);
    return game::Infection() ? kInfectionRounds : kChamberRounds;
}

float RoundSeconds() {
    if (game::BombDefusal() && game::BombPlanted()) return game::kBombFuse;
    if (game::BombDefusal() && (R32(kTimeLimit) == kNoLimit || !R32(kTimeLimit))) return float(game::kBombMinutes * 60);
    return R32(kTimeLimit) != kNoLimit && R32(kTimeLimit) ? float(R32(kTimeLimit)) : kRoundSeconds;
}

bool Person(uint32_t who) {
    uint8_t type = G<uint8_t>(who + kType);
    return type == kPlayer || type == kDeadPlayer;
}

bool Alive(X86Context& ctx, uint32_t who) {
    if (!who || !R32(who + kOwn)) return false;
    uint8_t type = G<uint8_t>(who + kType);
    if (type == kPlayer) return G<uint16_t>(who + kState) == kUp;
    if (type != kComputer || !R32(R32(who + kOwn) + kBrain)) return false;
    const X86Context before = ctx;
    bool down = kernel::CallGuest(ctx, kIsDown, {who}) & 0xFF;
    ctx = before;
    return !down;
}

std::vector<uint32_t> InTheMatch() {
    std::vector<uint32_t> all;
    for (uint32_t slot = 0; slot < slots::kAll; slot++)
        if (ObjectIn(slot) && !game::LanGone(int(slot))) all.push_back(slot);  // the figure of one who left stays
    return all;
}

struct Pack {  // what a character carries: 12 bytes a weapon (the rounds in it, a word, whether it is carried), then the
               // rounds of each kind, a word each
    uint32_t weapons = 0, rounds = 0;
    bool Has(uint32_t weapon) const { return G<uint8_t>(weapons + weapon * 12 + 2) != 0; }
    void Take(uint32_t weapon) const {
        G<uint16_t>(weapons + weapon * 12) = 0;
        G<uint8_t>(weapons + weapon * 12 + 2) = 0;
    }
    uint16_t& InGun(uint32_t weapon) const { return G<uint16_t>(weapons + BaseOf(weapon) * 12); }
    uint16_t& Spare(uint32_t weapon) const { return G<uint16_t>(rounds + G<uint8_t>(Record(weapon) + kRecordAmmo) * 2); }
};
Pack PackOf(uint32_t who) {
    uint32_t own = R32(who + kOwn);
    if (G<uint8_t>(who + kType) == kPlayer) return {own + 0x15C, own + 0x114};
    uint32_t brain = R32(own + kBrain);
    return brain ? Pack{brain + 0x138, brain + 0x68C} : Pack{};
}

// what each comes in with: the weapon in hand first, then the rounds in it and those to spare, in loads of it
struct Kit {
    uint32_t weapon;
    uint16_t in_gun, loads;
};
std::vector<Kit> KitOf(uint32_t slot) {
    const uint32_t knife = game::KnifeInPlay() ? game::kKnife : kUnarmed;  // the fists without its file
    if (game::Infection() && TeamOf(slot) == kInfected) return {{knife, 0, 0}};
    if (game::Infection()) return {{kSpas, 0xFFFF, 2}, {kP99, 0xFFFF, 2}, {knife, 0, 0}};
    return {{kGoldenGun, 1, 0}, {knife, 0, 0}};
}

void Arm(X86Context& ctx, uint32_t who, uint32_t slot) {
    const bool person = G<uint8_t>(who + kType) == kPlayer;
    const Pack pack = PackOf(who);
    if (!pack.weapons) return;
    const std::vector<Kit> kit = KitOf(slot);
    const X86Context before = ctx;
    for (uint32_t w = kUnarmed + 1; w < kLastRecord; w++) {
        bool keep = std::ranges::any_of(kit, [&](const Kit& k) { return BaseOf(k.weapon) == BaseOf(w); });
        if (!keep && BaseOf(w) != kGrapple && pack.Has(w)) pack.Take(w);
    }
    for (const Kit& k : kit) {
        if (k.weapon == game::kKnife || k.weapon == kUnarmed) {
            game::GiveKnife(ctx, who);
            continue;
        }
        if (!pack.Has(BaseOf(k.weapon))) kernel::CallGuest(ctx, person ? kGive : kGiveComputer, {R32(who + kOwn), k.weapon, 1});
        uint16_t clip = G<uint16_t>(Record(k.weapon) + kRecordClip);
        pack.InGun(k.weapon) = k.in_gun == 0xFFFF ? clip : k.in_gun;
        pack.Spare(k.weapon) = uint16_t(clip * k.loads);
    }
    if (game::Infection() && TeamOf(slot) == kInfected) {
        float& health = G<float>(R32(who + kOwn) + (person ? kPlayerHealth : kHealth));
        if (health > 0) health *= kKnifeHealth;
    }
    uint32_t first = kit.front().weapon;
    if (person) G<uint8_t>(R32(who + kHandWeapon) + kWanted) = uint8_t(first);
    else if (first == game::kKnife) kernel::CallGuest(ctx, kDraw, {R32(who + kOwn), first});  // its best may be one taken
    else kernel::CallGuest(ctx, kTakeOut, {R32(who + kOwn), first, 0, 0});
    ctx = before;
}

// an infected one carries the knife and the grapple and nothing else: what it picked up is taken, and the knife is in its
// hand unless the grapple is. True if it had to be.
bool KeepToKnife(X86Context& ctx, uint32_t who) {
    const Pack pack = PackOf(who);
    if (!pack.weapons) return false;
    const uint32_t knife = game::KnifeInPlay() ? game::kKnife : kUnarmed;
    bool changed = false;
    for (uint32_t w = kUnarmed + 1; w < kLastRecord; w++)
        if (w != knife && BaseOf(w) != kGrapple && pack.Has(w)) pack.Take(w), changed = true;
    const uint32_t hand = R32(who + kHandWeapon);
    const bool person = G<uint8_t>(who + kType) == kPlayer;
    if (person && game::GrappleOut(who)) return changed;
    if (!changed && (!hand || G<uint8_t>(hand + kInHand) == knife || (person && G<uint8_t>(hand + kWanted) == knife)))
        return false;
    const X86Context before = ctx;
    if (knife == game::kKnife) game::GiveKnife(ctx, who);
    if (person && hand) G<uint8_t>(hand + kWanted) = uint8_t(knife);
    else if (!person) kernel::CallGuest(ctx, kDraw, {R32(who + kOwn), knife});
    ctx = before;
    return true;
}

// a survivor bot holds a gun while it has rounds for it: one set up with the knife in hand keeps it there
void SurvivorDraws(X86Context& ctx, uint32_t who) {
    const uint32_t hand = R32(who + kHandWeapon);
    if (!hand || !game::KnifeInPlay() || G<uint8_t>(hand + kInHand) != game::kKnife) return;
    const Pack pack = PackOf(who);
    if (!pack.weapons || !pack.Has(kSpas) || pack.InGun(kSpas) + pack.Spare(kSpas) == 0) return;
    const X86Context before = ctx;
    kernel::CallGuest(ctx, kDraw, {R32(who + kOwn), kSpas});
    ctx = before;
}

// No fists in these modes: the knife is the one's hand, whatever took it out or gave the fists. True if it had to be.
bool NoFists(X86Context& ctx, uint32_t who) {
    if (!game::KnifeInPlay()) return false;
    const Pack pack = PackOf(who);
    if (!pack.weapons) return false;
    const uint32_t hand = R32(who + kHandWeapon);
    const bool person = G<uint8_t>(who + kType) == kPlayer;
    const bool held = hand && (G<uint8_t>(hand + kInHand) == kUnarmed || (person && G<uint8_t>(hand + kWanted) == kUnarmed));
    const bool carried = pack.Has(kUnarmed);
    if (!held && !carried) return false;
    if (carried) pack.Take(kUnarmed);
    const X86Context before = ctx;
    if (!pack.Has(game::kKnife)) game::GiveKnife(ctx, who);
    if (held && person) G<uint8_t>(hand + kWanted) = uint8_t(game::kKnife);
    else if (held) kernel::CallGuest(ctx, kDraw, {R32(who + kOwn), game::kKnife});
    ctx = before;
    return held;
}

// One in the Chamber: each has the Golden Gun's rounds it earned and no more, in the gun and to spare: one to begin with,
// one for each kill. One picked up from the dead, or any the game gives, is taken again; what was fired is gone. An
// empty gun is taken away until a kill gives it back, and the knife is drawn; not at once, as the shot that emptied it may
// yet kill and give a round back.
constexpr float kEmptyWait = 0.6f;  // seconds

void KeepBullets(X86Context& ctx, uint32_t who, uint32_t slot) {
    const Pack pack = PackOf(who);
    if (!pack.weapons) return;
    int& earned = g.bullets[slot];
    const bool has = pack.Has(kGoldenGun);
    const int total = has ? pack.InGun(kGoldenGun) + pack.Spare(kGoldenGun) : 0;
    if (total < earned) earned = total;  // fired
    if (total > earned) {
        LOGR("rounds: slot %u had %d Golden Gun rounds, earned %d", slot, total, earned);
        if (pack.InGun(kGoldenGun) > earned) pack.InGun(kGoldenGun) = uint16_t(earned);
        pack.Spare(kGoldenGun) = uint16_t(earned - pack.InGun(kGoldenGun));
    }
    if (earned > 0 || !has) {
        g.empty_for[slot] = 0;
        return;
    }
    if ((g.empty_for[slot] += G<float>(kStepTime)) < kEmptyWait) return;
    g.empty_for[slot] = 0;
    LOGR("rounds: slot %u has no Golden Gun rounds: the knife", slot);
    const uint32_t hand = R32(who + kHandWeapon);
    const bool person = G<uint8_t>(who + kType) == kPlayer;
    const uint32_t knife = game::KnifeInPlay() ? game::kKnife : kUnarmed;
    pack.Take(kGoldenGun);
    const X86Context before = ctx;
    if (person && hand && !game::GrappleOut(who)) G<uint8_t>(hand + kWanted) = uint8_t(knife);
    else if (!person) kernel::CallGuest(ctx, kDraw, {R32(who + kOwn), knife});
    ctx = before;
}

// the round a kill gives, to be loaded: one without its gun has it back; a bot draws it
void OneMore(X86Context& ctx, uint32_t who, uint32_t slot) {
    const Pack pack = PackOf(who);
    if (!pack.weapons) return;
    g.bullets[slot]++;
    g.empty_for[slot] = 0;
    const bool person = G<uint8_t>(who + kType) == kPlayer;
    const X86Context before = ctx;
    if (pack.Has(kGoldenGun)) {  // to spare, so that every shot is loaded by hand, and the gun in hand
        pack.Spare(kGoldenGun)++;
        const uint32_t hand = R32(who + kHandWeapon);
        if (person && hand && !game::GrappleOut(who)) G<uint8_t>(hand + kWanted) = uint8_t(kGoldenGun);
        else if (!person && (!hand || G<uint8_t>(hand + kInHand) != kGoldenGun))
            kernel::CallGuest(ctx, kDraw, {R32(who + kOwn), kGoldenGun});
        ctx = before;
        LOGR("rounds: slot %u earned a round, %d in all", slot, g.bullets[slot]);
        return;
    }
    kernel::CallGuest(ctx, person ? kGive : kGiveComputer, {R32(who + kOwn), kGoldenGun, 1});
    ctx = before;
    if (!pack.Has(kGoldenGun)) return;
    pack.InGun(kGoldenGun) = 0;
    pack.Spare(kGoldenGun) = uint16_t(g.bullets[slot]);
    const uint32_t hand = R32(who + kHandWeapon);
    if (person && hand && !game::GrappleOut(who)) G<uint8_t>(hand + kWanted) = uint8_t(kGoldenGun);
    else if (!person) kernel::CallGuest(ctx, kDraw, {R32(who + kOwn), kGoldenGun});
    ctx = before;
    LOGR("rounds: slot %u earned a round, %d in all, and the gun back", slot, g.bullets[slot]);
}

// ---- what is said ----

std::string Words(std::string_view english) { return game::GameText(english); }

std::string RoundLine() {
    char line[64];
    std::snprintf(line, sizeof line, Words("Round %d of %d").c_str(), g.round, Rounds());
    return line;
}

// ---- the rounds ----

// the first round's knife team: half of everyone, people and bots alike, an odd one either side by chance
void PickKnives(std::vector<uint32_t> all, uint32_t seed = std::random_device{}()) {
    std::mt19937 random{seed};
    std::shuffle(all.begin(), all.end(), random);
    size_t count = all.size() / 2 + (all.size() % 2 ? std::uniform_int_distribution<size_t>(0, 1)(random) : 0);
    for (size_t i = 0; i < all.size(); i++) TeamOf(all[i]) = i < count ? kInfected : kSurvivors;
}

int Count(uint32_t team) {
    int n = 0;
    for (uint32_t slot : InTheMatch()) n += TeamOf(slot) == team;
    return n;
}

// The game makes a dead bot again once, and does not ask after that. The figure of another copy's player that was held
// back then is made again here, once its player may be back: without it they were not seen again until the match's end.
void BringFiguresBack(X86Context& ctx) {
    const X86Context before = ctx;
    for (uint32_t slot : InTheMatch()) {
        if (!g_held_out[slot] || game::RoundModeHoldsBack(slot)) continue;
        g_held_out[slot] = false;
        const uint32_t who = ObjectIn(slot);
        if (!game::LanPuppet(who) || G<uint8_t>(who + kType) != kOut) continue;
        g_bringing_back = true;
        kernel::CallGuest(ctx, kBotBack, {who, slot, 0});
        g_bringing_back = false;
        ctx = before;
        LOGR("rounds: slot %u, of another PC, is made again", slot);
    }
}

// whoever is in the match stands at a spawn point again, with what the mode gives; the dead bots who waited are made again
void BringEveryoneBack(X86Context& ctx) {
    const X86Context before = ctx;
    for (uint32_t slot : InTheMatch()) {
        uint32_t who = ObjectIn(slot);
        uint8_t type = G<uint8_t>(who + kType);
        g.armed[slot] = 0;
        if (game::LanPuppet(who)) continue;  // its own copy brings it back
        if (type == kOut) {
            g_bringing_back = true;
            kernel::CallGuest(ctx, kBotBack, {who, slot, 0});
            g_bringing_back = false;
        } else if (Person(who) || Alive(ctx, who)) {  // a bot still falling comes back by itself
            kernel::CallGuest(ctx, kPutBack, {who, slot});
            if (type == kComputer && g.health[slot] > 0) G<float>(R32(who + kOwn) + kHealth) = g.health[slot];
        }
        ctx = before;
    }
}

void StartRound(X86Context& ctx, int round) {
    g.round = round;
    g.phase = Phase::Playing;
    game::FadeMatchMusic(false);
    g.out = {};
    g.armed = {};  // all armed again, for the teams may have changed
    g.why = kNoWhy;
    g.why_slot = -1;
    bool changed = false;  // everyone's team, and with it where they come in
    if (game::BombDefusal()) {
        g.phase = Phase::Choosing;
        g.left = game::kBombChoosing;
        game::HideMatchBanner();  // of how the last one ended, which would lie over the map's marks
        const bool swapped = game::BombSwapped();
        game::BombRound(ctx, round, Rounds(), Guest());
        if (swapped != game::BombSwapped()) std::swap(g.points[0], g.points[1]);
        changed = swapped != game::BombSwapped();
        game::BombShopRound(ctx, round);
        if (const int all = MostRounds(); all > 1 && round == all / 2 + 1) {
            game::ShowMatchBanner(Words("Half-time. The sides change"), kBetween);
            game::Announce(game::Said::HalfTime);
        }
    }
    if (game::Infection() && Guest()) {
        for (uint32_t slot : InTheMatch()) TeamOf(slot) = g_host.infected[slot] ? kInfected : kSurvivors;
    } else if (game::Infection()) {
        if (round > 1)  // the other way round
            for (uint32_t slot : InTheMatch()) TeamOf(slot) = g.first_knives[slot] ? kSurvivors : kInfected;
        else if (!g_setup_picked) PickKnives(InTheMatch());
        else  // as chosen when the match was set up, so that everyone came in on the right side
            for (uint32_t slot : InTheMatch()) TeamOf(slot) = g_setup_knives[slot] ? kInfected : kSurvivors;
        if (Count(kInfected) == 0 || Count(kSurvivors) == 0) PickKnives(InTheMatch());
        for (uint32_t slot : InTheMatch())
            LOGR("rounds: round %d slot %u starts %s", round, slot, TeamOf(slot) == kInfected ? "infected" : "survivor");
        if (round == 1)
            for (uint32_t slot : InTheMatch()) g.first_knives[slot] = TeamOf(slot) == kInfected;
    }
    G<float>(kPlayed) = 0;
    G<uint8_t>(kTimeUp) = 0;
    G<uint8_t>(kReached) = 0;
    game::ForgetFootprints();
    if (round > 1 || changed) {  // a clean map: last round's blood on the ground and on everyone goes
        game::ClearAllBlood();
        game::ForgetAllStains();
        BringEveryoneBack(ctx);
    }
    for (uint32_t slot : InTheMatch()) g.deaths[slot] = R32(ScoreOf(slot) + kDeaths);
    if (!game::BombDefusal()) game::ShowMatchBanner(RoundLine(), kBetween);
}

float g_clock_left = 0;  // of the round being played

// Bomb Defusal: everyone has chosen
void Begin(X86Context& ctx) {
    g.phase = Phase::Playing;
    G<float>(kPlayed) = 0;
    game::BombPlayed(ctx);
    // the first time one side needs this round alone
    const int near_ = MostRounds() / 2;
    const bool point[2] = {game::BombWins(0) == near_, game::BombWins(1) == near_};
    std::string line = RoundLine();
    if (g.round > 1 && point[0] && point[1]) {
        line = Words("The last round decides");
        game::Announce(game::Said::MatchPoint);
    } else if (g.round > 1 && (point[0] || point[1]) && !std::exchange(g.points[point[1]], true)) {
        char text[96];
        std::snprintf(text, sizeof text, Words("Match point: %s").c_str(), point[0] ? "Phoenix" : "MI6");
        line = text;
        game::Announce(game::Said::MatchPoint);
    }
    game::ShowMatchBanner(line, kBetween);
}

std::string NameOf(X86Context& ctx, uint32_t slot);

std::string WhyText(X86Context& ctx, uint8_t why, int8_t slot) {
    switch (why) {
        case kAllInfected: return Words("Everyone is infected");
        case kHeldOut: return Words("The survivors held out");
        case kTimeUp_: return Words("Time is up");
        case kExploded: return Words("The bomb went off. Phoenix wins the round");
        case kDefused: return Words("The bomb is defused. MI6 wins the round");
        case kAttackersOut: return Words("Phoenix is wiped out. MI6 wins the round");
        case kDefendersOut: return Words("MI6 is wiped out. Phoenix wins the round");
        case kKept: return Words("Time is up. MI6 wins the round");
        case kLastStanding:
            if (slot >= 0 && uint32_t(slot) < slots::kAll) return NameOf(ctx, uint32_t(slot)) + " " + Words("is the last one standing");
            [[fallthrough]];
        default: return Words("Nobody is left");
    }
}

// Bomb Defusal: a round's winners, their credits and what is said of it, on every copy
void BombRoundOver(uint8_t why) {
    const bool attackers = why == kExploded || why == kDefendersOut;
    const uint32_t team = game::BombAttacks(0) == attackers ? 0 : 1;
    game::BombWon(team, why == kDefendersOut);
    game::BombShopOver(attackers, why == kExploded || why == kDefused, why == kDefused || game::BombPlanted());
    game::Announce(why == kDefused ? (team == 0 ? game::Said::DefusedPhoenix : game::Said::DefusedMi6)
                                   : (team == 0 ? game::Said::PhoenixWins : game::Said::Mi6Wins));
    if (!Guest())  // at once: guests may hear of the end before the next frame, and go by these
        for (uint32_t t = 0; t < 2; t++) G<float>(kTeamScores + t * 4) = float(game::BombWins(t));
    LOGR("rounds: round %d is the %s', %d to %d", g.round, attackers ? "attackers" : "defenders", game::BombWins(0), game::BombWins(1));
}

// the sides are even after the last round
bool BombEven() {
    if (!game::BombDefusal()) return false;
    if (Guest()) return G<float>(kTeamScores) == G<float>(kTeamScores + 4);
    return game::BombWins(0) == game::BombWins(1);
}

void EndRound(X86Context& ctx, uint8_t why, int8_t slot = -1) {
    if (game::BombDefusal()) BombRoundOver(why);
    g.phase = Phase::Over;
    game::FadeMatchMusic(true);
    // longer where the bomb may still be planted for its credits
    const float for_ = !game::BombDefusal() ? kBetween : why == kDefendersOut && !game::BombPlanted() ? kBombLate : kBombBetween;
    g.left = for_;
    g.why = why;
    g.why_slot = slot;
    game::ShowMatchBanner(WhyText(ctx, why, slot), for_);
}

void Finish(X86Context& ctx) {
    g.phase = Phase::Off;
    game::FadeMatchMusic(false);
    game::HideMatchBanner();
    if (!game::BombDefusal()) G<float>(kTeamScores) = G<float>(kTeamScores + 4) = 0;  // the teams were never the same: no team wins
    W32(kMatchStep, kWon);
    game::ForgetBombMatch();
    LOGR("rounds: the match is over after %d rounds", g.round);
}

std::string NameOf(X86Context& ctx, uint32_t slot) {
    const X86Context before = ctx;
    std::string name = game::MatchName(ctx, slot);
    ctx = before;
    return name;
}

void Died(X86Context& ctx, uint32_t slot) {
    int16_t by = G<int16_t>(ScoreOf(slot) + kKiller);
    if (game::Infection()) {
        if (TeamOf(slot) == kSurvivors && g.phase == Phase::Playing) {
            TeamOf(slot) = kInfected;
            g_infected_at[slot] = G<uint32_t>(kFrame);
            LOGR("rounds: slot %u is infected (by %d)", slot, by);
        }
        return;
    }
    if (g.phase != Phase::Playing) {  // by the blast, or after: the gun falls all the same
        if (!game::BombDefusal() || g.phase != Phase::Over) return;
        // the last of a side, whose death a joined copy hears of after the host's word that the round is over
        if (Guest() && (g.why == kAttackersOut || g.why == kDefendersOut)) game::BombShopKilled(ctx, by < 0 ? slots::kAll : uint32_t(by), slot);
        else game::BombShopFell(ctx, slot);
        return;
    }
    if (game::BombDefusal()) game::BombShopKilled(ctx, by < 0 ? slots::kAll : uint32_t(by), slot);
    g.out[slot] = true;
    LOGR("rounds: slot %u is out (by %d)", slot, by);
    if (game::BombDefusal() || by < 0 || uint32_t(by) >= slots::kAll || uint32_t(by) == slot) return;
    uint32_t killer = ObjectIn(uint32_t(by));
    if (game::LanPuppet(killer) || !Alive(ctx, killer)) return;  // its own copy gives it the round
    OneMore(ctx, killer, uint32_t(by));
}

// Bomb Defusal's round is over: whose it is
void EndBombRound(X86Context& ctx, game::BombEnd end) {
    using game::BombEnd;
    if (end == BombEnd::None || g.phase != Phase::Playing) return;
    EndRound(ctx, end == BombEnd::Exploded ? kExploded : end == BombEnd::Defused ? kDefused : end == BombEnd::AttackersOut ? kAttackersOut
                  : end == BombEnd::DefendersOut ? kDefendersOut : kKept);
}

// the round's rule, once it is played
void Judge(X86Context& ctx) {
    std::vector<uint32_t> all = InTheMatch();
    if (all.size() < 2 || game::BombDefusal()) return;
    if (game::Infection()) {
        if (Count(kSurvivors) == 0) EndRound(ctx, kAllInfected);
        return;
    }
    std::vector<uint32_t> standing;
    for (uint32_t slot : all)
        if (!g.out[slot]) standing.push_back(slot);
    if (standing.size() > 1) return;
    if (standing.empty()) return EndRound(ctx, kNobodyLeft);
    G<float>(ScoreOf(standing[0]) + kScore) += kRoundPoints;
    EndRound(ctx, kLastStanding, int8_t(standing[0]));
}

void TimeIsUp(X86Context& ctx) {
    if (g.phase != Phase::Playing) return;
    if (game::BombDefusal()) return EndBombRound(ctx, game::BombTimeUp(ctx));
    if (game::Infection()) {
        for (uint32_t slot : InTheMatch())
            if (TeamOf(slot) == kSurvivors) G<float>(ScoreOf(slot) + kScore) += kRoundPoints;
        EndRound(ctx, kHeldOut);
        return;
    }
    EndRound(ctx, kTimeUp_);
}

// ---- the menus ----

constexpr uint32_t kFirstText = 0x1000A10;  // past Gun Game's
constexpr const char* kTexts[] = {
    "Infection",
    "Half start with knives. Whoever they kill joins them. Survive until the time is up.",
    "One in the Chamber",
    "One round in the Golden Gun and a knife. Every kill gives you another round. Die and you wait for the next round.",
    "Bomb Defusal",
    "Phoenix plants the bomb, MI6 stops it. Die and you wait for the next round.",
};

uint32_t Text(std::string_view english) {
    static std::map<std::string, uint32_t, std::less<>> texts;
    if (auto found = texts.find(english); found != texts.end()) return found->second;
    std::string text = game::GameText(english);
    uint32_t at = mem::AllocSystem(uint32_t(text.size()) + 1);
    std::memcpy(&G<char>(at), text.c_str(), text.size() + 1);
    return texts[std::string(english)] = at;
}

template <class P>
game::XrayPicture Picture() {
    game::paint::Image image{P::kSide, P::kSide, {std::begin(P::kColours), std::end(P::kColours)}};
    for (uint32_t& colour : image.px) colour |= 0xFF000000;
    std::vector<uint32_t> texels = game::Texels(std::move(image));
    auto* from = reinterpret_cast<const uint8_t*>(texels.data());
    return {P::kSide, P::kSide, {from, from + texels.size() * 4}, true};
}
struct InfectionPicture {
    static constexpr uint32_t kSide = infection_picture::kSide;
    static constexpr const auto& kColours = infection_picture::kColours;
};
struct ChamberPicture {
    static constexpr uint32_t kSide = chamber_picture::kSide;
    static constexpr const auto& kColours = chamber_picture::kColours;
};
struct BombPicture {
    static constexpr uint32_t kSide = bomb_picture::kSide;
    static constexpr const auto& kColours = bomb_picture::kColours;
};

}  // namespace

bool game::Infection() { return g_chosen == RoundMode::Infection && R32(kMode) == kTeamArena; }
bool game::OneInTheChamber() { return g_chosen == RoundMode::Chamber && R32(kMode) == kArena; }
bool game::BombDefusal() { return g_chosen == RoundMode::Bomb && R32(kMode) == kTeamArena; }
bool game::RoundModeOn() { return Infection() || OneInTheChamber() || BombDefusal(); }
void game::SetRoundMode(RoundMode mode) { g_chosen = mode; }
game::RoundMode game::RoundModeChosen() { return g_chosen; }

int game::TeamAtDeath(uint32_t slot) {
    constexpr uint32_t kFrames = 30;  // a moment after
    if (!Infection() || slot >= slots::kAll || !g_infected_at[slot]) return -1;
    return G<uint32_t>(kFrame) - g_infected_at[slot] <= kFrames ? int(kSurvivors) : -1;
}
RoundMode game::ChosenRoundMode() { return g_chosen; }
uint32_t game::RoundModeBase(RoundMode mode) { return mode == RoundMode::Infection || mode == RoundMode::Bomb ? kTeamArena : kArena; }

std::string game::RoundModeName() {
    if (Infection()) return GameText(kTexts[0]);
    if (OneInTheChamber()) return GameText(kTexts[2]);
    if (BombDefusal()) return GameText(kTexts[4]);
    return {};
}

void game::ArmRoundMode() {
    std::vector<uint32_t> weapons = Infection() ? std::vector<uint32_t>{kKnife, kSpas, kP99}
                                                : std::vector<uint32_t>{kGoldenGun, kKnife};
    if (!BombDefusal()) LendPcGuns(weapons);
    g = {};
    g_setup_picked = false;
    g_held_out = {};
    g_host = {};
    g_host_heard = false;
    g_infected_at = {};
    if (BombDefusal()) {
        ReadyBombMatch();
        PrepareLoadouts({});  // the mode's own
    }
    if (Infection()) {
        if (!g_friendly_fire) g_friendly_fire = R32(kFriendlyFire);  // a restart keeps the first one
        g_friendly_fire_played = false;
        W32(kFriendlyFire, 0);
    }
    if (Infection() && (LanMatchOn() || !lan::On())) {
        std::vector<uint32_t> coming;  // the people's places, then the bots'
        if (LanMatchOn()) {  // in the players' order, which every copy has: by the match's seed all pick the same ones
            uint32_t next = slots::kPeople;
            for (const lan::Player& p : lan::LastMatch().players)
                coming.push_back(p.peer == lan::Me() && p.local < slots::kPeople ? p.local : next++);
            std::erase_if(coming, [](uint32_t slot) { return slot >= slots::kAll; });
        } else {
        for (uint32_t i = 0; i < std::min(R32(kHumans), slots::kPeople); i++) coming.push_back(i);
        for (uint32_t i = 0; i < std::min(R32(slots::kComputerCount), slots::kComputers); i++) coming.push_back(slots::kPeople + i);
        }
        if (coming.size() >= 2) {
            if (LanMatchOn()) PickKnives(coming, LanSeed());
            else PickKnives(coming);
            for (uint32_t slot = 0; slot < slots::kAll; slot++) g_setup_knives[slot] = TeamOf(slot) == kInfected;
            g_setup_picked = true;
        }
    }
    LOGR("rounds: %s set up, knife %s", RoundModeName().c_str(), KnifeInPlay() ? "in play" : "missing");
}

void game::RoundModeFrame(X86Context& ctx) {
    if (!InMatch()) {
        if (g_friendly_fire && (g_friendly_fire_played || !RoundModeOn())) {
            W32(kFriendlyFire, *g_friendly_fire);
            LOGR("rounds: Friendly Fire set back to %u", *g_friendly_fire);
            g_friendly_fire.reset();
        }
        g.phase = Phase::Off;
        if (R32(kLevel) == kMenusLevel || !RoundModeOn()) ForgetBombMatch(), BombTeamsBack(), HushAnnouncer();
        // another mode may show its own in a match, and what one left half way showed goes
        if (RoundModeOn() || R32(kLevel) == kMenusLevel) HideMatchBanner();
        return;
    }
    if (g.level != LevelStarts()) {  // a match of its own, a restart too
        g = {};
        g.level = LevelStarts();
        HideMatchBanner();
        g_infected_at = {};
        if (!LanMatchOn()) g_host_heard = false;
    }
    g_friendly_fire_played = true;
    if (BombDefusal() && g.phase == Phase::Off && !g.round && R32(kMatchStep) != kWon && R32(kMatchStep) != kTimeOver) {
        constexpr float kAlone = 5;  // seconds until someone with nobody to play against may look around
        if (InTheMatch().size() < 2) g.alone += G<float>(kStepTime);
        if (g.alone < kAlone) BombWait(ctx);
        else BombWaitsNoMore();
    }
    if (R32(kMatchStep) != kPlaying) {
        game::HideMatchBanner();
        return;
    }
    MatchBannerFrame();
    const bool guest = Guest();
    if (guest) {  // the host's rounds
        if (LanWithoutHost()) return g.phase != Phase::Off ? Finish(ctx) : void();
        if (!g_host_heard || !g_host.round) return;
        if (g_host.round != g.round) StartRound(ctx, g_host.round);
        for (uint32_t slot : InTheMatch()) {
            if (Infection() && g_host.infected[slot] && TeamOf(slot) != kInfected) {
                TeamOf(slot) = kInfected;
                g_infected_at[slot] = G<uint32_t>(kFrame);  // the death may be counted after: it would not see the turn
            }
            if (g_host.out[slot]) g.out[slot] = true;
        }
        if (g.phase == Phase::Choosing && g_host.phase != uint8_t(Phase::Choosing) && g_host.phase != uint8_t(Phase::Off)) Begin(ctx);
        if (g_host.phase == uint8_t(Phase::Off) && (g_host.round >= Rounds() || BombDefusal()) && g.phase != Phase::Off) return Finish(ctx);
    } else if (g.phase == Phase::Off) {  // the first once everyone has come in
        if (g.round >= Rounds() || InTheMatch().size() < 2) return;
        if ((g.left += G<float>(kStepTime)) < kSettle) return;
        StartRound(ctx, 1);
    }
    BringFiguresBack(ctx);
    const X86Context before = ctx;
    if (!guest && g.phase == Phase::Choosing && (g.left -= G<float>(kStepTime)) <= 0) Begin(ctx);
    if (guest && (OneInTheChamber() || BombDefusal()))  // who is out is the host's to say: a death counted late here is of the last round
        for (uint32_t slot : InTheMatch())
            if (!g.out[slot] || g_host.out[slot]) g.out_for[slot] = 0;
            else if ((g.out_for[slot] += G<float>(kStepTime)) > kLateOut) g.out[slot] = false;
    for (uint32_t slot : InTheMatch()) {
        uint32_t deaths = R32(ScoreOf(slot) + kDeaths);
        if (deaths > g.deaths[slot]) Died(ctx, slot);
        g.deaths[slot] = deaths;
    }
    if (guest && g_host.phase == uint8_t(Phase::Over) && g.phase == Phase::Playing) EndRound(ctx, g_host.why, g_host.why_slot);  // after the kill that decided it is paid
    for (uint32_t slot : InTheMatch()) {
        uint32_t who = ObjectIn(slot);
        if (LanPuppet(who) || BombDefusal()) continue;  // the loadouts arm everyone there
        if (!Alive(ctx, who)) {
            g.armed[slot] = 0;  // armed again as it comes back: a bot does in the same object
            continue;
        }
        if (g.armed[slot] == who) {
            if (OneInTheChamber()) KeepBullets(ctx, who, slot);
            if (NoFists(ctx, who)) LOGR("rounds: slot %u had the fists in hand; the knife now", slot);
            if (const uint32_t hand = R32(who + kHandWeapon)) {  // each change of what is in hand, for the tests
                const uint8_t now = G<uint8_t>(hand + kInHand);
                if (now != g.in_hand[slot]) LOGR("rounds: slot %u holds %X (was %X)", slot, now, g.in_hand[slot]);
                g.in_hand[slot] = now;
            }
            if (Infection() && TeamOf(slot) == kInfected && KeepToKnife(ctx, who))
                LOGR("rounds: slot %u had a gun while infected; only the knife now", slot);
            else if (Infection() && G<uint8_t>(who + kType) == kComputer) SurvivorDraws(ctx, who);
            continue;
        }
        if (!R32(who + kHandWeapon) && G<uint8_t>(who + kType) == kPlayer) continue;
        if (G<uint8_t>(who + kType) == kComputer) g.health[slot] = G<float>(R32(who + kOwn) + kHealth);
        Arm(ctx, who, slot);
        g.armed[slot] = who;
        g.bullets[slot] = OneInTheChamber() ? 1 : 0;
        g.empty_for[slot] = 0;
    }
    ctx = before;
    if (Infection()) {  // the teams' points are how many are in each
        G<float>(kTeamScores + kInfected * 4) = float(Count(kInfected));
        G<float>(kTeamScores + kSurvivors * 4) = float(Count(kSurvivors));
    }
    if (BombDefusal()) {
        const bool planted = BombPlanted();  // before the host's word, which is how a joined copy learns of it
        if (guest) TakeBombShare(g_host.bomb);
        const int phase = g.phase == Phase::Choosing ? 0 : g.phase == Phase::Playing ? 1 : 2;
        const BombEnd end = BombFrame(ctx, phase, g.left, g.out);
        if (BombPlanted() && !planted && g.phase == Phase::Playing) {  // later, the round's winner has been named
            G<float>(kPlayed) = 0;  // the clock is the bomb's now
            ShowMatchBanner(Words("The bomb is planted"), kBetween);
            Announce(Said::Planted);
        }
        if (!guest) {
            EndBombRound(ctx, end);
            if (g.phase == Phase::Over) g.left = std::max(g.left, BombLasts());
            for (uint32_t team = 0; team < 2; team++) G<float>(kTeamScores + team * 4) = float(BombWins(team));
        }
    }
    if (guest) {
    } else if (g.phase == Phase::Playing) {
        Judge(ctx);
    } else if (g.phase == Phase::Over && (g.left -= G<float>(kStepTime)) <= 0) {
        if (g.round == Rounds() && !g.extra && BombEven()) {
            g.extra = true;
            LOGR("rounds: even after %d, one more decides", g.round);
        }
        // over as soon as the other side can no longer catch up
        const bool decided = BombDefusal() && (std::max)(BombWins(0), BombWins(1)) * 2 > MostRounds();
        if (decided || g.round >= Rounds()) Finish(ctx);
        else StartRound(ctx, g.round + 1);
    }
    ctx = before;
}

uint32_t game::RoundModeSpawnWeapon(uint32_t slot) {
    if (BombDefusal()) return 0;  // the loadouts'
    // as a match starts its characters are made before they are in it: everyone's in One in the Chamber is the same
    if (OneInTheChamber() && R32(kMultiplayer)) return kGoldenGun;
    if (Infection() && R32(kMultiplayer) && g.phase == Phase::Off && !g.round && g_setup_picked) {
        // a person's place is not theirs yet: they come in one after another
        for (uint32_t i = 0; slot >= slots::kAll && i < slots::kPeople; i++)
            if (!ObjectIn(i)) slot = i;
        if (slot >= slots::kAll) return 0;
        TeamOf(slot) = g_setup_knives[slot] ? kInfected : kSurvivors;
        return KitOf(slot).front().weapon;
    }
    if (!InMatch() || slot >= slots::kAll) return 0;
    return KitOf(slot).front().weapon;
}

bool game::RoundModeHoldsBack(uint32_t slot) {
    if (!InMatch() || slot >= slots::kAll || g.phase == Phase::Off) return false;
    return g.phase == Phase::Over || g.out[slot];
}

std::string game::RoundModeMark(uint32_t slot) {
    if (!InMatch() || slot >= slots::kAll || !ObjectIn(slot)) return {};
    if ((OneInTheChamber() || BombDefusal()) && g.out[slot]) return PanelText("OUT");
    return {};
}

bool game::RoundModeWaits(X86Context& ctx, uint32_t slot) {
    if (!InMatch() || slot >= slots::kAll || !g.out[slot]) return false;
    if (!(OneInTheChamber() && g.phase == Phase::Playing) && !(BombDefusal() && g.phase != Phase::Off)) return false;
    uint32_t who = ObjectIn(slot);
    return who && Person(who) && !Alive(ctx, who);
}

bool game::RoundModeWatchable(X86Context& ctx, uint32_t slot, uint32_t by) {
    if (!InMatch() || slot >= slots::kAll || g.out[slot]) return false;
    if (BombDefusal() && by < slots::kAll && TeamOf(slot) != TeamOf(by)) {  // the other side only once nobody is left of one's own
        for (uint32_t other : InTheMatch())
            if (TeamOf(other) == TeamOf(by) && !g.out[other]) return false;
    }
    return Alive(ctx, ObjectIn(slot));
}

game::RoundShare game::HostRoundShare() {
    RoundShare share{uint8_t(g.round), uint8_t(g.phase), g.why, g.why_slot, {}, g.out, {}};
    if (BombDefusal()) share.bomb = HostBombShare();
    if (Infection())
        for (uint32_t slot : InTheMatch()) share.infected[slot] = TeamOf(slot) == kInfected;
    return share;
}

void game::TakeRoundShare(const RoundShare& share) {
    g_host = share;
    g_host_heard = true;
}

std::string game::RoundModeTeamName(uint32_t team) {
    if (!Infection()) return {};
    return PanelText(team == kInfected ? "INFECTED" : "SURVIVORS");
}

uint32_t game::RoundModeText(uint32_t id) {
    constexpr uint32_t kPointsRow = 0x24C;  // of Game Rules
    if (id == kPointsRow && BombDefusal()) return Text("Rounds");
    return id - kFirstText < std::size(kTexts) ? Text(kTexts[id - kFirstText]) : 0;
}
uint32_t game::RoundModeNameText(RoundMode mode) { return kFirstText + (mode == RoundMode::Infection ? 0 : mode == RoundMode::Chamber ? 2 : 4); }
uint32_t game::RoundModeAboutText(RoundMode mode) { return RoundModeNameText(mode) + 1; }

bool game::RoundModePicture(const char* name, XrayPicture& picture) {
    std::string_view n = name;
    if (n == kInfectionPictureName) picture = ::Picture<InfectionPicture>();
    else if (n == kChamberPictureName) picture = ::Picture<ChamberPicture>();
    else if (n == kBombPictureName) picture = ::Picture<BombPicture>();
    else return false;
    return true;
}

// the match's rules each frame, cdecl (): its own limits held back, the time a round's; a round ends where the match
// would have
X86_EXTERN_FUNC(__imp__sub_0009CC50);
X86_FUNC(sub_0009CC50) {
    if (!InMatch() || g.phase == Phase::Off) {
        __imp__sub_0009CC50(ctx, base);
        const uint32_t step = R32(kMatchStep);
        if ((step == kWon || step == kTimeOver) && game::LanHoldsEnd()) {
            W32(kMatchStep, kPlaying);
            G<uint8_t>(kTimeUp) = 0;
        }
        return;
    }
    uint32_t points = R32(kScoreLimit), time = R32(kTimeLimit);
    W32(kScoreLimit, kNoLimit);
    W32(kTimeLimit, uint32_t(RoundSeconds()));
    G<float>(kAllowed) = RoundSeconds();
    G<uint8_t>(kReached) = 0;
    // the clock waits for the next round; Bomb Defusal's stands where the last one ended
    if (game::BombDefusal() && game::BombPlanted()) {  // one time for both, whatever each has counted by
        g_clock_left = std::clamp(game::BombTimeLeft(), 0.05f, game::kBombFuse);
        G<float>(kPlayed) = RoundSeconds() - g_clock_left;
    } else if (g.phase == Phase::Over && game::BombDefusal()) G<float>(kPlayed) = RoundSeconds() - g_clock_left;
    else if (g.phase != Phase::Playing) G<float>(kPlayed) = 0;
    else g_clock_left = std::max(0.0f, RoundSeconds() - G<float>(kPlayed));
    __imp__sub_0009CC50(ctx, base);
    W32(kScoreLimit, points);
    W32(kTimeLimit, time);
    uint32_t step = R32(kMatchStep);
    if (step != kWon && step != kTimeOver) return;
    if (Guest()) {  // the host says when a round is over; its clock ends the last
        if (g.phase == Phase::Over && g.round >= Rounds() && !BombEven()) return Finish(ctx);
    }
    W32(kMatchStep, kPlaying);
    G<uint8_t>(kTimeUp) = 0;
    if (step == kTimeOver && !Guest()) TimeIsUp(ctx);
}

// the match's step: its end's message (0x9D020) names one winner by points, as in Arena
game::RoundModeEnd::RoundModeEnd() : on_(RoundModeOn() && R32(kMultiplayer) && R32(kMatchStep) == kWon) {
    if (!on_) return;
    if (BombDefusal()) {  // the side with more rounds, by the game's own rule for teams
        points_ = R32(kScoreLimit), sides_ = R32(kTeamPlay);
        W32(kScoreLimit, uint32_t(std::max(1L, std::lround(std::max(G<float>(kTeamScores), G<float>(kTeamScores + 4))))));
        return;
    }
    float best = 0;
    for (uint32_t slot : InTheMatch()) best = std::max(best, G<float>(ScoreOf(slot) + kScore));
    points_ = R32(kScoreLimit);
    sides_ = R32(kTeamPlay);
    W32(kScoreLimit, uint32_t(std::max(1L, std::lround(best))));
    W32(kTeamPlay, 0);
}

game::RoundModeEnd::~RoundModeEnd() {
    if (!on_) return;
    W32(kScoreLimit, points_);
    W32(kTeamPlay, sides_);
}

// a dead bot is made again, cdecl (object, slot, 0): not one who waits for the next round, as Last Agent Standing keeps
// its losers out
X86_EXTERN_FUNC(__imp__sub_0001B4F0);
X86_FUNC(sub_0001B4F0) {
    uint32_t object = R32(ctx.esp + 4), slot = R32(ctx.esp + 8);
    if (!g_bringing_back && object && game::RoundModeHoldsBack(slot)) {
        G<uint8_t>(object + kType) = kOut;
        W32(object + kDiedOn, R32(kFrame));
        if (slot < slots::kAll) g_held_out[slot] = true;
        return kernel::Return(ctx, 0, 0);
    }
    __imp__sub_0001B4F0(ctx, base);
}
