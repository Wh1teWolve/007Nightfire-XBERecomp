// A match over the local network, as the game plays it. Each copy's own players are the game's own: what they do, their
// health, deaths and respawns are settled there. The players of the other copies are the match's bots here, "puppets":
// a bot's update still draws and animates them, but they are put where the network has them, take no aim of their own,
// and make no shots but those sent. A round of ours that hits a puppet goes to its copy, which hurts its player with
// it; a death is told to all, who count it. The host's own computer players are puppets on the others' copies.
// From 007 Nightfire Remastered's LAN play (MIT, third_party/nightfire_remastered).
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "game/bomb_guns.h"
#include "game/bot_setup.h"
#include "game/cable_cars.h"
#include "game/crouch_height.h"
#include "game/lan_breaks.h"
#include "game/lan_match.h"
#include "game/lan_vehicles.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <utility>

#include "common/chat.h"
#include "common/guest_call.h"
#include "common/match_slots.h"
#include "common/mouse_keyboard.h"
#include "common/options.h"
#include "core/log.h"
#include "game/bones.h"
#include "game/grapple_ropes.h"
#include "game/gun_game.h"
#include "game/knife_rush.h"
#include "game/exploding_arrows.h"
#include "game/round_modes.h"
#include "game/knife.h"
#include "game/loadouts.h"
#include "game/match_stats.h"
#include "game/medic_box.h"
#include "game/pc_content.h"
#include "game/pc_fighters.h"
#include "game/pc_guns.h"
#include "game/pc_maps.h"
#include "game/scoreboard.h"
#include "game/weapon_fixes.h"
#include "game/random_weapons.h"
#include "game/weapon_sets.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kLevel = 0x1F658C, kMenusLevel = 0x07000048;
constexpr uint32_t kOptions = 0x260030, kMode = 0x26003C, kMap = 0x260040, kHumans = 0x260044, kBots = 0x260048;
constexpr uint32_t kMatchStep = 0x262920, kPlayed = 0x262928, kLimit = 0x26292C;

// everyone in the match: four places for this copy's players, then those for bots
constexpr uint32_t kScores = match_slots::kScores, kSlotSize = match_slots::kSize;
constexpr uint32_t kKills = 0x04, kDeaths = 0x08, kStreak = 0x10, kScore = 0x18, kSlotObject = 0x1C, kKiller = 0x28;
constexpr uint32_t kNames = match_slots::kRecords, kNameSize = 16;
constexpr uint32_t kCharacterName = 0x7EB90;  // cdecl (character)
constexpr int kFirstBot = match_slots::kPeople, kMostBots = match_slots::kComputers, kSlots = kFirstBot + kMostBots;

// the join page's records, and those of the bots set up
constexpr uint32_t kJoined = 0x245240, kJoinSize = 0x10, kJoinTeam = 4, kJoinCharacter = 8;
constexpr uint32_t kSetup = 0x245280, kSetupCount = 0x245281, kBotRecords = match_slots::kSetup, kBotSize = match_slots::kSetupSize;
constexpr uint32_t kSetupSize = kMostBots * kBotSize;
constexpr uint32_t kBotInUse = 0x0E, kBotTeam = 0x0F, kBotCharacter = 0x10;
constexpr uint32_t kPlainBot = 0x163636, kPlainBotSize = 14;  // the skills of one as the menus make it
constexpr uint32_t kCodenameLoaded = 0x17D550, kCodename = 0x17D558;

// objects
constexpr uint32_t kRoom = 0x20, kPosition = 0x24, kYaw = 0x40, kHitList = 0xAC, kAnimation = 0xB8, kData = 0xBC, kType = 0xDB;
constexpr uint8_t kPlayerType = 3, kRoundType = 5;
constexpr uint32_t kFindRoom = 0x21110, kRooms = 0x1F6674;  // cdecl (object, 0, rooms): the room it stands in
constexpr uint32_t kStepTime = 0x17C104;  // a frame's seconds
constexpr uint32_t kInHand = 0x52;  // in what is at kAnimation
// a player's data, a bot's, a round's
constexpr uint32_t kPitch = 0x838, kEyeDrop = 0x89C;
constexpr uint32_t kOwner = 0x0C, kHealth = 0x90, kTarget = 0x148, kPosture = 0x466, kBrain = 0x974;
constexpr uint32_t kShooter = 0x24, kRoundRecord = 0x38;
constexpr uint32_t kHasWeapon = 0x13A, kWeaponSlot = 12;  // in a bot's brain
// a hit in a character's list, and what of it is sent, from its damage on
constexpr uint32_t kNextHit = 0x04, kDamage = 0x08, kHitTime = 0x0C, kHitRound = 0x4C, kHitSize = 0x40;
constexpr int kMostHits = 64;

constexpr uint32_t kWeapons = 0x18CFA0, kWeaponSize = 0x10C, kLastWeapon = 0x5E;
constexpr uint32_t kLastRecord = 0x70;  // past the carried ones, those of the fixed guns and the mini vehicles

constexpr int64_t kLateHit = 800, kLateHitOnline = 1500;  // ms: no one is shot that long after reaching cover
constexpr int64_t kHitterFor = 2000;

struct Seat {  // a bot's place
    bool taken = false;
    lan::Player who{};
    float crouch = 0;
    int weapon = -1;
    // a person's legs: its speed smoothed over the bodies' jitter, the gait and since when (GetTickCount64 ms)
    float ahead = 0, aside = 0;
    uint32_t gait = 0;
    uint64_t moved = 0, since = 0;
    // how its body is turned as it goes: its legs toward where it goes, its upper body up or down (radians)
    float legs_turn = 0, lean = 0;
    bool backwards = false;  // its walk is played the other way round
};
std::array<Seat, kMostBots> g_seats;
std::array<Seat, kMostBots> g_last_seats;  // the match's before, which its results still show
bool g_on = false;       // a match of this session is set up or played
bool g_playing = false;  // and its characters are there
uint32_t g_match = 0;    // its number

// a guest still at a match's end while the host has started the next: what comes now is of that one
bool HostMovedOn() {
    if (!lan::Guest()) return false;
    const uint32_t number = lan::LastMatch().number;
    return number && number != g_match;
}
bool g_named = false;    // the last match made was one, its names still there
struct OwnSetup {
    uint8_t count;
    std::array<uint8_t, kSetupSize> bots;
};
std::optional<OwnSetup> g_own_setup;  // the host's bots as it chose them
bool g_replaying = false;
bool g_own_posture = false;
std::array<bool, kSlots> g_own_doing{};  // whose last death was
std::vector<uint32_t> g_rooms;  // things moved, whose room is to be found again

void Put(uint32_t at, float x, float y, float z) {
    G<float>(at) = x;
    G<float>(at + 4) = y;
    G<float>(at + 8) = z;
}

// guest calls from within a hook, whose own are not to see them
template <class F>
void Aside(X86Context& ctx, F calls) {
    const X86Context before = ctx;
    calls();
    ctx = before;
}

uint32_t ScoreOf(int slot) { return kScores + uint32_t(slot) * kSlotSize; }
uint32_t ObjectIn(int slot) { return R32(ScoreOf(slot) + kSlotObject); }
Seat& SeatOf(int slot) { return g_seats[size_t(slot - kFirstBot)]; }

int SlotOf(uint32_t object) {
    for (int s = 0; object && s < kSlots; s++)
        if (ObjectIn(s) == object) return s;
    return -1;
}

int SlotOf(uint8_t peer, uint8_t local) {
    if (peer == lan::Me() && local < kFirstBot) return local;
    for (int s = kFirstBot; s < kSlots; s++)
        if (SeatOf(s).taken && lan::Key(SeatOf(s).who) == lan::Key(peer, local)) return s;
    return -1;
}

bool Puppet(int slot) {
    return g_playing && slot >= kFirstBot && SeatOf(slot).taken && SeatOf(slot).who.peer != lan::Me();
}

// the player in a slot, false for none
bool WhoIs(int slot, uint8_t& peer, uint8_t& local) {
    if (slot < 0 || (slot >= kFirstBot && !SeatOf(slot).taken)) return false;
    peer = slot < kFirstBot ? lan::Me() : SeatOf(slot).who.peer;
    local = slot < kFirstBot ? uint8_t(slot) : SeatOf(slot).who.local;
    return true;
}

uint32_t WeaponRecord(uint32_t weapon) { return kWeapons + weapon * kWeaponSize; }

uint16_t WeaponOf(uint32_t record) {
    uint32_t off = record - kWeapons;
    return record >= kWeapons && off % kWeaponSize == 0 && off / kWeaponSize <= kLastRecord ? uint16_t(off / kWeaponSize) : 0;
}

uint8_t InHand(uint32_t object) {
    uint32_t state = R32(object + kAnimation);
    return state ? G<uint8_t>(state + kInHand) : 0;
}

// ---- who plays ----

std::string PlayerName() {
    std::string codename = game::Codename();
    return codename.empty() ? "Bond" : codename;  // never the Windows user's, which can be a full name
}

std::string CharacterName(X86Context& ctx, uint32_t character) {
    std::string name;
    Aside(ctx, [&] {
        if (uint32_t text = kernel::CallGuest(ctx, kCharacterName, {character})) name = &G<char>(text);
    });
    return name;
}

// the host's with its computer players
std::vector<lan::Player> OwnPlayers(X86Context& ctx) {
    std::vector<lan::Player> all;
    std::string name = PlayerName();
    for (uint32_t i = 0; i < kFirstBot; i++) {
        uint32_t record = kJoined + i * kJoinSize;
        if (!G<uint8_t>(record)) continue;
        lan::Player p{lan::Me(), uint8_t(all.size()), uint8_t(R32(record + kJoinCharacter)), uint8_t(R32(record + kJoinTeam)), {}};
        std::memcpy(p.name, name.data(), std::min(name.size(), sizeof p.name - 1));
        all.push_back(p);
    }
    if (!lan::Hosting()) return all;
    for (uint32_t i = 0; i < std::min<uint32_t>(G<uint8_t>(kSetupCount), kMostBots); i++) {
        uint32_t record = kBotRecords + i * kBotSize;
        lan::Player p{lan::Me(), uint8_t(kFirstBot + i), G<uint8_t>(record + kBotCharacter), G<uint8_t>(record + kBotTeam), {}};
        std::string name = CharacterName(ctx, p.character);
        std::memcpy(p.name, name.data(), std::min(name.size(), sizeof p.name - 1));
        if (!*p.name) std::snprintf(p.name, sizeof p.name, "Bot %u", i + 1);
        all.push_back(p);
    }
    return all;
}

// a guest's: the host put one of its players on the other team. Taken on as the host's list changes it, so that one the
// guest chose itself is not undone before the host has heard of it.
void TakeHostTeams() {
    static std::map<uint8_t, uint8_t> listed;  // our players' teams as the host last listed them
    if (!lan::Guest()) return listed.clear();
    std::vector<lan::Player> players = lan::Players();
    uint8_t local = 0;
    for (uint32_t i = 0; i < kFirstBot; i++) {
        uint32_t record = kJoined + i * kJoinSize;
        if (!G<uint8_t>(record)) continue;
        auto p = std::ranges::find_if(players, [&](const lan::Player& o) { return lan::Key(o) == lan::Key(lan::Me(), local); });
        local++;
        if (p == players.end()) continue;
        auto [seen, fresh] = listed.try_emplace(p->local, p->team);
        if (fresh || seen->second == p->team) continue;
        seen->second = p->team;
        if ((R32(record + kJoinTeam) != 0) != (p->team == 1)) {
            LOGR("lan: the host put us on team %u", p->team);
            W32(record + kJoinTeam, p->team == 1);
        }
    }
}

// a bot's record for each, the host's own with the skills it was given
void WriteBots(const std::vector<lan::Player>& players) {
    G<uint8_t>(kSetup) = 1;
    G<uint8_t>(kSetupCount) = uint8_t(players.size());
    W32(kBots, uint32_t(players.size()));
    std::memset(&G<uint8_t>(kBotRecords), 0, kMostBots * kBotSize);
    for (size_t i = 0; i < players.size(); i++) {
        const lan::Player& p = players[i];
        uint32_t record = kBotRecords + uint32_t(i) * kBotSize;
        size_t own = size_t(p.local) - kFirstBot;
        bool ours = lan::Hosting() && p.peer == lan::Me() && g_own_setup && own < kMostBots;
        const void* skills = ours ? g_own_setup->bots.data() + own * kBotSize : &G<uint8_t>(kPlainBot);
        std::memcpy(&G<uint8_t>(record), skills, kPlainBotSize);
        G<uint8_t>(record + kBotInUse) = 1;
        G<uint8_t>(record + kBotTeam) = p.team == 1;
        G<uint8_t>(record + kBotCharacter) = p.character;
    }
}

std::vector<lan::Player> Seated() {
    std::vector<lan::Player> players;
    for (const Seat& seat : g_seats)
        if (seat.taken) players.push_back(seat.who);
    return players;
}

void SetName(int slot, const char* name) {
    char* at = &G<char>(kNames + uint32_t(slot) * kSlotSize);
    std::memset(at, 0, kNameSize);
    std::memcpy(at, name, strnlen(name, kNameSize - 1));
}

void NameAll() {
    for (int s = kFirstBot; s < kSlots; s++)
        if (SeatOf(s).taken) SetName(s, SeatOf(s).who.name);
    for (const lan::Player& p : lan::LastMatch().players)
        if (p.peer == lan::Me() && p.local < kFirstBot) SetName(p.local, p.name);
}

// The game calls them Bot 1, Bot 2 and so on, over their heads and in its messages.
void NameBots(X86Context& ctx) {
    std::vector<lan::Player> bots(std::min<uint32_t>(R32(kBots), kMostBots));
    for (size_t i = 0; i < bots.size(); i++) {
        uint32_t character = R32(match_slots::kCharacters + uint32_t(kFirstBot + i) * kSlotSize);
        std::string name = CharacterName(ctx, character);
        std::memcpy(bots[i].name, name.data(), std::min(name.size(), sizeof bots[i].name - 1));
    }
    lan::TellApart(bots);
    for (size_t i = 0; i < bots.size(); i++)
        if (*bots[i].name) SetName(kFirstBot + int(i), bots[i].name);
}

// ---- hits, shots and deaths ----

struct Pending {
    uint32_t round;
    uint8_t record[kHitSize];
    int64_t came;  // lan::Clock
};
std::map<uint32_t, std::vector<Pending>> g_pending;  // by victim, to go into its list in its own update

std::vector<Pending> TakePending(uint32_t object) {
    auto found = g_pending.find(object);
    if (found == g_pending.end()) return {};
    std::vector<Pending> hits = std::move(found->second);
    g_pending.erase(found);
    // on a ladder none are taken, as in split screen: what waited there does not land once it is left
    std::erase_if(hits, [now = lan::Clock()](const Pending& hit) { return now - hit.came > kLateHit; });
    return hits;
}

struct Hitter {  // of a computer player of ours, from the network
    int slot = -1;
    int64_t when = 0;
};
std::array<Hitter, kSlots> g_hitters;

constexpr uint32_t kStandInSize = 0x200, kStandInData = 0x100;
bool IsStandIn(uint32_t round) { return R32(round + kData) == round + kStandInData; }

// the round a hit from the network came by, one for each shooter: from it the game knows who and with what
uint32_t StandIn(int slot, uint32_t shooter, uint32_t weapon) {
    static std::array<uint32_t, kSlots> rounds{};
    uint32_t& round = rounds[size_t(slot)];
    if (!round) {
        round = mem::AllocSystem(kStandInSize);
        std::memset(&G<uint8_t>(round), 0, kStandInSize);
        G<uint8_t>(round + kType) = kRoundType;
        W32(round + kData, round + kStandInData);
    }
    W32(round + kStandInData + kShooter, shooter);
    W32(round + kStandInData + kRoundRecord, WeaponRecord(weapon));
    for (uint32_t i = 0; i < 12; i += 4) W32(round + kPosition + i, R32(shooter + kPosition + i));
    return round;
}

uint32_t AddHit(X86Context& ctx, uint32_t object, const Pending& hit) {
    constexpr uint32_t kAdd = 0x29560;  // (list, time, contact, round)
    uint32_t time;
    std::memcpy(&time, hit.record + kHitTime - kDamage, sizeof time);
    uint32_t node = kernel::CallGuest(ctx, kAdd, {object + kHitList, time, 0, hit.round});
    if (node) std::memcpy(&G<uint8_t>(node + kDamage), hit.record, kHitSize);
    return node;
}

// a character's object, its data, and what takes its messages at +0xC, as the bots' own code asks for them
uint32_t Handle(X86Context& ctx, uint32_t object) {
    static const uint32_t handle = mem::AllocSystem(16);
    return object && kernel::CallGuest(ctx, 0x2FAC0, {object, handle}) & 0xFF && R32(handle + 4) ? handle : 0;
}

void Dies(X86Context& ctx, uint32_t handle) {
    constexpr uint32_t kTell = 0x4E320, kDied = 0x42;
    kernel::CallGuest(ctx, kTell, {R32(handle + 0xC), kDied, 0});
}

// what the network brought for a computer player of ours, done as its own code does with a hit (0x5DCE8)
void HurtBot(X86Context& ctx, uint32_t object, int slot) {
    constexpr uint32_t kHurt = 0x3D900;  // (handle, hit, scale)
    std::vector<Pending> hits = TakePending(object);
    uint32_t handle = hits.empty() ? 0 : Handle(ctx, object);
    if (!handle) return;
    uint32_t data = R32(handle + 4);
    for (const Pending& hit : hits) {
        if (G<float>(data + kHealth) <= 0) return;
        uint32_t node = AddHit(ctx, object, hit);
        if (!node) continue;
        g_hitters[size_t(slot)] = {SlotOf(R32(hit.round + kStandInData + kShooter)), lan::Clock()};
        kernel::CallGuest(ctx, kHurt, {handle, node, game::Bits(1.0f)});
        if (G<float>(data + kHealth) <= 0) Dies(ctx, handle);
    }
}

// our rounds in a puppet's list: to the copy that plays it
void SendHits(uint32_t object, int slot) {
    int count = 0;
    for (uint32_t node = R32(object + kHitList); node && count < kMostHits; node = R32(node + kNextHit), count++) {
        uint32_t round = R32(node + kHitRound);
        if (!round || G<uint8_t>(round + kType) != kRoundType || IsStandIn(round)) continue;
        if (!(G<float>(node + kDamage) > 0)) continue;  // sent, or harmless
        uint32_t data = R32(round + kData);
        int by = data ? SlotOf(R32(data + kShooter)) : -1;
        lan::Event hit{};
        hit.kind = lan::Kind::Hit;
        if (!Puppet(by) && WhoIs(by, hit.by_peer, hit.by_local) && WhoIs(slot, hit.victim_peer, hit.victim_local)) {
            hit.weapon = WeaponOf(R32(data + kRoundRecord));
            if (game::KnifeRound(round)) {  // made as the fists' round
                hit.weapon = uint16_t(game::kKnifeRecord);
                G<float>(node + kDamage) = game::kKnifeKills;
            }
            std::memcpy(hit.data, &G<uint8_t>(node + kDamage), kHitSize);
            lan::Send(hit);
        }
        G<float>(node + kDamage) = 0;
    }
}

bool AllFinite(const uint8_t* data, size_t floats) {
    for (size_t i = 0; i < floats; i++) {
        float value;
        std::memcpy(&value, data + i * 4, sizeof value);
        if (!std::isfinite(value)) return false;
    }
    return true;
}

constexpr float kFar = 5000;  // metres

bool NearEnough(const uint8_t* vector, float most) {
    return AllFinite(vector, 3) && std::ranges::all_of(std::array{0, 4, 8}, [&](int at) {
        float value;
        std::memcpy(&value, vector + at, sizeof value);
        return std::abs(value) <= most;
    });
}

// What comes over the internet may be anything: of a hit's record only what a contact writes (0x2ACD0) is taken, each
// within what it can be, and the rest stays zero.
bool TakeRecord(const lan::Event& e, uint8_t (&record)[kHitSize]) {
    constexpr uint32_t kSurface = 0x44, kBodyPart = 0x46, kLastSurface = 0x3F, kLastBodyPart = 0x38;
    constexpr uint32_t kTurn = 0x10, kWay = 0x2C, kPlace = 0x38;
    constexpr float kMostDamage = 10000;
    std::memset(record, 0, sizeof record);
    auto copy = [&](uint32_t at, size_t size) { std::memcpy(record + at - kDamage, e.data + at - kDamage, size); };
    float damage;
    uint16_t part;
    std::memcpy(&damage, e.data, sizeof damage);
    std::memcpy(&part, e.data + kBodyPart - kDamage, sizeof part);
    if (!(damage > 0 && damage <= kMostDamage) || !AllFinite(e.data + kHitTime - kDamage, 1) || part > kLastBodyPart ||
        e.data[kSurface - kDamage] > kLastSurface)
        return false;
    for (uint32_t at : {kTurn, kWay, kPlace}) {
        if (!NearEnough(e.data + at - kDamage, kFar)) return false;
        copy(at, 12);
    }
    copy(kDamage, 4);
    copy(kHitTime, 4);
    copy(kSurface, 1);
    copy(kBodyPart, 2);
    return true;
}

void TakeHit(const lan::Event& e) {
    int slot = SlotOf(e.victim_peer, e.victim_local), by = SlotOf(e.by_peer, e.by_local);
    uint32_t victim = slot >= 0 ? ObjectIn(slot) : 0, shooter = by >= 0 ? ObjectIn(by) : 0;
    int64_t late = lan::Online() ? kLateHitOnline : kLateHit;
    if (!victim || !shooter || (slot < kFirstBot && lan::Clock() - int64_t(e.time) > late)) {
        LOGR("lan: a hit on %u:%u passed over, %lld ms old, there %d, by one there %d", e.victim_peer, e.victim_local,
             lan::Clock() - int64_t(e.time), int(victim != 0), int(shooter != 0));
        return;
    }
    Pending hit{};
    hit.came = lan::Clock();
    std::vector<Pending>& waiting = g_pending[victim];
    std::erase_if(waiting, [&](const Pending& old) { return hit.came - old.came > kLateHit; });
    if (!TakeRecord(e, hit.record) || waiting.size() >= size_t(kMostHits)) return;
    hit.round = StandIn(by, shooter, e.weapon);
    waiting.push_back(hit);
    if (!game::IsExpBow(e.weapon)) return;
    constexpr uint32_t kPlace = 0x38;
    float place[3];
    std::memcpy(place, hit.record + kPlace - kDamage, sizeof place);
    game::ExpArrowHit(victim, shooter, place);
}

// as a bot's shot has it (0x18307): a light in the weapon's colour at its muzzle, and a sprite
void MuzzleFlash(X86Context& ctx, uint32_t shooter, uint32_t record, uint32_t origin, uint32_t vehicle) {
    constexpr uint32_t kMuzzle = 0x13630, kNodePlace = 0x13070, kLight = 0x6D530, kSprite = 0xCD140;
    constexpr uint32_t kColour = 0x54, kBrightness = 0x58, kFlags = 0x68, kNoSprite = 0x2000;
    static const uint32_t scratch = mem::AllocSystem(0x100);
    uint32_t place = scratch + 0x10, turn = scratch + 0x20, matrix = scratch + 0x40;
    int node = vehicle ? -1 : int(kernel::CallGuest(ctx, kMuzzle, {shooter, 0, scratch + 4, scratch}));
    if (node >= 0) {
        kernel::CallGuest(ctx, kNodePlace, {shooter, uint32_t(node), 1, place, matrix});
    } else {
        Put(place, G<float>(origin), G<float>(origin + 4), G<float>(origin + 8));
    }
    uint32_t colour = R32(record + kColour);
    kernel::CallGuest(ctx, kLight, {place, colour >> 16, colour >> 8, colour & 0xFF, R32(record + kBrightness), 0, 3, 1,
                                    game::Bits(2.0f), 0, 0, 0, 0xFFFF});
    if (R32(record + kFlags) & kNoSprite) return;
    static uint32_t shots = 0;
    constexpr float kTurn = 6.2831855f;
    Put(turn, 0, 0, float(shots++ * 7 % 16) / 16 * kTurn);
    kernel::CallGuest(ctx, kSprite, {R32((vehicle ? vehicle : shooter) + kRoom), place, turn, 0, game::Bits(0.05f), game::Bits(0.1f), 0x2000039,
                                     7, 0x48403080, 1, 0x80, game::Bits(kTurn)});
}

// a shot of another copy's player, made again from its puppet to be seen and heard
void TakeShot(X86Context& ctx, const lan::Event& e) {
    constexpr uint32_t kMakeRound = 0x211F0;
    int by = SlotOf(e.by_peer, e.by_local);
    uint32_t shooter = Puppet(by) ? ObjectIn(by) : 0;
    if (!shooter || !NearEnough(e.data, kFar) || !NearEnough(e.data + 12, 2)) return;
    if (lan::Clock() - int64_t(e.time) > kLateHitOnline) return;  // heard while this PC was still loading the map
    static const uint32_t ways = mem::AllocSystem(24);  // origin and direction
    std::memcpy(&G<uint8_t>(ways), e.data, 24);
    uint16_t sound;
    std::memcpy(&sound, e.data + 24, sizeof sound);
    constexpr uint16_t kLastSound = 0x60C, kNoSound = 0xFFFF;
    const int gun = game::PcGunAt(e.weapon);
    const uint32_t vehicle = game::LanVehicleOf(shooter);  // the one they drive, which their shots come from
    if (vehicle) sound = game::LanVehicleSound(vehicle, e.weapon);
    if (sound > kLastSound && (gun < 0 || sound != game::kMissionShot + uint32_t(gun))) sound = kNoSound;
    uint32_t record = WeaponRecord(e.weapon);
    g_replaying = true;
    // A round stops its sound as it ends, and a shot's was cut off as it met the first wall: only one that goes on and on,
    // a rocket's, stays with it, and the others are played by themselves where the shot was
    constexpr uint32_t kPlayAt = 0xCB8C0, kSounds = 0x182B94, kSoundSize = 0x18, kLevel = 0x42C80000, kOwnReach = 0xBF800000;
    const bool goes_on = sound <= kLastSound && G<int8_t>(kSounds + sound * kSoundSize);
    uint32_t made = kernel::CallGuest(ctx, kMakeRound, {0xFFFFFFFF, shooter, vehicle ? vehicle : shooter, record, ways, ways + 12, goes_on ? sound : kNoSound});
    if (!goes_on && sound != kNoSound) kernel::CallGuest(ctx, kPlayAt, {sound, ways, kLevel, kOwnReach, kOwnReach, 0, 0, 0});
    g_replaying = false;
    if (made) MuzzleFlash(ctx, shooter, record, ways, vehicle);
}

// the modes that give a point a kill (0xA22D2)
bool PointsForKills() {
    constexpr uint32_t kNoPoints = 0x260028;
    constexpr uint32_t kModes[] = {1, 0x20000002, 0x40000800, 0x60001000};
    return !R32(kNoPoints) && std::ranges::find(kModes, R32(kMode)) != std::end(kModes);
}

// a kill of one's own side is none
bool OwnSide(int victim, int by) {
    constexpr uint32_t kSides = 0x260024;
    auto team = [](int slot) { return R32(match_slots::kTeams + uint32_t(slot) * kSlotSize); };
    return R32(kSides) && team(victim) == team(by);
}

// a team's points in Team Arena, as the game counts them (0xA2449): one for the other side's kill, one less for one of
// its own or its own doing
constexpr uint32_t kTeamScores = 0x262918, kTeamArena = 0x20000002;
void CountForTeams(int victim, int by, float points = 1) {
    if (by < 0 || R32(kMode) != kTeamArena) return;
    const uint32_t team = R32(match_slots::kTeams + uint32_t(victim) * kSlotSize) != 0;
    if (by == victim || OwnSide(victim, by)) G<float>(kTeamScores + team * 4) -= points;
    else G<float>(kTeamScores + (team ^ 1) * 4) += points;
}

// as the game counts one (0xA2211): by the victim for one of its own doing, which costs it a kill, or -1 for nobody's
void CountDeath(int victim, int by) {
    game::GunGameCount count;
    bool own = by == victim;
    uint32_t dead = ScoreOf(victim);
    W32(dead + kDeaths, R32(dead + kDeaths) + 1);
    G<int16_t>(dead + kKiller) = int16_t(own ? -1 : by);
    if (by < 0) return;
    CountForTeams(victim, by);
    uint32_t killer = ScoreOf(by);
    if (own || !OwnSide(victim, by)) {
        W32(killer + kKills, R32(killer + kKills) + (own ? uint32_t(-1) : 1));
        W32(killer + kStreak, own ? 0 : R32(killer + kStreak) + 1);
    }
    if (PointsForKills()) G<float>(killer + kScore) += own ? -1.0f : 1.0f;
}

void TakeDeath(X86Context& ctx, const lan::Event& e) {
    int slot = SlotOf(e.victim_peer, e.victim_local);
    if (!Puppet(slot)) return;
    CountDeath(slot, SlotOf(e.by_peer, e.by_local));
    uint32_t handle = Handle(ctx, ObjectIn(slot));
    if (!handle || G<float>(R32(handle + 4) + kHealth) <= 0) return;
    G<float>(R32(handle + 4) + kHealth) = 0;
    Dies(ctx, handle);
}

// a computer player of ours killed by a hit from the network, which the game may count as its own doing
int RightKiller(int slot, int by) {
    const Hitter& hitter = g_hitters[size_t(slot)];
    bool own = by < 0 || by == slot;
    if (slot < kFirstBot || !own || hitter.slot < 0 || lan::Clock() - hitter.when > kHitterFor) return by;
    uint32_t score = ScoreOf(slot);
    W32(score + kDeaths, R32(score + kDeaths) - 1);
    if (by == slot) {
        W32(score + kKills, R32(score + kKills) + 1);
        CountForTeams(slot, slot, -1);
        if (PointsForKills()) G<float>(score + kScore) += game::GunGame() ? game::GunGameLost(slot) : 1;
    }
    CountDeath(slot, hitter.slot);
    return hitter.slot;
}

std::array<uint32_t, kSlots> g_deaths_told{};

// those of this copy's players, as the game has counted them
void TellDeaths() {
    std::array<uint32_t, kSlots>& counted = g_deaths_told;
    for (int slot = 0; slot < kSlots; slot++) {
        uint32_t deaths = R32(ScoreOf(slot) + kDeaths);
        bool more = deaths > counted[size_t(slot)];
        counted[size_t(slot)] = deaths;
        lan::Event death{};
        death.kind = lan::Kind::Death;
        death.by_peer = death.by_local = lan::kNobody;
        if (!more || !ObjectIn(slot) || Puppet(slot) || !WhoIs(slot, death.victim_peer, death.victim_local)) continue;
        int by = RightKiller(slot, g_own_doing[size_t(slot)] ? slot : G<int16_t>(ScoreOf(slot) + kKiller));
        if (by >= 0) WhoIs(by, death.by_peer, death.by_local);
        lan::Send(death);
        LOGR("lan: %u:%u died by %u:%u", death.victim_peer, death.victim_local, death.by_peer, death.by_local);
    }
}

void TakeEvents(X86Context& ctx) {
    const bool playing = g_playing && !HostMovedOn();
    for (const lan::Event& e : lan::TakeEvents()) {
        if (e.kind == lan::Kind::Break) game::TakeBreak(e);
        if (e.kind == lan::Kind::Plate) game::TakePlate(e);
        if (!playing || e.weapon > kLastRecord) continue;
        if (e.kind == lan::Kind::Bomb && lan::Hosting()) {
            uint32_t match = 0;
            std::memcpy(&match, e.data, sizeof match);
            const int slot = SlotOf(e.by_peer, e.by_local);
            if (slot >= 0 && match == lan::LastMatch().number && e.data[4] == game::HostRoundShare().round) game::TakeBombWish(uint32_t(slot), e.data[5]);
        }
        if (e.kind == lan::Kind::Hit && e.victim_peer == lan::Me()) TakeHit(e);
        if (e.kind == lan::Kind::VehicleHit) game::TakeVehicleHit(e);
        if (e.kind == lan::Kind::Medic) game::TakeMedicEvent(ctx, e);
        if (e.kind == lan::Kind::Gun) game::TakeBombGunEvent(ctx, e);
        if (e.kind == lan::Kind::Shot) Aside(ctx, [&] { TakeShot(ctx, e); });
        if (e.kind == lan::Kind::Death) Aside(ctx, [&] { TakeDeath(ctx, e); });
    }
}

// ---- the modes' things ----

// Flags, Uplink's dishes, Espionage's blueprint, GoldenEye's halves and the targets of Demolition and Protection are the
// host's alone. A guest's own copy of each still does what the game does with it, the messages, the sounds and the flag
// on a carrier's back, but only as the host has decided: when its code asks who touches one (0x9C880) it is told whom
// the host's has gone to, its timers never run out but for one sent home there, a carrier brings one home only when the
// host's did, and one carried by another there is dropped first. A guest's own players touching one, or bringing a
// blueprint to its place, are told to the host, which takes them for its puppets' touches. A target's health is the
// host's, and it is destroyed when the host's is; GoldenEye's strike starts when the host's has, on the host's victim.
constexpr uint32_t kThingList = 0x263640, kThingSlots = 64;  // the objects of them all
constexpr uint32_t kThingState = 0xD0, kThingAt = 0xA0;      // in an object: a short, and its matrix's place
constexpr uint32_t kThingKind = 0x00, kThingTeam = 0x02, kThingTimer = 0x04, kThingHolder = 0x08, kThingOwner = 0x4E;  // in its data
constexpr uint16_t kFlagKind = 0, kDishKind = 2, kTargetKind = 3, kBlueprintKind = 5, kHalfKind = 6, kOtherHalfKind = 7,
                   kProtectedKind = 8;
constexpr int16_t kStriking = 3;      // GoldenEye's halves, while its strike falls
constexpr uint32_t kDestroyed = 0xD2;  // a target's short; GoldenEye's: which half it is
constexpr uint32_t kHalves = 0x261678, kStrike = 0x261700, kStruck = 0x261744, kGoldenEye = 0x20000200;  // objects
constexpr uint32_t kBlownUp = 1, kHeldOut = 2, kTargetDown = 6;  // a target's end, as the host sends it; the match step after it
constexpr uint32_t kDropPoints = 0x261A70;  // Espionage's, the team's place to bring a blueprint, by kModeRecord
constexpr int16_t kHome = 0, kCarried = 1, kDropped = 2;
constexpr uint32_t kReturnSeconds = 0x17C0F4;  // a dropped one's, of 30 frames
constexpr uint32_t kBases = 0x261BD0, kModeRecord = 0x44, kOverBase = 0x15D334;  // the flags' bases; how high one is brought
constexpr uint32_t kMarked = 0x261788, kAssassin = 0x26178C, kAssassination = 0x400;  // objects: the target, its hunter
constexpr uint16_t kAnyTeam = 2;

std::array<std::optional<lan::Thing>, kThingSlots> g_host_things;  // a guest's: as the host has them
std::vector<lan::Touch> g_touches;      // a guest's, this frame's
std::vector<lan::Touch> g_net_touches;  // the host's, from the guests
std::array<uint32_t, kThingSlots> g_taken_of{}, g_taken{};  // how often each was brought home, for the object it was
enum class Bring { Free, Deny, Force };
Bring g_bring = Bring::Free;  // a guest's flag being carried: the host's decides whether it is brought home
uint32_t g_bring_thing = 0;
bool g_moved = false;
float g_carried_at[3];
bool g_may_score = false;  // a guest brings a blueprint home as the host's was
uint32_t g_struck = 0;       // a guest's: whom the host's GoldenEye strike is on
bool g_striking = false;     // in a guest's GoldenEye half's frame, where the strike may start
bool g_struck_here = false;  // and it has, for the host's strike now falling: not again once it is over here

uint32_t ThingAt(uint32_t index) { return R32(kThingList + index * 4); }
uint32_t ThingData(uint32_t thing) { return R32(thing + kData); }
uint16_t KindOf(uint32_t thing) { return ThingData(thing) ? G<uint16_t>(ThingData(thing) + kThingKind) : 0xFFFF; }
int16_t StateOf(uint32_t thing) { return G<int16_t>(thing + kThingState); }

int ThingIndex(uint32_t thing) {
    for (uint32_t i = 0; thing && i < kThingSlots; i++)
        if (ThingAt(i) == thing) return ThingData(thing) ? int(i) : -1;
    return -1;
}

uint32_t& TakenOf(int index) {
    if (g_taken_of[size_t(index)] != ThingAt(uint32_t(index))) {
        g_taken_of[size_t(index)] = ThingAt(uint32_t(index));
        g_taken[size_t(index)] = 0;
    }
    return g_taken[size_t(index)];
}

uint16_t KeyOfObject(uint32_t object) {
    uint8_t peer, local;
    return object && WhoIs(SlotOf(object), peer, local) ? lan::Key(peer, local) : lan::kNoOne;
}

uint32_t ObjectOfKey(uint16_t key) {
    int slot = key == lan::kNoOne ? -1 : SlotOf(uint8_t(key >> 8), uint8_t(key & 0xFF));
    return slot >= 0 ? ObjectIn(slot) : 0;
}

int TeamOf(uint32_t object) {
    int slot = SlotOf(object);
    return slot >= 0 ? int(R32(match_slots::kTeams + uint32_t(slot) * kSlotSize)) : -1;
}

// standing, as 0x9C880 has those it may give a thing to
bool Alive(uint32_t object) {
    constexpr uint8_t kComputerType = 2;
    constexpr int16_t kDying = 2, kDead = 3;
    uint8_t type = object ? G<uint8_t>(object + kType) : 0;
    uint32_t data = object ? R32(object + kData) : 0;
    if (type == kPlayerType) return G<int16_t>(object + kThingState) != kDying && G<int16_t>(object + kThingState) != kDead;
    return type == kComputerType && data && G<float>(data + kHealth) > 0;
}

bool Fits(uint32_t object, uint16_t team, uint32_t except) {
    return object && object != except && (team == kAnyTeam || TeamOf(object) == team) && Alive(object);
}

uint32_t AnyOf(uint16_t team, uint32_t except) {
    for (int slot = 0; slot < kSlots; slot++)
        if (Fits(ObjectIn(slot), team, except)) return ObjectIn(slot);
    return 0;
}

// the ones that are carried or taken, which go to whom the host's say; and all the host's
bool Golden(uint16_t kind) { return kind == kHalfKind || kind == kOtherHalfKind; }
bool Target(uint16_t kind) { return kind == kTargetKind || kind == kProtectedKind; }
bool Driven(uint16_t kind) { return kind == kFlagKind || kind == kDishKind || kind == kBlueprintKind || Golden(kind); }
bool Shared(uint16_t kind) { return Driven(kind) || Target(kind); }
// carried there: GoldenEye's halves stay with their carriers while the strike falls
bool HeldThere(const lan::Thing& t) { return t.state == kCarried || (Golden(t.kind) && t.state == kStriking); }

// whom a guest's thing goes to now, as the host's did; 0 for nobody
uint32_t HostsToucher(int index, uint32_t thing, uint16_t team, uint32_t except) {
    const std::optional<lan::Thing>& host = g_host_things[size_t(index)];
    if (!host) return 0;
    int16_t here = StateOf(thing);
    uint32_t holder = ObjectOfKey(host->holder);
    uint32_t found = 0;
    if (host->kind == kDishKind)
        found = host->state == team && here != host->state ? (Fits(holder, team, except) ? holder : AnyOf(team, except)) : 0;
    else if (HeldThere(*host) && here != kCarried && !(host->state == kStriking && g_struck_here) && Fits(holder, team, except))
        found = holder;
    else if (here == kHome && host->state == kDropped)
        found = AnyOf(team, except);  // taken there and dropped again
    if (found) LOGR("lan: thing %d goes to slot %d as the host's", index, SlotOf(found));
    return found;
}

// a guest's player touching a puppet's thing there, for the host's code that asks who touches it; only where its
// puppet is near it here, for a touch can come before the puppet's place
uint32_t NetworkToucher(int index, uint32_t thing, uint16_t team, uint32_t except) {
    constexpr float kNear = 4;  // metres
    for (const lan::Touch& t : g_net_touches) {
        int slot = t.index == index ? SlotOf(t.peer, t.local) : -1;
        uint32_t object = Puppet(slot) ? ObjectIn(slot) : 0;
        bool close_by = object && std::ranges::all_of(std::array{0u, 4u, 8u}, [&](uint32_t k) {
            return std::abs(G<float>(object + kPosition + k) - G<float>(thing + kThingAt + k)) < kNear;
        });
        if (close_by && Fits(object, team, except)) {
            LOGR("lan: thing %d touched by %u:%u there", index, t.peer, t.local);
            return object;
        }
    }
    return 0;
}

// a guest's target where the host's stands, as each round makes them again; its own frame takes the host's (0x9FF70)
int SameTarget(lan::Thing& t) {
    constexpr float kSamePlace = 1;  // metres
    int found = -1;
    for (uint32_t i = 0; i < kThingSlots; i++) {
        uint32_t thing = ThingAt(i);
        if (!thing || !ThingData(thing) || KindOf(thing) != t.kind) continue;
        bool there = true;
        for (uint32_t k = 0; k < 3; k++) there = there && std::abs(G<float>(thing + kThingAt + k * 4) - t.at[k]) < kSamePlace;
        if (there && (found < 0 || !G<int16_t>(thing + kDestroyed))) found = int(i);  // the one still standing, of an old and a new
    }
    if (found >= 0) t.index = uint8_t(found);
    return found;
}

// what the host has, sent each frame; what a guest takes of it
void ShareThings() {
    const bool assassination = R32(kMode) == kAssassination;
    if (lan::Hosting()) {
        g_net_touches = lan::Touches();
        lan::Objectives all;
        if (assassination) {
            all.target = KeyOfObject(R32(kMarked));
            all.assassin = KeyOfObject(R32(kAssassin));
        }
        if (R32(kMode) == kGoldenEye && R32(kStrike)) all.target = KeyOfObject(R32(kStruck));
        for (uint32_t i = 0; i < kThingSlots && all.things.size() < lan::kMostThings; i++) {
            uint32_t thing = ThingAt(i), data = thing ? ThingData(thing) : 0;
            if (!data || !Shared(KindOf(thing))) continue;
            lan::Thing t{uint8_t(i), uint8_t(KindOf(thing)), uint8_t(G<uint16_t>(data + kThingTeam)), 0, StateOf(thing), lan::kNoOne,
                         TakenOf(int(i)), {}};
            if (t.kind == kDishKind) {
                int16_t owner = G<int16_t>(data + kThingOwner);
                if (owner >= 0 && owner < kSlots) t.holder = KeyOfObject(ObjectIn(owner));
            } else if (Target(t.kind) && G<int16_t>(thing + kDestroyed)) {
                t.taken = t.state <= 0 ? kBlownUp : kHeldOut;
            } else if (HeldThere(t)) {
                t.holder = KeyOfObject(R32(data + kThingHolder));
            }
            for (uint32_t k = 0; k < 3; k++) t.at[k] = G<float>(thing + kThingAt + k * 4);
            all.things.push_back(t);
        }
        if (all.things.empty() && all.target == lan::kNoOne) return;
        return lan::SetObjectives(all);
    }
    lan::SetTouches(g_touches);
    g_touches.clear();
    g_host_things = {};
    g_struck = 0;
    lan::Objectives all;
    if (!lan::HostObjectives(all)) return;
    if (R32(kMode) == kGoldenEye) g_struck = ObjectOfKey(all.target);
    if (!std::ranges::any_of(all.things, [](const lan::Thing& t) { return Golden(t.kind) && t.state == kStriking; })) g_struck_here = false;
    for (lan::Thing t : all.things) {
        if (Target(t.kind)) {  // made again for each round, maybe in another place in the list: the one standing there
            if (int here = SameTarget(t); here >= 0) g_host_things[size_t(here)] = t;
            continue;
        }
        uint32_t thing = ThingAt(t.index);
        if (!thing || KindOf(thing) != t.kind) continue;
        if (t.kind == kFlagKind && G<uint16_t>(ThingData(thing) + kThingTeam) != t.team) continue;
        g_host_things[t.index] = t;
        int16_t here = StateOf(thing);
        bool agree = here == t.state && (here != kCarried || ObjectOfKey(t.holder) == R32(ThingData(thing) + kThingHolder));
        if (agree && (t.kind == kFlagKind || t.kind == kBlueprintKind)) TakenOf(t.index) = t.taken;
        // one lying about, where the host's lies: dropped, or put back at a place of its own choosing
        float apart = 0;
        for (uint32_t k = 0; k < 3; k++) apart = std::max(apart, std::abs(G<float>(thing + kThingAt + k * 4) - t.at[k]));
        if (agree && here != kCarried && t.kind != kDishKind && apart > 0.3f) {
            for (uint32_t k = 0; k < 3; k++) G<float>(thing + kThingAt + k * 4) = G<float>(thing + kPosition + k * 4) = t.at[k];
            g_rooms.push_back(thing);
        }
    }
    if (assassination) {
        uint32_t target = ObjectOfKey(all.target), assassin = ObjectOfKey(all.assassin);
        if (target && assassin && (R32(kMarked) != target || R32(kAssassin) != assassin)) {
            W32(kMarked, target);
            W32(kAssassin, assassin);
            for (int slot = 0; slot < kSlots; slot++)  // the assassin alone stands on the other side, as 0xA1620 has it
                if (ObjectIn(slot)) W32(match_slots::kTeams + uint32_t(slot) * kSlotSize, ObjectIn(slot) == assassin);
        }
    }
}

// a guest's flag or blueprint about to be gone over by its own code (its object, data and the byte that drops it)
void GuestCarry(X86Context& ctx, uint8_t* base, uint32_t thing, uint32_t data, int index, uint32_t drop,
                void (*original)(X86Context&, uint8_t*)) {
    constexpr uint32_t kScore = 0xA0EC0;  // cdecl (thing, data, 0): Espionage's, brought home
    const std::optional<lan::Thing>& host = g_host_things[size_t(index)];
    const bool flag = KindOf(thing) == kFlagKind;
    const int16_t here = StateOf(thing);
    G<uint16_t>(data + kThingTimer) = 0;  // the host's clock alone sends one home
    if (host && here == kDropped && host->state == kHome) {
        G<uint16_t>(data + kThingTimer) = uint16_t(R32(kReturnSeconds) * 30 + 1);
        LOGR("lan: thing %d sent back as the host's", index);
    }
    if (host && here == kCarried && !G<uint8_t>(drop)) {
        bool same = HeldThere(*host) && ObjectOfKey(host->holder) == R32(data + kThingHolder);
        uint32_t& taken = TakenOf(index);
        if (same) {
            g_bring = Bring::Deny;
        } else if (host->taken > taken && host->state != kCarried) {
            g_bring = Bring::Force;
            taken = host->taken;
            LOGR("lan: thing %d brought home as the host's", index);
            if (!flag) {  // its code goes on to the score only where the carrier stands at the place
                g_may_score = true;
                Aside(ctx, [&] { kernel::CallGuest(ctx, kScore, {thing, data, 0}); });
                g_may_score = false;
                g_bring = Bring::Free;
                return kernel::Return(ctx, 0, 0);
            }
        } else {
            G<uint8_t>(drop) = 1;
            LOGR("lan: thing %d dropped as the host's (state %d)", index, host->state);
        }
    }
    if (!host && here == kCarried) g_bring = Bring::Deny;
    g_bring_thing = thing;
    original(ctx, base);
    if (g_moved && StateOf(thing) == kCarried)
        for (uint32_t k = 0; k < 3; k++) G<float>(thing + kThingAt + k * 4) = g_carried_at[k];
    g_bring = Bring::Free;
    g_bring_thing = 0;
    g_moved = false;
}

// a guest's player has brought the blueprint its puppet carries here to its team's place there
bool Delivered(int index, uint32_t thing, uint32_t holder) {
    constexpr float kNear = 6;  // metres
    uint32_t data = ThingData(thing);
    for (const lan::Touch& t : g_net_touches) {
        int slot = t.index == (index | lan::kTouchDelivers) ? SlotOf(t.peer, t.local) : -1;
        if (!Puppet(slot) || ObjectIn(slot) != holder) continue;
        uint32_t point = R32(kDropPoints + G<uint16_t>(data + kThingTeam) * kModeRecord);
        return !point || std::ranges::all_of(std::array{0u, 4u, 8u}, [&](uint32_t k) {
            return std::abs(G<float>(holder + kPosition + k) - G<float>(point + kThingAt + k)) < kNear;
        });
    }
    return false;
}

void ForgetThings() {
    g_host_things = {};
    g_touches.clear();
    g_net_touches.clear();
    g_taken_of = {};
    g_taken = {};
    g_rooms.clear();
    g_struck = 0;
    g_struck_here = false;
}

// ---- places ----

lan::Body BodyOf(uint32_t object, bool person) {
    lan::Body b{};
    uint32_t data = R32(object + kData);
    for (uint32_t i = 0; i < 3; i++) b.at[i] = G<float>(object + kPosition + i * 4);
    b.yaw = G<float>(object + kYaw);
    b.weapon = InHand(object);
    if (person) {
        b.pitch = data ? std::clamp(G<float>(data + kPitch), -1.0f, 1.0f) : 0;
        b.crouch = data ? std::clamp(G<float>(data + kEyeDrop), 0.0f, 0.6f) : 0;
        b.alive = G<uint8_t>(object + kType) == kPlayerType;
    } else if (data) {
        b.posture = G<uint16_t>(data + kPosture);
        b.alive = G<float>(data + kHealth) > 0;
    }
    return b;
}

void TellBodies() {
    std::vector<std::pair<uint8_t, lan::Body>> bodies;
    std::vector<lan::Hook> hooks;
    const bool playing = g_playing && !HostMovedOn();
    for (int slot = 0; playing && slot < kSlots; slot++) {
        uint32_t object = ObjectIn(slot);
        uint8_t peer, local;
        if (object && !Puppet(slot) && WhoIs(slot, peer, local)) bodies.push_back({local, BodyOf(object, slot < kFirstBot)});
        lan::Hook hook{0, local};
        if (object && slot < kFirstBot && !Puppet(slot) && WhoIs(slot, peer, hook.local) && game::HookOut(object, hook.at)) hooks.push_back(hook);
    }
    lan::SetBodies(bodies, hooks);
}

// a person's gait by its smoothed speed. The thresholds part going up and down and a gait is held a while, so a speed
// near one does not swap walk and run animations frame after frame; people run with the bots' run, never the sprint
// (0x1F) no bot uses, whatever their speed
uint32_t Gait(Seat& seat, float speed, uint64_t now) {
    constexpr uint32_t kStand = 0x0A, kWalk = 0x08, kRun = 0x1E;
    constexpr float kStarts = 0.6f, kStops = 0.3f, kRuns = 2.6f, kWalks = 2.0f;  // m/s
    constexpr uint64_t kHold = 200;                                              // ms
    uint32_t want = seat.gait ? seat.gait : kStand;
    if (want == kStand && speed >= kStarts) want = speed >= kRuns ? kRun : kWalk;
    else if (want == kWalk && speed >= kRuns) want = kRun;
    else if (want == kWalk && speed < kStops) want = kStand;
    else if (want == kRun && speed < kWalks) want = speed < kStops ? kStand : kWalk;
    if (!seat.gait || (want != seat.gait && now - seat.since >= kHold)) {
        seat.gait = want;
        seat.since = now;
    }
    return seat.gait;
}

// the legs of a puppet, by how fast it goes and which way for where it faces
void Walk(X86Context& ctx, uint32_t object, uint32_t data, uint16_t posture, Seat& seat, uint64_t now) {
    constexpr uint32_t kAskPosture = 0x341C0;
    uint32_t asked = posture ? posture : Gait(seat, std::hypot(seat.ahead, seat.aside), now);
    static const uint32_t pair = mem::AllocSystem(8);
    W32(pair, object);
    W32(pair + 4, data);
    g_own_posture = true;
    kernel::CallGuest(ctx, kAskPosture, {asked, 0, 0, 0, 0, 0, pair});
    g_own_posture = false;
}

void TakeWeapon(X86Context& ctx, Seat& seat, uint32_t object, uint32_t data, uint8_t weapon) {
    constexpr uint32_t kDraw = 0x1F320;  // (a bot's data, weapon)
    uint32_t brain = R32(data + kBrain);
    if (weapon == seat.weapon || !weapon || weapon > kLastWeapon || !brain) return;
    seat.weapon = weapon;
    if (InHand(object) == weapon) return;
    G<uint8_t>(brain + kHasWeapon + weapon * kWeaponSlot) = 1;
    kernel::CallGuest(ctx, kDraw, {data, weapon});
}

// Its upper body turned to what its player looks at: by the game's own aim as it stands. As it goes, that fights the
// swing of the shoulders in the animation (the chest went from 14 to 138 degrees and back each stride), so there the
// aim is off and LanPose turns the body instead: the upper one up or down, the legs to where it goes.
void Look(X86Context& ctx, uint32_t object, Seat& seat, const lan::Body& b) {
    constexpr uint32_t kAim = 0x12220;  // (object, target, range, speed, 0, bone)
    constexpr float kEyes = 0.45f, kAway = 20, kQuarterTurn = 1.5707964f;
    constexpr float kMostTurn = 1.2f, kMostLean = 0.9f, kSettle = 0.12f, kGoes = 0.6f;
    constexpr uint32_t kStand = 0x0A;
    static const uint32_t target = mem::AllocSystem(16);
    float up = b.pitch * kQuarterTurn;
    const bool goes = seat.gait && seat.gait != kStand;
    float turn = 0;
    if (goes && std::hypot(seat.ahead, seat.aside) > kGoes) {
        turn = std::atan2(seat.aside, seat.ahead);
        // Backwards: the legs turned to the other side and their steps played the other way round, for the game's walks
        // all go forwards. One going nearly sideways does not change between the two each moment
        constexpr float kSideways = kMostTurn + 0.3f, kEither = 0.15f;
        seat.backwards = std::abs(turn) > kSideways + (seat.backwards ? -kEither : kEither);
        if (seat.backwards) turn -= std::copysign(3.14159265f, turn);
        turn = std::clamp(turn, -kMostTurn, kMostTurn);
    }
    if (!goes) seat.backwards = false;
    constexpr uint32_t kSteps = 0x42C, kPlaySpeed = 0x94;  // in its data: the animation of its gait, played backwards below 0
    if (const uint32_t steps = goes ? R32(R32(object + kData) + kSteps) : 0) {
        float& speed = G<float>(steps + kPlaySpeed);
        speed = std::copysign(speed, seat.backwards ? -1.0f : 1.0f);
    }
    const float share = 1 - std::exp(-G<float>(kStepTime) / kSettle);
    seat.legs_turn += (turn - seat.legs_turn) * share;
    seat.lean += ((goes ? std::clamp(up, -kMostLean, kMostLean) : 0) - seat.lean) * share;
    if (goes) {
        kernel::CallGuest(ctx, kAim, {object, 0, game::Bits(1000.0f), game::Bits(0.2f), 0, 5});
        return;
    }
    Put(target, b.at[0] + std::sin(b.yaw) * std::cos(up) * kAway, b.at[1] + kEyes - b.crouch + std::sin(up) * kAway,
        b.at[2] + std::cos(b.yaw) * std::cos(up) * kAway);
    kernel::CallGuest(ctx, kAim, {object, target, game::Bits(1000.0f), game::Bits(0.2f), 0, 5});
}

// null when its player has left or not come yet
void PlacePuppet(X86Context& ctx, uint32_t object, Seat& seat, const lan::Body* b) {
    constexpr float kOutOfSight = 400;  // metres up
    seat.crouch = 0;
    if (!b || !b->alive) {
        G<float>(object + kPosition + 4) = kOutOfSight;
        return;
    }
    Put(object + kPosition, b->at[0], b->at[1], b->at[2]);
    G<float>(object + kYaw) = b->yaw;
    if (b->posture) return;  // a computer player's own moves
    seat.crouch = b->crouch;
    Look(ctx, object, seat, *b);
}

void MovePuppet(X86Context& ctx, uint32_t object, int slot, void (*update)(X86Context&, uint8_t*), uint8_t* base) {
    constexpr int64_t kEarlier = 100;  // ms
    constexpr float kSettle = 120;     // ms the smoothed speed takes to get most of the way to the bodies'
    constexpr uint64_t kGap = 500;     // ms after which it starts again
    Seat& seat = SeatOf(slot);
    uint16_t key = lan::Key(seat.who);
    uint32_t data = R32(object + kData);
    bool alive = data && G<float>(data + kHealth) > 0;
    lan::Body now, before;
    bool there = (lan::Hosting() || lan::Connected()) && !lan::HasLeft(seat.who.peer) && lan::Where(key, 0, now);
    SendHits(object, slot);
    float car[3] = {};  // how fast the one it rides in goes: it stands in it, and does not walk
    const bool rides = there && game::RidesCar(now.at, car);
    if (there && alive && now.alive) {
        float ahead = 0, aside = 0;
        if (lan::Where(key, kEarlier, before)) {
            float x = (now.at[0] - before.at[0]) * 1000 / kEarlier - car[0], z = (now.at[2] - before.at[2]) * 1000 / kEarlier - car[2];
            ahead = x * std::sin(now.yaw) + z * std::cos(now.yaw);
            aside = x * std::cos(now.yaw) - z * std::sin(now.yaw);
        }
        uint64_t ms = GetTickCount64();
        float share = ms - seat.moved > kGap ? 1 : 1 - std::exp(-float(ms - seat.moved) / kSettle);
        seat.ahead += (ahead - seat.ahead) * share;
        seat.aside += (aside - seat.aside) * share;
        if (ms - seat.moved > kGap) seat.gait = 0;
        seat.moved = ms;
        Aside(ctx, [&] {
            TakeWeapon(ctx, seat, object, data, now.weapon);
            Walk(ctx, object, data, now.posture, seat, ms);
        });
    }
    if (!alive) seat.weapon = -1, seat.legs_turn = seat.lean = 0;
    update(ctx, base);
    // the car has gone on since the player was there
    if (rides)
        for (int i = 0; i < 3; i++) now.at[i] += car[i] * float(lan::Behind(key)) / 1000;
    if (alive) Aside(ctx, [&] { PlacePuppet(ctx, object, seat, there ? &now : nullptr); });
    float hook[3];
    const bool out = there && alive && now.alive && lan::HookOf(key, hook);
    Aside(ctx, [&] { game::ShareRope(ctx, object, out ? hook : nullptr); });
}

// ---- the session ----

// the map as the menus name it
std::string MapName(X86Context& ctx) {
    constexpr uint32_t kRow = 0x7CF70, kMaps = 0x17C6A0, kMapCount = 8, kText = 0x6D460, kRowText = 4;
    std::string name;
    if (const uint32_t own = game::PcMapTold() & lan::kOwnMap ? game::PcMapText(game::PcMapOf(game::PcMapNumber()).name) : 0)
        return std::string(&G<char>(own), strnlen(&G<char>(own), 31));
    Aside(ctx, [&] {
        uint32_t row = kernel::CallGuest(ctx, kRow, {kMaps, R32(kMap), kMapCount});
        uint32_t text = row ? kernel::CallGuest(ctx, kText, {R32(row + kRowText), 0}) : 0;
        if (text) name.assign(&G<char>(text), strnlen(&G<char>(text), 31));
    });
    return name;
}

// everything can be chosen while a session is on, as each copy has unlocked something else; the codename keeps its own
constexpr uint32_t kAllUnlocked = 0x25D79E, kTables = 0x17C580, kTablesEnd = 0x17CB98, kRowSize = 0x18, kRowUnlocked = 0x10;
std::map<uint32_t, uint8_t> g_own_unlocks;

void PutUnlocks(bool own) {
    for (const auto& [at, value] : g_own_unlocks) G<uint8_t>(at) = own ? value : 1;
}

void Unlock(bool on) {
    if (!on) {
        PutUnlocks(true);
        return g_own_unlocks.clear();
    }
    if (g_own_unlocks.empty()) {
        g_own_unlocks[kAllUnlocked] = 1;
        for (uint32_t row = kTables; row < kTablesEnd; row += kRowSize) g_own_unlocks[row + kRowUnlocked] = 1;
    }
    for (auto& [at, value] : g_own_unlocks)  // the first time, or a codename loaded meanwhile
        if (G<uint8_t>(at) != 1) value = G<uint8_t>(at);
    PutUnlocks(false);
}

constexpr float kOver = 1;  // the limit once it is, and more played

// how the match ended for the host, as lan::Scores::over has it: every copy's match ends with the host's, and only then
constexpr uint8_t kOverByPoints = 1, kOverByTime = 2;
uint8_t g_over = 0;
int64_t g_host_lost = 0;  // a guest's: since when nothing is heard of the host
bool g_without_host = false;

void ShareScores();

void EndMatch() {
    if (lan::Hosting()) {
        lan::Scores scores{};
        lan::HostScores(scores);
        if (!scores.over) scores.over = kOverByPoints;  // left from the pause menu
        lan::SetScores(scores);
        lan::SetMatchTime(2 * kOver, kOver);
    } else if (lan::On()) {
        ShareScores();  // for the results
    }
    g_over = 0;
    g_host_lost = 0;
    g_without_host = false;
    g_on = g_playing = false;
    g_last_seats = std::exchange(g_seats, {});
    g_pending.clear();
    g_hitters = {};
    ForgetThings();
    game::ForgetLanVehicles();
    if (g_own_setup) {
        std::memcpy(&G<uint8_t>(kBotRecords), g_own_setup->bots.data(), kSetupSize);
        G<uint8_t>(kSetupCount) = g_own_setup->count;
        W32(kBots, g_own_setup->count);
    }
    g_own_setup.reset();
    game::GiveMatchWeapons(nullptr);
    game::SeedRandomWeapons(0);
    LOGR("lan: the match is over");
}

// What a mode counts besides kills is counted in each copy too, ground held and dishes owned (whose state is the host's,
// see the modes' things), and can differ a little in time: the host's count goes for all.
// Kills and deaths, and Arena's points, are counted by each copy as the deaths are told, so a copy is a moment ahead or
// behind; but one that missed a death stayed wrong to the end. What stays apart by the same for kApartFor is put right.
struct Apart {
    int gap = 0;
    int64_t since = 0;
};
int Correct(Apart& apart, int here, int hosts) {
    if (g_over) return hosts;  // the results are the host's
    constexpr int64_t kApartFor = 2000;  // ms
    if (const int gap = hosts - here; gap != apart.gap) apart = {gap, lan::Clock()};
    else if (gap && lan::Clock() - apart.since > kApartFor) {
        apart = {};
        return hosts;
    }
    return here;
}

void ShareScores() {
    static std::array<std::array<Apart, 3>, kSlots> apart;
    static std::array<Apart, 2> teams_apart;
    constexpr uint32_t kArena = 1;
    const bool rounds = game::RoundModeOn();  // their points for a round, and the rounds themselves, are the host's
    const bool by_deaths = !rounds && ((R32(kMode) == kArena && !game::GunGame()) || R32(kMode) == kTeamArena);  // told one by one
    lan::Scores scores{};
    if (HostMovedOn() || (!lan::Hosting() && !lan::HostScores(scores))) return;
    if (lan::Hosting()) scores.over = g_over;
    else g_over = g_without_host && !scores.over ? kOverByTime : scores.over;
    auto share = [&](uint32_t here, float& hosts, Apart& by) {
        if (lan::Hosting()) hosts = G<float>(here);
        else if (!by_deaths) G<float>(here) = hosts;
        else if (int now = int(G<float>(here)), right = Correct(by, now, int(hosts)); right != now) G<float>(here) = float(right);
    };
    for (uint32_t t = 0; t < 2; t++) share(kTeamScores + t * 4, scores.team[t], teams_apart[t]);
    const std::vector<lan::Player> players = lan::LastMatch().players;
    for (size_t i = 0; i < std::min(players.size(), std::size(scores.player)); i++)
    {
        const int slot = SlotOf(players[i].peer, players[i].local);
        if (lan::Hosting()) scores.kills[i] = scores.deaths[i] = lan::kNotCounted;
        if (slot < 0) continue;
        const uint32_t own = ScoreOf(slot);
        auto& by = apart[size_t(slot)];
        share(own + kScore, scores.player[i], by[0]);
        if (lan::Hosting()) {
            scores.kills[i] = int16_t(R32(own + kKills));
            scores.deaths[i] = int16_t(R32(own + kDeaths));
            continue;
        }
        if (scores.kills[i] == lan::kNotCounted) continue;
        const int kills = int(R32(own + kKills)), deaths = int(R32(own + kDeaths));
        const int kills_now = Correct(by[1], kills, scores.kills[i]), deaths_now = Correct(by[2], deaths, scores.deaths[i]);
        if (kills_now == kills && deaths_now == deaths) continue;
        LOGR("lan: %u:%u put right as the host has it, kills %d to %d, deaths %d to %d", players[i].peer, players[i].local,
             kills, kills_now, deaths, deaths_now);
        W32(own + kKills, uint32_t(kills_now));
        W32(own + kDeaths, uint32_t(deaths_now));
        g_deaths_told[size_t(slot)] = uint32_t(deaths_now);
    }
    if (rounds) {  // the slots by the players' order, which is everyone's
        const size_t count = std::min(players.size(), size_t(32));
        game::RoundShare share = lan::Hosting() ? game::HostRoundShare() : game::RoundShare{};
        if (lan::Hosting()) {
            scores.round = share.round;
            scores.phase = share.phase;
            scores.why = share.why;
            scores.why_player = lan::kNobody;
            const game::BombShare& bomb = share.bomb;
            scores.bomb_is = uint8_t(bomb.is), scores.bomb_act = bomb.act, scores.bomb_part = bomb.part, scores.bomb_site = bomb.site;
            scores.bomb_winner = bomb.winner, scores.bomb_quick = bomb.quick, scores.bomb_left = bomb.left, scores.bomb_turn = bomb.turn;
            scores.bomb_carrier = scores.bomb_actor = lan::kNobody;
            std::copy_n(bomb.at.data(), 3, scores.bomb_at);
        } else {
            share = {scores.round, scores.phase, scores.why, -1, {}, {}, {}};
            game::BombShare& bomb = share.bomb;
            bomb.is = game::BombIs(scores.bomb_is), bomb.act = scores.bomb_act, bomb.part = scores.bomb_part, bomb.site = scores.bomb_site;
            bomb.winner = scores.bomb_winner, bomb.quick = scores.bomb_quick != 0, bomb.left = scores.bomb_left, bomb.turn = scores.bomb_turn;
            std::copy_n(scores.bomb_at, 3, bomb.at.data());
        }
        for (size_t i = 0; i < count; i++) {
            int slot = SlotOf(players[i].peer, players[i].local);
            if (slot < 0) continue;
            if (lan::Hosting()) {
                scores.infected |= uint32_t(share.infected[size_t(slot)]) << i;
                scores.out |= uint32_t(share.out[size_t(slot)]) << i;
                if (share.why_slot == slot) scores.why_player = uint8_t(i);
                if (share.bomb.carrier == slot) scores.bomb_carrier = uint8_t(i);
                if (share.bomb.actor == slot) scores.bomb_actor = uint8_t(i);
            } else {
                share.infected[size_t(slot)] = scores.infected >> i & 1;
                share.out[size_t(slot)] = scores.out >> i & 1;
                if (scores.why_player == i) share.why_slot = int8_t(slot);
                if (scores.bomb_carrier == i) share.bomb.carrier = int8_t(slot);
                if (scores.bomb_actor == i) share.bomb.actor = int8_t(slot);
            }
        }
        if (!lan::Hosting()) game::TakeRoundShare(share);
    }
    if (lan::Hosting()) lan::SetScores(scores);
}

// a guest's match ends with the host's, and keeps to its clock
void KeepClock() {
    constexpr float kApart = 0.5f;  // seconds
    constexpr uint32_t kByTime = 2;
    const uint32_t step = R32(kMatchStep);
    const bool ended = step != 0;
    if (lan::Hosting()) {
        if (ended && step != kTargetDown && !g_over) {
            g_over = step == kByTime ? kOverByTime : kOverByPoints;
            LOGR("lan: our match has ended, step %u", step);
        }
        return lan::SetMatchTime(G<float>(kPlayed), G<float>(kLimit));
    }
    constexpr int64_t kLostFor = 5000;  // ms
    if (lan::Connected()) g_host_lost = 0;
    else if (!g_host_lost) g_host_lost = lan::Clock();
    if (g_host_lost && !g_without_host && lan::Clock() - g_host_lost > kLostFor) {
        LOGR("lan: the host is gone, so the match ends");
        g_without_host = true;
        if (!g_over) g_over = kOverByTime;
    }
    const bool moved_on = HostMovedOn();
    if (moved_on && !g_over) g_over = kOverByTime;
    if (g_over && !ended) {
        LOGR("lan: the host's match has ended");
        W32(kMatchStep, g_over);  // the game's own steps of the same numbers
        return;
    }
    float played, limit;
    if (ended || moved_on || !lan::MatchTime(played, limit)) return;
    G<float>(kLimit) = limit;
    if (std::abs(G<float>(kPlayed) - played) > kApart) G<float>(kPlayed) = played;
}

// The host's options go over the game's own, which takes them for what its menus can set.
// whether a guest can play by them; one row out of its range stays as it is here, rather than keep the guest out
bool SoundOptions(uint8_t (&options)[lan::kOptionsSize]) {
    constexpr uint32_t kMapLevels = 0x17C6AC, kModeIds = 0x17C7B4, kRowStep = 0x18, kOwnMaps = 8, kModes = 13;
    constexpr uint32_t kScoreLimit = 0x260034, kTimeLimit = 0x260038, kWeaponSet = 0x26004C;
    constexpr uint32_t kMostScore = 120, kMostTime = 3600, kMostWeaponSet = 10, kMostChoice = 10, kNoLimit = 0xFFFFFFFF;
    auto given = [&](uint32_t at) {
        uint32_t value;
        std::memcpy(&value, options + (at - kOptions), sizeof value);
        return value;
    };
    auto listed = [&](uint32_t rows, uint32_t count, uint32_t value) {
        for (uint32_t i = 0; i < count; i++)
            if (R32(rows + i * kRowStep) == value) return value != 0;
        return false;
    };
    if (!listed(kMapLevels, kOwnMaps, given(kMap)) || !listed(kModeIds, kModes, given(kMode))) return false;
    for (uint32_t at = kOptions; at < kOptions + lan::kOptionsSize; at += 4) {
        uint32_t value = given(at);
        if (at == kMap || at == kMode || at == kHumans || at == kBots) continue;
        bool limit = at == kScoreLimit || at == kTimeLimit;
        uint32_t most = at == kScoreLimit ? kMostScore : at == kTimeLimit ? kMostTime : at == kWeaponSet ? kMostWeaponSet : kMostChoice;
        if (value <= most || (limit && value == kNoLimit)) continue;
        static uint32_t last = 0;
        if (std::exchange(last, at ^ value) != (at ^ value)) LOGR("lan: the host's option %X is %u, ours stays: %u", at, value, R32(at));
        value = R32(at);
        std::memcpy(options + (at - kOptions), &value, sizeof value);
    }
    return true;
}

// a guest's own match as it was chosen before the host's went over it
std::optional<lan::Rules> g_own_rules;

void LeaveSession() {
    if (g_on) EndMatch();
    if (g_own_rules) {
        const uint32_t humans = R32(kHumans), bots = R32(kBots);
        std::memcpy(&G<uint8_t>(kOptions), g_own_rules->options, sizeof g_own_rules->options);
        W32(kHumans, humans);
        W32(kBots, bots);
        game::SetMatchWeaponSet(g_own_rules->weapon_set);
        const uint32_t guns = g_own_rules->gun_game;  // as TakeLanRules reads it
        game::SetSharpshooterTurn(g_own_rules->turn);
        game::SetGunGame(guns >= 1 && guns <= 3);
        game::SetSharpshooter(guns >= 4);
        game::SetGunGameGuns(guns ? game::GunGameSet((guns - 1) % 3) : game::GunGameSet::Nightfire);
        game::SetRoundMode(game::RoundMode(g_own_rules->round_mode));
        game::SetPcMapNumber(g_own_rules->pc_map);
        g_own_rules.reset();
    }
    Unlock(false);
    game::SetMatchRadar(std::nullopt);
    game::SetMatchAutoSwitch(std::nullopt);
    game::SetMatchSupplies(std::nullopt);
    game::SetMatchLoadoutRules(std::nullopt);
}

}  // namespace

void game::SetLanTeam(uint8_t local, uint8_t team) {
    if (local >= kFirstBot) {
        uint32_t i = local - kFirstBot;
        if (i < std::min<uint32_t>(G<uint8_t>(kSetupCount), kMostBots)) game::bots::PutOnSide(int(i), team == 1);
        return;
    }
    uint8_t n = 0;
    for (uint32_t i = 0; i < kFirstBot; i++) {
        uint32_t record = kJoined + i * kJoinSize;
        if (G<uint8_t>(record) && n++ == local) return W32(record + kJoinTeam, team == 1);
    }
}

bool game::LanMatchOn() { return g_on; }
bool game::LanHostBack() { return lan::Guest() && g_match && (HostMovedOn() || lan::HostBack() == g_match); }
uint32_t game::LanPlayer(uint8_t peer, uint8_t local) {
    int slot = g_playing ? SlotOf(peer, local) : -1;
    return slot < 0 ? 0 : ObjectIn(slot);
}
void game::KillComputer(X86Context& ctx, uint32_t object) {
    Aside(ctx, [&] {
        uint32_t handle = Handle(ctx, object);
        if (!handle || G<float>(R32(handle + 4) + kHealth) <= 0) return;
        G<float>(R32(handle + 4) + kHealth) = 0;
        Dies(ctx, handle);
    });
}
bool game::LanPlaying() { return g_playing; }

bool game::LanWho(uint32_t object, uint8_t& peer, uint8_t& local) { return g_playing && WhoIs(SlotOf(object), peer, local); }

bool game::LanPuppet(uint32_t object) { return g_playing && Puppet(SlotOf(object)); }

uint16_t game::LanKeyOf(uint32_t character) { return g_playing ? KeyOfObject(character) : lan::kNoOne; }
uint32_t game::LanCharacter(uint16_t key) { return g_playing ? ObjectOfKey(key) : 0; }

bool game::LanPerson(int slot) {
    if (!g_named || slot < kFirstBot || slot >= kSlots) return false;
    const Seat& seat = (g_playing ? g_seats : g_last_seats)[size_t(slot - kFirstBot)];
    return seat.taken && seat.who.local < kFirstBot;
}

uint32_t game::LanOthers() {
    if (!g_named || g_playing) return 0;
    return uint32_t(std::ranges::count_if(g_last_seats, &Seat::taken));
}

bool game::LanWithoutHost() { return g_without_host; }

bool game::LanGone(int slot) {
    return Puppet(slot) && lan::HasLeft(SeatOf(slot).who.peer);
}

bool game::LanPoses(uint32_t object) {
    constexpr float kNone = 0.01f;
    const int slot = g_playing ? SlotOf(object) : -1;
    if (slot < kFirstBot) return false;
    const Seat& seat = SeatOf(slot);
    return std::abs(seat.legs_turn) > kNone || std::abs(seat.lean) > kNone;
}

void game::LanPose(uint32_t object, uint32_t instance, uint32_t parents) {
    constexpr uint32_t kHead = 5;
    constexpr float kPelvisShare = 0.7f, kWaistShare = 0.35f;
    if (!LanPoses(object)) return;
    const Seat& seat = SeatOf(SlotOf(object));
    const uint32_t world = R32(instance + bones::kWorld);
    // the bones from the pelvis up to the head, the waist the first after it
    uint32_t waist = kHead;
    for (uint32_t i = 0; i < bones::kBones && bones::Parent(parents, waist) != 0; i++) {
        waist = bones::Parent(parents, waist);
        if (waist >= bones::kBones) return;
    }
    auto place = [&](uint32_t bone) { return world + bone * bones::kMatrixSize; };
    const float yaw = G<float>(object + kYaw);
    const bones::V facing{std::sin(yaw), 0, std::cos(yaw)}, pelvis = bones::Load(place(0)).t;
    auto turned = [&](float by) { return bones::TurnAbout(facing, {std::sin(yaw + by), 0, std::cos(yaw + by)}, pelvis); };
    const bones::M legs = turned(seat.legs_turn), middle = turned(seat.legs_turn * kPelvisShare), belly = turned(seat.legs_turn * kWaistShare);
    const bones::M lean = bones::TurnAbout(facing, facing * std::cos(seat.lean) + bones::kUp * std::sin(seat.lean),
                                           bones::Load(place(waist)).t);
    for (uint32_t bone = 0; bone < bones::kBones; bone++) {
        bool upper = bone == waist;
        for (uint32_t up = bone, i = 0; !upper && up < bones::kBones && up && i < bones::kBones; i++) {
            up = bones::Parent(parents, up);
            upper = up == waist;
        }
        const bones::M was = bones::Load(place(bone));
        bones::Store(place(bone), bones::Then(was, !bone ? middle : bone == waist ? bones::Then(belly, lean) : upper ? lean : legs));
    }
}

bool game::LanBackwards(uint32_t object) {
    const int slot = g_playing ? SlotOf(object) : -1;
    return slot >= kFirstBot && SeatOf(slot).backwards;
}

float game::LanLean(uint32_t object) {
    const int slot = g_playing ? SlotOf(object) : -1;
    return slot >= kFirstBot ? SeatOf(slot).lean : 0;
}

float game::LanCrouch(uint32_t object) {
    int slot = g_playing ? SlotOf(object) : -1;
    return slot >= kFirstBot ? SeatOf(slot).crouch : 0;
}

bool game::LanMayShoot(uint32_t shooter) { return g_replaying || !LanPuppet(shooter); }

void game::LanShot(const LanRound& r) {
    if (!g_playing || g_replaying || !r.origin || !r.direction) return;
    lan::Event shot{};
    shot.kind = lan::Kind::Shot;
    shot.victim_peer = shot.victim_local = lan::kNobody;
    int slot = SlotOf(r.shooter);
    if (Puppet(slot) || !WhoIs(slot, shot.by_peer, shot.by_local)) return;
    shot.weapon = WeaponOf(r.record);
    uint16_t sound = uint16_t(r.sound);
    std::memcpy(shot.data, &G<uint8_t>(r.origin), 12);
    std::memcpy(shot.data + 12, &G<uint8_t>(r.direction), 12);
    std::memcpy(shot.data + 24, &sound, sizeof sound);
    lan::Send(shot);
}

bool game::LanMayHurt(uint32_t character, uint32_t round) {
    if (!g_playing) return true;
    if (LanPuppet(character)) return false;
    if (!round || G<uint8_t>(round + kType) != kRoundType || IsStandIn(round)) return true;
    uint32_t data = R32(round + kData);
    return !data || !LanPuppet(R32(data + kShooter));  // one made again here: its hit comes from the network
}

lan::Rules game::LanRules() {
    lan::Rules rules{};
    std::memcpy(rules.options, &G<uint8_t>(kOptions), sizeof rules.options);
    rules.pc_map = PcMapTold();
    rules.weapon_set = MatchWeaponSet();
    rules.radar = uint32_t(OwnMatchRadar());
    rules.auto_switch = OwnMatchAutoSwitch();
    rules.supplies = uint32_t(OwnMatchSupplies());
    rules.gun_game = GunGame() ? 1 + uint32_t(GunGameGuns()) : Sharpshooter() ? 4 + uint32_t(GunGameGuns()) : 0;
    rules.turn = SharpshooterTurn();
    rules.round_mode = uint32_t(RoundModeOn() ? ChosenRoundMode() : RoundMode::None);
    rules.pc_content = PcContent();
    LoadoutRules loadouts = OwnLoadoutRules();
    rules.map_weapons = loadouts.map_weapons;
    rules.loadouts_on = loadouts.on;
    rules.loadout_count = uint32_t(std::min(loadouts.loadouts.size(), kMostLoadouts));
    for (size_t i = 0; i < rules.loadout_count; i++) {
        rules.loadouts[i * 2] = loadouts.loadouts[i].first;
        rules.loadouts[i * 2 + 1] = loadouts.loadouts[i].second;
    }
    return rules;
}

static bool TakeRules(lan::Rules rules) {
    using namespace game;
    if (!SoundOptions(rules.options)) return false;
    for (uint32_t weapon : rules.weapons)
        if (weapon > kLastWeapon && weapon - kPcGun >= kAllGuns && weapon != kRandomize) return false;
    for (uint32_t weapon : rules.loadouts)
        if (weapon > kLastWeapon && weapon - kPcGun >= kAllGuns && weapon != kRandomize) return false;
    if (rules.loadout_count < 1 || rules.loadout_count > kMostLoadouts) return false;
    if (lan::Guest() && !g_own_rules) {
        g_own_rules = LanRules();
        g_own_rules->pc_map = PcMapNumber();
    }
    uint32_t humans = R32(kHumans), bots = R32(kBots);
    std::memcpy(&G<uint8_t>(kOptions), rules.options, sizeof rules.options);
    W32(kHumans, humans);
    W32(kBots, bots);
    SetMatchWeaponSet(rules.weapon_set);
    // a mode this version does not know shows everyone, as Gunfire does to those before it
    SetMatchRadar(rules.radar <= uint32_t(RadarMode::Gunfire) ? RadarMode(rules.radar) : RadarMode::On);
    SetMatchAutoSwitch(rules.auto_switch != 0);
    SetMatchSupplies(rules.supplies <= uint32_t(Supplies::Both) ? Supplies(rules.supplies) : Supplies::Armor);
    if (rules.gun_game > 6) return false;
    if (!lan::Hosting()) SetSharpshooterTurn(rules.turn);
    SetGunGame(rules.gun_game >= 1 && rules.gun_game <= 3);
    SetSharpshooter(rules.gun_game >= 4);
    if (!lan::Hosting()) SetGunGameGuns(rules.gun_game ? GunGameSet((rules.gun_game - 1) % 3) : GunGameSet::Nightfire);
    SetRoundMode(rules.round_mode <= uint32_t(RoundMode::Bomb) ? RoundMode(rules.round_mode) : RoundMode::None);
    LoadoutRules loadouts{rules.loadouts_on != 0, rules.map_weapons != 0, {}};
    for (size_t i = 0; i < rules.loadout_count; i++) loadouts.loadouts.push_back({rules.loadouts[i * 2], rules.loadouts[i * 2 + 1]});
    if (!lan::Hosting()) SetMatchLoadoutRules(loadouts);  // the host's own stay as its page has them
    return SetPcMapNumber(rules.pc_map);
}

bool game::TakeLanRules(const lan::Rules& rules) {
    const bool taken = TakeRules(rules);
    static bool last = true;
    if (std::exchange(last, taken) && !taken) {
        std::string options;
        for (uint32_t i = 0; i < lan::kOptionsSize; i += 4) {
            uint32_t value;
            std::memcpy(&value, rules.options + i, sizeof value);
            options += std::to_string(value) + ' ';
        }
        LOGR("lan: the host's rules are not taken: map %u (%s), content %X, here %X, options %s", rules.pc_map,
             PcMapHere(rules.pc_map) ? "here" : "not here", rules.pc_content, PcContentHere(), options.c_str());
    }
    return taken;
}

void game::ShowLanBots(const std::vector<lan::Player>& players) {
    std::vector<lan::Player> bots;
    for (const lan::Player& p : players)
        if (p.local >= kFirstBot && bots.size() < kMostBots) bots.push_back(p);
    WriteBots(bots);
}

void game::SetUpLanMatch(const lan::Match& match) {
    if (lan::Hosting() && !g_own_setup) {
        g_own_setup.emplace().count = G<uint8_t>(kSetupCount);
        std::memcpy(g_own_setup->bots.data(), &G<uint8_t>(kBotRecords), kSetupSize);
    }
    g_seats = {};
    size_t next = 0;
    for (const lan::Player& p : match.players) {
        bool own = p.peer == lan::Me() && p.local < kFirstBot;
        if (!own && next < g_seats.size()) g_seats[next++] = {true, p};
        lan::Forget(lan::Key(p));
    }
    WriteBots(Seated());
    GiveMatchWeapons(&match.rules.weapons);
    SeedRandomWeapons(match.rules.random_seed);
    g_on = true;
    g_playing = false;
    g_match = match.number;
    LOGR("lan: match %u, %zu besides our own", match.number, next);
}

// The codename as the main menu and the Codename page have it loaded. The multiplayer pages load a profile of their own
// into the same place (0x880A0: Default, or Player and a number), so it is taken only while those two pages show.
// In 0x17D550: 0 New Codename, 1 Default, from 2 the saved ones (the game's own names come from 0x17D558 from 2 as well).
static std::string g_own_codename;
namespace game {
// common/achievements.h's, whose names meet this file's
std::string LastCodename();
void NoteCodename(const std::string& name);
}

std::string game::Codename() {
    // 0 New Codename, 1 Default, then the saved codenames; kNone for none
    constexpr uint32_t kDefault = 1, kFirstSaved = 2, kNone = 0x3E7;
    constexpr uint32_t kRecord = 0x25F1D0, kRecordPage = 0x1BC, kPageId = 0x18;
    constexpr uint32_t kMainMenu = 0x40000002, kCodenamePage = 0x4000001D, kCodenameList = 0x40000025, kDifficulty = 0x40000023;
    constexpr uint32_t kJoinGame = 0x40000019;
    uint32_t page = R32(kRecord + kRecordPage);
    uint32_t id = page ? R32(page + kPageId) : 0;
    bool menus = R32(kLevel) == kMenusLevel;
    uint32_t slot = R32(kCodenameLoaded);
    const char* loaded = &G<char>(kCodename);
    bool saved = slot >= kFirstSaved && slot < kNone && *loaded;
    std::string name = saved ? std::string(loaded, strnlen(loaded, kNameSize - 1)) : std::string();
    // Player 1's box on the Join Game page loads the profile it shows: one of their own saved codenames is theirs
    // there, Default or New none, which leaves them the codename picked before.
    static std::string box;
    if (menus && id == kJoinGame) box = name;
    // A codename picked from the list goes on to the difficulty, so it is taken there as well. Default is none: the
    // game's own name, "Player 1", stays. The main menu has the profile last loaded, which after a match is the one the
    // multiplayer pages loaded, Default for a box left on it, so there it counts only until a match is played and
    // again once a codename is picked on those pages.
    static bool played = false, none = false;
    constexpr uint32_t kMultiplayer = 0x260018;
    if (R32(kMultiplayer) && R32(kLevel) && !menus) played = true;
    bool pick_page = id == kCodenamePage || id == kCodenameList || id == kDifficulty;
    if (menus && pick_page) played = false, box.clear();
    bool own_page = pick_page || (id == kMainMenu && !played);
    if (menus && own_page && saved) {
        g_own_codename = name;
        none = false;
        game::NoteCodename(g_own_codename);
    }
    if (menus && own_page && slot == kDefault) none = true;
    if (!box.empty()) return box;
    if (none) return {};
    // none picked yet this session: the one picked last, as the game itself loads none before
    if (g_own_codename.empty()) g_own_codename = game::LastCodename();
    return g_own_codename;
}

// The first of this PC's people is the one the codename is loaded for. With none it is the game's own "Player 1", in
// the game's language: the game names them so before its texts are loaded, "(null) 1", and a codename put there
// before stays.
void game::NameFirstPlayer(X86Context& ctx) {
    constexpr uint32_t kStringText = 0x6D460, kPlayer = 0x1C3;  // (string id, 0, 0): its text
    std::string name = Codename();
    if (name.empty()) {
        uint32_t text = 0;
        Aside(ctx, [&] { text = kernel::CallGuest(ctx, kStringText, {kPlayer, 0, 0}); });
        if (!text || !G<char>(text)) return;
        name = std::string(&G<char>(text), strnlen(&G<char>(text), kNameSize - 3)) + " 1";
    }
    const char* first = &G<char>(kNames);
    if (name != std::string(first, strnlen(first, kNameSize))) SetName(0, name.c_str());
}

void game::LanFrame(X86Context& ctx) {
    ShowCodenameLater(ctx);
    chat::Frame(input::KeyboardPlayer());
    static bool was_on = false;
    if (was_on && !lan::On()) LeaveSession();
    if (!was_on && lan::On()) LookAtOwnMaps();
    if (!was_on && lan::Hosting() && PcMapNumber() >= kRetroOwnMapNumber) SetPcMap("");  // from a match before: asks for it only when chosen
    was_on = lan::On();
    if (!was_on) return;
    lan::SetContent(PcContentHere(), OwnMapsTold());
    Unlock(true);
    bool menus = R32(kLevel) == kMenusLevel;
    if (g_playing && menus) EndMatch();
    TakeEvents(ctx);
    TellBodies();
    if (g_playing) {
        TellDeaths();
        KeepClock();
        ShareScores();  // to the end and past it: the last points are those that end it
        if ((!R32(kMatchStep) || R32(kMatchStep) == kTargetDown) && !HostMovedOn()) ShareThings();  // and a target's end, which ends its round
        if (!HostMovedOn()) SharePcMapDoors(ctx), ShareBreaks(ctx);
        for (uint32_t thing : std::exchange(g_rooms, {}))  // its room, for where it was put
            if (ThingIndex(thing) >= 0) Aside(ctx, [&] { kernel::CallGuest(ctx, kFindRoom, {thing, 0, R32(kRooms)}); });
        if (HostMovedOn()) ForgetLanVehicles();
        else Aside(ctx, [&] { ShareVehicles(ctx); });
    } else if (!g_on && menus) {
        KeepToPcContent();
        KeepMapList(ctx);
        TakeHostTeams();
        lan::SetPlayers(OwnPlayers(ctx));
        if (lan::Hosting()) lan::SetRules(LanRules(), MapName(ctx));
    }
}

// A guest's own count or clock may be a moment ahead, or wrong: its match goes on until the host's is over, unless
// nothing is heard of that.
bool game::LanHoldsEnd() {
    constexpr int64_t kPatience = 6000;  // ms
    static int64_t since = 0, last = 0;
    if (!g_playing || lan::Hosting() || g_over) return false;
    const int64_t now = lan::Clock();
    if (now - last > 1000) since = now;
    last = now;
    return now - since < kPatience;
}

// The pause menu's records, 0x1D8 apart; START closes it, which it does no other menu.
constexpr uint32_t kMenus = 0x25F1D0, kMenuSize = 0x1D8, kMenuCount = 4;
constexpr uint32_t kMenuClose = 0x1C8, kMenuPort = 0x1CC, kMenuUp = 0x1D1, kStartKey = 0x1E;
constexpr uint32_t kActions = 0x1FE6E4, kActionStates = 0xF0, kActionBlock = 0x158, kActionCount = 0x28;  // by player

bool PauseUp(uint32_t menu) { return G<uint8_t>(menu + kMenuUp) && R32(menu + kMenuClose) == kStartKey; }

struct Held {
    std::array<uint8_t, kActionCount * 4> values;
    std::array<uint8_t, kActionCount> states;
};
std::array<std::optional<Held>, kFirstBot> g_held;

bool game::LanMenuHolds(int player) { return player >= 0 && player < int(g_held.size()) && g_held[size_t(player)].has_value(); }

game::LanMenuHold::LanMenuHold() {
    if (!g_playing || R32(kMatchStep)) return;
    for (uint32_t i = 0; i < kMenuCount; i++) {
        const uint32_t menu = kMenus + i * kMenuSize, player = G<uint16_t>(menu + kMenuPort);
        if (!PauseUp(menu) || player >= g_held.size() || g_held[player]) continue;
        Held& held = g_held[player].emplace();
        const uint32_t block = kActions + player * kActionBlock;
        std::memcpy(held.values.data(), &G<uint8_t>(block), held.values.size());
        std::memcpy(held.states.data(), &G<uint8_t>(block + kActionStates), held.states.size());
        std::memset(&G<uint8_t>(block), 0, held.values.size());
        std::memset(&G<uint8_t>(block + kActionStates), 0, held.states.size());
    }
}

game::LanMenuHold::~LanMenuHold() {
    for (uint32_t player = 0; player < g_held.size(); player++) {
        if (!g_held[player]) continue;
        const uint32_t block = kActions + player * kActionBlock;
        std::memcpy(&G<uint8_t>(block), g_held[player]->values.data(), g_held[player]->values.size());
        std::memcpy(&G<uint8_t>(block + kActionStates), g_held[player]->states.data(), g_held[player]->states.size());
        g_held[player].reset();
    }
}

uint32_t game::LanSeed() { return g_on ? lan::LastMatch().rules.random_seed : 0; }

// Everything is paused or goes on, cdecl (whether). A match over the network goes on for the others, and one that stood
// still here lost what they did meanwhile, so the pause menu, or the message about a controller that is gone, only comes
// up over it. The match's end does pause it, and puts away a pause menu that is still open.
X86_EXTERN_FUNC(__imp__sub_0006AF70);
X86_FUNC(sub_0006AF70) {
    constexpr uint32_t kByMenu[] = {0x948E0, 0x94A8C, 0xAD58C}, kByEnd[] = {0x9C519, 0x9C551}, kCloseMenu = 0x942B0;
    const uint32_t from = R32(ctx.esp);
    const bool pauses = G<uint8_t>(ctx.esp + 4) != 0;
    if (g_playing && pauses && std::ranges::find(kByMenu, from) != std::end(kByMenu)) {
        LOGR("lan: the match goes on behind the menu");
        return kernel::Return(ctx, 0, 0);
    }
    if (g_on && pauses && std::ranges::find(kByEnd, from) != std::end(kByEnd))
        for (uint32_t i = 0; i < kMenuCount; i++)
            if (PauseUp(kMenus + i * kMenuSize)) Aside(ctx, [&] { kernel::CallGuest(ctx, kCloseMenu, {i}); });
    __imp__sub_0006AF70(ctx, base);
}

// cdecl (object, ...): counts a death. The game leaves the killer of the death before where nobody did it, and none where
// it was the dead one's own doing, which costs it a kill. A puppet's is counted as its own copy tells it (CountDeath).
X86_EXTERN_FUNC(__imp__sub_000A1FC0);
X86_FUNC(sub_000A1FC0) {
    game::GunGameCount count;
    int slot = g_playing ? SlotOf(R32(ctx.esp + 4)) : -1;
    if (slot < 0) {
        constexpr uint32_t kMultiplayerOn = 0x260018;
        // Bomb Defusal pays for kills by it
        if (const int s = R32(kMultiplayerOn) && game::BombDefusal() ? SlotOf(R32(ctx.esp + 4)) : -1; s >= 0) G<int16_t>(ScoreOf(s) + kKiller) = -1;
        return __imp__sub_000A1FC0(ctx, base);
    }
    if (Puppet(slot)) {
        std::array<uint8_t, kSlots * kSlotSize> before;
        std::memcpy(before.data(), &G<uint8_t>(kScores), before.size());
        const float teams[] = {G<float>(kTeamScores), G<float>(kTeamScores + 4)};
        __imp__sub_000A1FC0(ctx, base);
        auto back = [&](uint32_t field, size_t size) {
            for (uint32_t at = field; at < before.size(); at += kSlotSize) std::memcpy(&G<uint8_t>(kScores + at), &before[at], size);
        };
        for (uint32_t field : {kKills, kDeaths, kStreak}) back(field, 4);
        back(kKiller, 2);
        if (PointsForKills()) back(kScore, 4);
        if (R32(kMode) == kTeamArena)
            for (uint32_t t = 0; t < 2; t++) G<float>(kTeamScores + t * 4) = teams[t];
        return;
    }
    auto kills = [slot] { return int32_t(R32(ScoreOf(slot) + kKills)); };
    int32_t before = kills();
    G<int16_t>(ScoreOf(slot) + kKiller) = -1;
    __imp__sub_000A1FC0(ctx, base);
    g_own_doing[size_t(slot)] = kills() < before;
}

// A codename's save read, and with it the match options that were in it. The multiplayer pages read the codename in
// player 1's box again for each match, which put back the weapon set and the rules of before the last one: once a match
// was played they stay as they were chosen for it.
bool g_match_chosen = false;
constexpr uint32_t kInMultiplayer = 0x260018;
X86_EXTERN_FUNC(__imp__sub_00019DB0);
X86_FUNC(sub_00019DB0) {
    constexpr uint32_t kChosen[] = {0x260030, 0x260034, 0x260038, 0x26004C, 0x260050, 0x260054,
                                    0x260058, 0x26005C, 0x260060, 0x260064, 0x260068, 0x26006C};
    std::array<uint32_t, std::size(kChosen)> chosen;
    std::ranges::transform(kChosen, chosen.begin(), R32);
    __imp__sub_00019DB0(ctx, base);
    if (!g_match_chosen) return;
    if (chosen[3] != R32(kChosen[3])) LOGR("match: the weapon set %u stays, not the save's %u", chosen[3], R32(kChosen[3]));
    for (size_t i = 0; i < chosen.size(); i++) W32(kChosen[i], chosen[i]);
}

// This copy's own players on the teams the match began with. One changed just before the start was on one team here and
// on the other for everyone else: its hits were those of a friend, and its kills none.
void TakeOwnTeams() {
    if (!R32(0x260024)) return;
    for (const lan::Player& p : lan::LastMatch().players) {
        if (p.peer != lan::Me() || p.local >= kFirstBot) continue;
        uint32_t& team = G<uint32_t>(match_slots::kTeams + p.local * kSlotSize);
        const uint32_t right = p.team == 1;
        if (team != right) LOGR("lan: our player %u is on team %u, as the match has it", p.local, right);
        team = right;
    }
}

// a match is made, its level there
X86_EXTERN_FUNC(__imp__sub_000A25F0);
X86_FUNC(sub_000A25F0) {
    if (g_on) WriteBots(Seated()), TakeOwnTeams();
    if (R32(kInMultiplayer) && !lan::Guest()) g_match_chosen = true;
    game::NewMatchWeaponSets();
    __imp__sub_000A25F0(ctx, base);
    game::StartMatchStats();
    game::LoadFaces(ctx);
    g_named = g_on;
    if (!g_on) return NameBots(ctx);
    NameAll();
    game::ForgetLanVehicles();
    g_playing = true;
    LOGR("lan: the match is on");
}

// a bot's update, cdecl (object)
X86_EXTERN_FUNC(__imp__sub_00031530);
X86_FUNC(sub_00031530) {
    uint32_t object = R32(ctx.esp + 4);
    int slot = g_playing ? SlotOf(object) : -1;
    if (Puppet(slot)) return MovePuppet(ctx, object, slot, __imp__sub_00031530, base);
    game::KnifeRush(ctx, object);    // it runs at its enemy
    __imp__sub_00031530(ctx, base);
    game::KnifeBot(ctx, object);     // a knife's strike, as it would not make one
    game::KnifeLunged(ctx, object);  // a lunge carries it on
    if (slot >= kFirstBot) Aside(ctx, [&] { HurtBot(ctx, object, slot); });
}

// a bot picks whom to fight, cdecl (its data)
X86_EXTERN_FUNC(__imp__sub_00037C10);
X86_FUNC(sub_00037C10) {
    constexpr uint32_t kDropTarget = 0x37A10;  // (data, 0)
    uint32_t data = R32(ctx.esp + 4);
    if (!data || !game::LanPuppet(R32(data + kOwner))) return __imp__sub_00037C10(ctx, base);
    if (R32(data + kTarget)) Aside(ctx, [&] { kernel::CallGuest(ctx, kDropTarget, {data, 0}); });
    kernel::Return(ctx, 0, 0);
}

// a bot asks for a posture, cdecl (posture, five more, its object and data)
X86_EXTERN_FUNC(__imp__sub_000341C0);
X86_FUNC(sub_000341C0) {
    uint32_t pair = R32(ctx.esp + 0x1C);
    if (!g_own_posture && g_playing && pair && game::LanPuppet(R32(pair))) return kernel::Return(ctx, 0, 0);
    if (pair) W32(ctx.esp + 4, game::KnifeRushPosture(R32(pair), R32(ctx.esp + 4)));  // one with the knife runs
    __imp__sub_000341C0(ctx, base);
}

// a player moves and its list of hits is filled, which is gone through next, cdecl (object)
X86_EXTERN_FUNC(__imp__sub_000AB450);
X86_FUNC(sub_000AB450) {
    uint32_t object = R32(ctx.esp + 4);
    {
        game::SmoothHeight smooth(object, false);
        __imp__sub_000AB450(ctx, base);
    }
    if (!g_playing) return;
    int count = 0;
    for (uint32_t node = R32(object + kHitList); node && count < kMostHits; node = R32(node + kNextHit), count++)
        if (!game::LanMayHurt(object, R32(node + kHitRound))) W32(node + kDamage, 0);
    Aside(ctx, [&] {
        for (const Pending& hit : TakePending(object)) AddHit(ctx, object, hit);
    });
}

// what the results call a computer player, cdecl (character): those here are people
X86_EXTERN_FUNC(__imp__sub_0007EB90);
X86_FUNC(sub_0007EB90) {
    constexpr uint32_t kFromResults = 0x8BAC5;
    uint32_t slot = ctx.ebp;
    if (g_named && R32(ctx.esp) == kFromResults && slot < uint32_t(kSlots))
        return kernel::Return(ctx, kNames + slot * kSlotSize, 0);
    if (uint32_t name = game::PcFighterName(R32(ctx.esp + 4))) return kernel::Return(ctx, name, 0);
    __imp__sub_0007EB90(ctx, base);
}

// the codename is saved
X86_EXTERN_FUNC(__imp__sub_00019A10);
X86_FUNC(sub_00019A10) {
    PutUnlocks(true);
    __imp__sub_00019A10(ctx, base);
    PutUnlocks(false);
}

// who touches one of the modes' things, (eax the thing, cx a team or 2 for any, one to pass over, where to put its team);
// over the network the host's say goes (ShareThings)
X86_EXTERN_FUNC(__imp__sub_0009C880);
X86_FUNC(sub_0009C880) {
    const uint32_t thing = ctx.eax, except = R32(ctx.esp + 4), team_at = R32(ctx.esp + 8);
    const uint16_t team = uint16_t(ctx.ecx);
    const int index = g_playing && lan::On() ? ThingIndex(thing) : -1;
    const uint16_t team_before = team_at ? G<uint16_t>(team_at) : 0;
    __imp__sub_0009C880(ctx, base);
    if (index < 0 || !Driven(KindOf(thing))) return;
    uint32_t found = ctx.eax;
    if (lan::Hosting()) {
        if (!found) found = NetworkToucher(index, thing, team, except);
    } else {
        uint8_t peer, local;
        int slot = SlotOf(found);
        if (found && slot >= 0 && slot < kFirstBot && WhoIs(slot, peer, local) && g_touches.size() < lan::kMostThings)
            g_touches.push_back({peer, local, uint8_t(index)});
        found = HostsToucher(index, thing, team, except);
    }
    if (team_at) G<uint16_t>(team_at) = found ? uint16_t(TeamOf(found)) : team_before;
    ctx.eax = found;
}

// a flag's frame, (eax the flag, edi its data, a byte: its carrier died)
X86_EXTERN_FUNC(__imp__sub_0009F2C0);
X86_FUNC(sub_0009F2C0) {
    const uint32_t thing = ctx.eax, data = ctx.edi, drop = ctx.esp + 4;
    const int index = g_playing && lan::On() ? ThingIndex(thing) : -1;
    if (index < 0) return __imp__sub_0009F2C0(ctx, base);
    if (!lan::Hosting()) return GuestCarry(ctx, base, thing, data, index, drop, __imp__sub_0009F2C0);
    const bool carried = StateOf(thing) == kCarried && !G<uint8_t>(drop);
    __imp__sub_0009F2C0(ctx, base);
    if (carried && StateOf(thing) == kHome) LOGR("lan: thing %d brought home, %u times", index, ++TakenOf(index));
}

// Espionage's blueprint's, cdecl (data, a byte: its carrier died), the object in eax: on the host a puppet brings it to
// its place where its player has there, as puppets touch nothing
X86_EXTERN_FUNC(__imp__sub_000A19F0);
X86_FUNC(sub_000A19F0) {
    constexpr uint32_t kScore = 0xA0EC0;  // cdecl (thing, data, 0)
    const uint32_t thing = ctx.eax, data = R32(ctx.esp + 4), drop = ctx.esp + 8;
    const int index = g_playing && lan::On() ? ThingIndex(thing) : -1;
    if (index < 0) return __imp__sub_000A19F0(ctx, base);
    if (!lan::Hosting()) return GuestCarry(ctx, base, thing, data, index, drop, __imp__sub_000A19F0);
    const bool carried = StateOf(thing) == kCarried && !G<uint8_t>(drop);
    const uint32_t holder = R32(data + kThingHolder);
    __imp__sub_000A19F0(ctx, base);
    if (!carried || StateOf(thing) != kCarried || R32(data + kThingHolder) != holder || !Delivered(index, thing, holder)) return;
    LOGR("lan: thing %d brought to its place by slot %d there", index, SlotOf(holder));
    Aside(ctx, [&] { kernel::CallGuest(ctx, kScore, {thing, data, 0}); });
}

// one of GoldenEye's halves', cdecl (data, a byte: its carrier died), the object in eax: on a guest its strike starts only
// once the host's has, which the other half's team being no team holds back
X86_EXTERN_FUNC(__imp__sub_000A0370);
X86_FUNC(sub_000A0370) {
    const uint32_t thing = ctx.eax, data = R32(ctx.esp + 4), drop = ctx.esp + 8;
    const int index = g_playing && lan::Guest() ? ThingIndex(thing) : -1;
    if (index < 0) return __imp__sub_000A0370(ctx, base);
    const std::optional<lan::Thing>& host = g_host_things[size_t(index)];
    const bool strike = host && host->state == kStriking && g_struck && !g_struck_here;
    uint32_t other = R32(kHalves + (G<int16_t>(thing + kDestroyed) == 0 ? kModeRecord : 0));
    uint32_t other_data = other ? ThingData(other) : 0;
    const uint16_t team = other_data ? G<uint16_t>(other_data + kThingTeam) : 0;
    if (other_data && !strike) G<uint16_t>(other_data + kThingTeam) = 0xFFFF;
    g_striking = strike;
    GuestCarry(ctx, base, thing, data, index, drop, __imp__sub_000A0370);
    g_striking = false;
    if (other_data && G<uint16_t>(other_data + kThingTeam) == 0xFFFF) G<uint16_t>(other_data + kThingTeam) = team;
}

// whom a GoldenEye strike falls on, cdecl (team, one to pass over, a byte), at random: on a guest the host's
X86_EXTERN_FUNC(__imp__sub_0009C980);
X86_FUNC(sub_0009C980) {
    if (!g_striking || !g_struck) return __imp__sub_0009C980(ctx, base);
    LOGR("lan: the strike falls on slot %d as the host's", SlotOf(g_struck));
    g_struck_here = true;
    kernel::Return(ctx, g_struck, 0);
}

// a Demolition or Protection target's frame, (ax its team, ebx the object, its data): on a guest its health is the host's,
// and it ends as the host's did, blown up or held to the end of the time, and not before
X86_EXTERN_FUNC(__imp__sub_0009FF70);
X86_FUNC(sub_0009FF70) {
    constexpr int16_t kUnhurt = 32000;  // more than any shot takes in a frame
    const uint32_t thing = ctx.ebx;
    const int index = g_playing && lan::Guest() ? ThingIndex(thing) : -1;
    const std::optional<lan::Thing> host = index >= 0 ? g_host_things[size_t(index)] : std::nullopt;
    if (!host || !Target(host->kind) || G<int16_t>(thing + kDestroyed)) return __imp__sub_0009FF70(ctx, base);
    const float played = G<float>(kPlayed);  // past the limit, its code has it held to the end
    G<float>(kPlayed) = G<float>(kLimit) + (host->taken == kHeldOut ? 1.0f : 0.0f);
    G<int16_t>(thing + kThingState) = host->taken == kBlownUp ? 0 : kUnhurt;
    if (host->taken) LOGR("lan: thing %d ends as the host's (%u)", index, host->taken);
    __imp__sub_0009FF70(ctx, base);
    G<float>(kPlayed) = played;
    if (!G<int16_t>(thing + kDestroyed)) G<int16_t>(thing + kThingState) = host->state;
}

// a carried thing put at its carrier's hand, (eax the bone, ebx the carrier, esi the thing, its data): where a guest's flag
// is not to be brought home it is taken away from the base for the test that follows, and put back after
X86_EXTERN_FUNC(__imp__sub_0009C7E0);
X86_FUNC(sub_0009C7E0) {
    const uint32_t thing = ctx.esi;
    __imp__sub_0009C7E0(ctx, base);
    if (g_bring == Bring::Free || thing != g_bring_thing || KindOf(thing) != kFlagKind) return;
    for (uint32_t k = 0; k < 3; k++) g_carried_at[k] = G<float>(thing + kThingAt + k * 4);
    g_moved = true;
    constexpr float kAway = 10000;
    if (g_bring == Bring::Deny) {
        G<float>(thing + kThingAt + 4) += kAway;
        return;
    }
    uint16_t team = G<uint16_t>(ThingData(thing) + kThingTeam);  // the carrier's base is the other team's
    uint32_t home = R32(kBases + (team == 0 ? kModeRecord : 0));
    if (!home) return;
    for (uint32_t k = 0; k < 3; k++) G<float>(thing + kThingAt + k * 4) = G<float>(home + kThingAt + k * 4);
    G<float>(thing + kThingAt + 4) += G<float>(kOverBase);
}

bool game::LanMayScore(uint32_t thing) {
    const int index = g_playing && lan::On() ? ThingIndex(thing) : -1;
    if (index < 0) return true;
    if (lan::Hosting()) TakenOf(index)++;
    uint8_t peer, local;
    const int slot = SlotOf(R32(ThingData(thing) + kThingHolder));
    if (!lan::Hosting() && !g_may_score && KindOf(thing) == kBlueprintKind && slot >= 0 && slot < kFirstBot && WhoIs(slot, peer, local) &&
        g_touches.size() < lan::kMostThings)
        g_touches.push_back({peer, local, uint8_t(index | lan::kTouchDelivers)});  // the host's puppet brings it there
    return lan::Hosting() || g_may_score;
}

namespace {
constexpr uint32_t kSaveList = 0x2251B8, kSaveEntry = 0x20, kSaveCount = 0x17D544, kFirstSaved = 2, kMostSaved = 64;
constexpr uint32_t kWidgetMessage = 0x72630;  // (widget, message, a, b)
constexpr uint32_t kSelectRow = 0x1D;         // (index)

// the entry of the saved codename played last, else of the first saved; 0 for none
uint32_t OwnCodenameEntry() {
    std::string last = g_own_codename.empty() ? game::LastCodename() : g_own_codename;
    uint32_t count = std::min(R32(kSaveCount), kMostSaved), chosen = 0;
    for (uint32_t slot = kFirstSaved; slot < count; slot++) {
        const char* name = &G<char>(kSaveList + slot * kSaveEntry);
        std::string saved(name, strnlen(name, kSaveEntry));
        if (saved.empty()) continue;
        if (!chosen || saved == last) chosen = slot;
        if (saved == last) break;
    }
    return chosen;
}

void ShowEntry(X86Context& ctx, uint32_t widget, uint32_t message, uint32_t index, uint32_t entry, const char* when) {
    uint32_t eax = ctx.eax;
    kernel::CallGuest(ctx, kWidgetMessage, {widget, message, index, 0});
    ctx.eax = eax;
    LOGR("codename: list %08X %s, shows %s (row %u)", R32(widget + 0x18), when, &G<char>(kSaveList + entry * kSaveEntry), index);
}

// The codename pages pick their Default row themselves right after their list is filled or read, so their codename's
// row is picked on the next frame, while the same page shows
constexpr uint32_t kSetChoice = 0x2E;  // (row)
struct Later {
    uint32_t widget = 0, page = 0, row = 0, entry = 0;
    const char* when = "";
} g_later;

uint32_t PageShown() {
    constexpr uint32_t kRecord = 0x25F1D0, kRecordPage = 0x1BC, kPageId = 0x18;
    uint32_t page = R32(kRecord + kRecordPage);
    return page ? R32(page + kPageId) : 0;
}

void ShowLater(uint32_t widget, uint32_t row, uint32_t entry, const char* when) { g_later = {widget, PageShown(), row, entry, when}; }
}  // namespace

void game::ShowCodenameLater(X86Context& ctx) {
    Later later = std::exchange(g_later, Later{});
    if (!later.widget || PageShown() != later.page) return;
    ShowEntry(ctx, later.widget, kSetChoice, later.row, later.entry, later.when);
    ShowEntry(ctx, later.widget, kSelectRow, later.row, later.entry, later.when);
}

// A codename list filled (cdecl (widget), 0x754C0): Default (New Codename on NightFire's Select Codename page) first,
// then the saved codenames in their order, the game showing the first. It is filled as a player joins a Join Game box,
// and again on the codename pages after a codename is made or changed. With saved codenames, the one played last shows
// instead, else the first saved; in the Join Game boxes only for this PC's first player, whose codename it is.
X86_EXTERN_FUNC(__imp__sub_000754C0);
X86_FUNC(sub_000754C0) {
    constexpr uint32_t kWidgetSub = 0x20, kWidgetType = 0x7B;
    constexpr uint8_t kRows = 6, kChoiceRow = 9, kCarousel = 10;
    uint32_t widget = R32(ctx.esp + 4);
    __imp__sub_000754C0(ctx, base);
    if (!widget || G<uint8_t>(widget + kWidgetSub) != 0) return;
    uint8_t type = G<uint8_t>(widget + kWidgetType);
    if (type != kRows && type != kChoiceRow && type != kCarousel) return;
    uint32_t chosen = OwnCodenameEntry();
    if (!chosen) return;
    // a Join Game box's row counts from 0 at Default's entry (1); the codename pages' lists have New Codename (0) above it
    if (type == kChoiceRow) return ShowEntry(ctx, widget, kSelectRow, chosen - 1, chosen, "filled");
    ShowLater(widget, chosen, chosen, "filled");
}

// The saved codenames read from the disk a few a frame (0x755E0) into the list the page has at 0x17D554: New Codename,
// Default ("Play without saving"), then the saves, a row each, the game showing Default. As they are all read (its
// state 7), the codename played last shows instead, else the first saved: NightFire's Select Codename page and the
// main menu's Codenames.
X86_EXTERN_FUNC(__imp__sub_000755E0);
X86_FUNC(sub_000755E0) {
    constexpr uint32_t kState = 0x224F58, kRead = 7, kList = 0x17D554;
    uint32_t was = R32(kState);
    __imp__sub_000755E0(ctx, base);
    uint32_t list = R32(kList);
    if (was == kRead || R32(kState) != kRead || !list) return;
    if (uint32_t chosen = OwnCodenameEntry()) ShowLater(list, chosen, chosen, "read");
}
