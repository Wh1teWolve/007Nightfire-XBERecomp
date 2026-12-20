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

#include "game/crouch_height.h"
#include "game/lan_match.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <optional>
#include <string>

#include "common/chat.h"
#include "common/guest_call.h"
#include "common/match_slots.h"
#include "common/mouse_keyboard.h"
#include "common/options.h"
#include "core/log.h"
#include "game/bones.h"
#include "game/gun_game.h"
#include "game/knife_rush.h"
#include "game/round_modes.h"
#include "game/knife.h"
#include "game/loadouts.h"
#include "game/match_stats.h"
#include "game/pc_content.h"
#include "game/pc_fighters.h"
#include "game/pc_guns.h"
#include "game/pc_maps.h"
#include "game/scoreboard.h"
#include "game/weapon_fixes.h"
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
constexpr uint32_t kInHand = 0x52;  // in what is at kAnimation
// a player's data, a bot's, a round's
constexpr uint32_t kPitch = 0x838, kEyeDrop = 0x89C;
constexpr uint32_t kOwner = 0x0C, kHealth = 0x90, kTarget = 0x148, kPosture = 0x466, kLegs = 0x820, kBrain = 0x974;
constexpr uint32_t kShooter = 0x24, kRoundRecord = 0x38;
constexpr uint32_t kHasWeapon = 0x13A, kWeaponSlot = 12;  // in a bot's brain
// a hit in a character's list, and what of it is sent, from its damage on
constexpr uint32_t kNextHit = 0x04, kDamage = 0x08, kHitTime = 0x0C, kHitRound = 0x4C, kHitSize = 0x40;
constexpr int kMostHits = 64;

constexpr uint32_t kWeapons = 0x18CFA0, kWeaponSize = 0x10C, kLastWeapon = 0x5E;

constexpr int64_t kLateHit = 400, kLateHitOnline = 800;  // ms: no one is shot that long after reaching cover
constexpr int64_t kHitterFor = 2000;

struct Seat {  // a bot's place
    bool taken = false;
    lan::Player who{};
    float crouch = 0;
    int weapon = -1;
};
std::array<Seat, kMostBots> g_seats;
std::array<Seat, kMostBots> g_last_seats;  // the match's before, which its results still show
bool g_on = false;       // a match of this session is set up or played
bool g_playing = false;  // and its characters are there
bool g_named = false;    // the last match made was one, its names still there
struct OwnSetup {
    uint8_t count;
    std::array<uint8_t, kSetupSize> bots;
};
std::optional<OwnSetup> g_own_setup;  // the host's bots as it chose them
bool g_replaying = false;
bool g_own_posture = false;
std::array<bool, kSlots> g_own_doing{};  // whose last death was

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
    return record >= kWeapons && off % kWeaponSize == 0 && off / kWeaponSize <= kLastWeapon ? uint16_t(off / kWeaponSize) : 0;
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
};
std::map<uint32_t, std::vector<Pending>> g_pending;  // by victim, to go into its list in its own update

std::vector<Pending> TakePending(uint32_t object) {
    auto found = g_pending.find(object);
    if (found == g_pending.end()) return {};
    std::vector<Pending> hits = std::move(found->second);
    g_pending.erase(found);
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
    if (!victim || !shooter || lan::Clock() - int64_t(e.time) > late) return;
    Pending hit{};
    if (!TakeRecord(e, hit.record) || g_pending[victim].size() >= size_t(kMostHits)) return;
    hit.round = StandIn(by, shooter, e.weapon);
    g_pending[victim].push_back(hit);
}

// as a bot's shot has it (0x18307): a light in the weapon's colour at its muzzle, and a sprite
void MuzzleFlash(X86Context& ctx, uint32_t shooter, uint32_t record, uint32_t origin) {
    constexpr uint32_t kMuzzle = 0x13630, kNodePlace = 0x13070, kLight = 0x6D530, kSprite = 0xCD140;
    constexpr uint32_t kColour = 0x54, kBrightness = 0x58, kFlags = 0x68, kNoSprite = 0x2000;
    static const uint32_t scratch = mem::AllocSystem(0x100);
    uint32_t place = scratch + 0x10, turn = scratch + 0x20, matrix = scratch + 0x40;
    int node = int(kernel::CallGuest(ctx, kMuzzle, {shooter, 0, scratch + 4, scratch}));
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
    kernel::CallGuest(ctx, kSprite, {R32(shooter + kRoom), place, turn, 0, game::Bits(0.05f), game::Bits(0.1f), 0x2000039,
                                     7, 0x48403080, 1, 0x80, game::Bits(kTurn)});
}

// a shot of another copy's player, made again from its puppet to be seen and heard
void TakeShot(X86Context& ctx, const lan::Event& e) {
    constexpr uint32_t kMakeRound = 0x211F0;
    int by = SlotOf(e.by_peer, e.by_local);
    uint32_t shooter = Puppet(by) ? ObjectIn(by) : 0;
    if (!shooter || !NearEnough(e.data, kFar) || !NearEnough(e.data + 12, 2)) return;
    static const uint32_t ways = mem::AllocSystem(24);  // origin and direction
    std::memcpy(&G<uint8_t>(ways), e.data, 24);
    uint16_t sound;
    std::memcpy(&sound, e.data + 24, sizeof sound);
    constexpr uint16_t kLastSound = 0x60C, kNoSound = 0xFFFF;
    if (sound > kLastSound) sound = kNoSound;
    uint32_t record = WeaponRecord(e.weapon);
    g_replaying = true;
    uint32_t made = kernel::CallGuest(ctx, kMakeRound, {0xFFFFFFFF, shooter, shooter, record, ways, ways + 12, sound});
    g_replaying = false;
    if (made) MuzzleFlash(ctx, shooter, record, ways);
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

// as the game counts one (0xA2211): by the victim for one of its own doing, which costs it a kill, or -1 for nobody's
void CountDeath(int victim, int by) {
    game::GunGameCount count;
    bool own = by == victim;
    uint32_t dead = ScoreOf(victim);
    W32(dead + kDeaths, R32(dead + kDeaths) + 1);
    G<int16_t>(dead + kKiller) = int16_t(own ? -1 : by);
    if (by < 0) return;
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
        if (PointsForKills()) G<float>(score + kScore) += game::GunGame() ? game::GunGameLost(slot) : 1;
    }
    CountDeath(slot, hitter.slot);
    return hitter.slot;
}

// those of this copy's players, as the game has counted them
void TellDeaths() {
    static std::array<uint32_t, kSlots> counted{};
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
    for (const lan::Event& e : lan::TakeEvents()) {
        if (!g_playing || e.weapon > kLastWeapon) continue;
        if (e.kind == lan::Kind::Hit && e.victim_peer == lan::Me()) TakeHit(e);
        if (e.kind == lan::Kind::Shot) Aside(ctx, [&] { TakeShot(ctx, e); });
        if (e.kind == lan::Kind::Death) Aside(ctx, [&] { TakeDeath(ctx, e); });
    }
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
    for (int slot = 0; g_playing && slot < kSlots; slot++) {
        uint32_t object = ObjectIn(slot);
        uint8_t peer, local;
        if (object && !Puppet(slot) && WhoIs(slot, peer, local)) bodies.push_back({local, BodyOf(object, slot < kFirstBot)});
    }
    lan::SetBodies(bodies);
}

// the legs of a puppet, by how fast it goes and which way for where it faces
void Walk(X86Context& ctx, uint32_t object, uint32_t data, uint16_t posture, float ahead, float aside) {
    constexpr float kStill = 0.4f, kWalks = 2.2f, kRuns = 3.4f;  // m/s
    constexpr uint32_t kStand = 0x0A, kWalk = 0x08, kRun = 0x1E, kSprint = 0x1F;
    constexpr uint32_t kStrafe = 0x18BB0, kAskPosture = 0x341C0, kRate = 0x17C100;
    float speed = std::hypot(ahead, aside);
    uint32_t legs = R32(object + kAnimation) ? R32(data + kLegs) : 0;
    if (speed >= kStill && std::abs(aside) > 0.6f * std::abs(ahead) && legs) {
        float rate = G<float>(kRate);
        kernel::CallGuest(ctx, kStrafe, {object, legs, game::Bits(std::abs(ahead)), game::Bits(ahead),
                                         game::Bits(0.1f * rate), game::Bits(aside), game::Bits(0.075f * rate)});
    }
    uint32_t asked = speed < kStill ? kStand : speed < kWalks ? kWalk : speed < kRuns ? kRun : kSprint;
    static const uint32_t pair = mem::AllocSystem(8);
    W32(pair, object);
    W32(pair + 4, data);
    g_own_posture = true;
    kernel::CallGuest(ctx, kAskPosture, {posture ? posture : asked, 0, 0, 0, 0, 0, pair});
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

// its upper body turned to what its player looks at
void Look(X86Context& ctx, uint32_t object, const lan::Body& b) {
    constexpr uint32_t kAim = 0x12220;  // (object, target, range, speed, 0, bone)
    constexpr float kEyes = 0.45f, kAway = 20, kQuarterTurn = 1.5707964f;
    static const uint32_t target = mem::AllocSystem(16);
    float up = b.pitch * kQuarterTurn;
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
    Look(ctx, object, *b);
}

void MovePuppet(X86Context& ctx, uint32_t object, int slot, void (*update)(X86Context&, uint8_t*), uint8_t* base) {
    constexpr int64_t kEarlier = 100;  // ms
    Seat& seat = SeatOf(slot);
    uint16_t key = lan::Key(seat.who);
    uint32_t data = R32(object + kData);
    bool alive = data && G<float>(data + kHealth) > 0;
    lan::Body now, before;
    bool there = (lan::Hosting() || lan::Connected()) && !lan::HasLeft(seat.who.peer) && lan::Where(key, 0, now);
    SendHits(object, slot);
    if (there && alive && now.alive) {
        float ahead = 0, aside = 0;
        if (lan::Where(key, kEarlier, before)) {
            float x = (now.at[0] - before.at[0]) * 1000 / kEarlier, z = (now.at[2] - before.at[2]) * 1000 / kEarlier;
            ahead = x * std::sin(now.yaw) + z * std::cos(now.yaw);
            aside = x * std::cos(now.yaw) - z * std::sin(now.yaw);
        }
        Aside(ctx, [&] {
            TakeWeapon(ctx, seat, object, data, now.weapon);
            Walk(ctx, object, data, now.posture, ahead, aside);
        });
    }
    if (!alive) seat.weapon = -1;
    update(ctx, base);
    if (alive) Aside(ctx, [&] { PlacePuppet(ctx, object, seat, there ? &now : nullptr); });
}

// ---- the session ----

// the map as the menus name it
std::string MapName(X86Context& ctx) {
    constexpr uint32_t kRow = 0x7CF70, kMaps = 0x17C6A0, kMapCount = 8, kText = 0x6D460, kRowText = 4;
    std::string name;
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

void EndMatch() {
    if (lan::Hosting()) lan::SetMatchTime(2 * kOver, kOver);
    g_on = g_playing = false;
    g_last_seats = std::exchange(g_seats, {});
    g_pending.clear();
    g_hitters = {};
    if (g_own_setup) {
        std::memcpy(&G<uint8_t>(kBotRecords), g_own_setup->bots.data(), kSetupSize);
        G<uint8_t>(kSetupCount) = g_own_setup->count;
        W32(kBots, g_own_setup->count);
    }
    g_own_setup.reset();
    game::GiveMatchWeapons(nullptr);
    LOGR("lan: the match is over");
}

// What a mode counts besides kills happens in each copy by itself, flags carried and ground held, and can differ a
// little: the host's count goes for all.
void ShareScores() {
    constexpr uint32_t kTeamScores = 0x262918, kArena = 1, kTeamArena = 0x20000002;
    const bool rounds = game::RoundModeOn();  // their points for a round, and the rounds themselves, are the host's
    if (!rounds && ((R32(kMode) == kArena && !game::GunGame()) || R32(kMode) == kTeamArena)) return;  // deaths are told one by one
    lan::Scores scores{};
    if (!lan::Hosting() && !lan::HostScores(scores)) return;
    auto share = [](uint32_t here, float& hosts) {
        if (lan::Hosting()) hosts = G<float>(here);
        else G<float>(here) = hosts;
    };
    for (uint32_t t = 0; t < 2; t++) share(kTeamScores + t * 4, scores.team[t]);
    const std::vector<lan::Player> players = lan::LastMatch().players;
    for (size_t i = 0; i < std::min(players.size(), std::size(scores.player)); i++)
        if (int slot = SlotOf(players[i].peer, players[i].local); slot >= 0) share(ScoreOf(slot) + kScore, scores.player[i]);
    if (rounds) {  // the slots by the players' order, which is everyone's
        const size_t count = std::min(players.size(), size_t(32));
        game::RoundShare share = lan::Hosting() ? game::HostRoundShare() : game::RoundShare{};
        if (lan::Hosting()) {
            scores.round = share.round;
            scores.phase = share.phase;
            scores.why = share.why;
            scores.why_player = lan::kNobody;
        } else {
            share = {scores.round, scores.phase, scores.why, -1, {}, {}};
        }
        for (size_t i = 0; i < count; i++) {
            int slot = SlotOf(players[i].peer, players[i].local);
            if (slot < 0) continue;
            if (lan::Hosting()) {
                scores.infected |= uint32_t(share.infected[size_t(slot)]) << i;
                scores.out |= uint32_t(share.out[size_t(slot)]) << i;
                if (share.why_slot == slot) scores.why_player = uint8_t(i);
            } else {
                share.infected[size_t(slot)] = scores.infected >> i & 1;
                share.out[size_t(slot)] = scores.out >> i & 1;
                if (scores.why_player == i) share.why_slot = int8_t(slot);
            }
        }
        if (!lan::Hosting()) game::TakeRoundShare(share);
    }
    if (lan::Hosting()) lan::SetScores(scores);
}

// a guest's match ends with the host's, should it not have by itself
void KeepClock() {
    constexpr float kApart = 0.5f;  // seconds
    constexpr float kLate = 2;
    static float past = 0;
    bool ended = R32(kMatchStep) != 0;
    if (lan::Hosting()) {
        past = ended ? past + bones::FrameSeconds() : 0;
        if (past > kLate) return lan::SetMatchTime(2 * kOver, kOver);
        return lan::SetMatchTime(G<float>(kPlayed), G<float>(kLimit));
    }
    float played, limit;
    if (ended || !lan::MatchTime(played, limit)) return;
    G<float>(kLimit) = limit;
    if (std::abs(G<float>(kPlayed) - played) > kApart) G<float>(kPlayed) = played;
}

// The host's options go over the game's own, which takes them for what its menus can set.
bool SoundOptions(const uint8_t (&options)[lan::kOptionsSize]) {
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
        if (value > most && !(limit && value == kNoLimit)) return false;
    }
    return true;
}

void LeaveSession() {
    if (g_on) EndMatch();
    Unlock(false);
    game::SetMatchRadar(std::nullopt);
    game::SetMatchAutoSwitch(std::nullopt);
    game::SetMatchLoadoutRules(std::nullopt);
}

}  // namespace

void game::SetLanTeam(uint8_t local, uint8_t team) {
    if (local >= kFirstBot) {
        uint32_t i = local - kFirstBot;
        if (i < std::min<uint32_t>(G<uint8_t>(kSetupCount), kMostBots)) G<uint8_t>(kBotRecords + i * kBotSize + kBotTeam) = team == 1;
        return;
    }
    uint8_t n = 0;
    for (uint32_t i = 0; i < kFirstBot; i++) {
        uint32_t record = kJoined + i * kJoinSize;
        if (G<uint8_t>(record) && n++ == local) return W32(record + kJoinTeam, team == 1);
    }
}

bool game::LanMatchOn() { return g_on; }
bool game::LanPuppet(uint32_t object) { return g_playing && Puppet(SlotOf(object)); }

bool game::LanPerson(int slot) {
    if (!g_named || slot < kFirstBot || slot >= kSlots) return false;
    const Seat& seat = (g_playing ? g_seats : g_last_seats)[size_t(slot - kFirstBot)];
    return seat.taken && seat.who.local < kFirstBot;
}

uint32_t game::LanOthers() {
    if (!g_named || g_playing) return 0;
    return uint32_t(std::ranges::count_if(g_last_seats, &Seat::taken));
}

bool game::LanGone(int slot) {
    return Puppet(slot) && lan::HasLeft(SeatOf(slot).who.peer);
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
    rules.pc_map = PcMapNumber();
    rules.weapon_set = MatchWeaponSet();
    rules.radar = MatchRadar();
    rules.auto_switch = OwnMatchAutoSwitch();
    rules.gun_game = GunGame();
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

bool game::TakeLanRules(const lan::Rules& rules) {
    if (!SoundOptions(rules.options)) return false;
    for (uint32_t weapon : rules.weapons)
        if (weapon > kLastWeapon && weapon - kPcGun >= kPcGuns) return false;
    for (uint32_t weapon : rules.loadouts)
        if (weapon > kLastWeapon && weapon - kPcGun >= kPcGuns) return false;
    if (rules.loadout_count < 1 || rules.loadout_count > kMostLoadouts) return false;
    uint32_t humans = R32(kHumans), bots = R32(kBots);
    std::memcpy(&G<uint8_t>(kOptions), rules.options, sizeof rules.options);
    W32(kHumans, humans);
    W32(kBots, bots);
    SetMatchWeaponSet(rules.weapon_set);
    SetMatchRadar(rules.radar != 0);
    SetMatchAutoSwitch(rules.auto_switch != 0);
    SetGunGame(rules.gun_game != 0);
    SetRoundMode(rules.round_mode <= uint32_t(RoundMode::Chamber) ? RoundMode(rules.round_mode) : RoundMode::None);
    LoadoutRules loadouts{rules.loadouts_on != 0, rules.map_weapons != 0, {}};
    for (size_t i = 0; i < rules.loadout_count; i++) loadouts.loadouts.push_back({rules.loadouts[i * 2], rules.loadouts[i * 2 + 1]});
    if (!lan::Hosting()) SetMatchLoadoutRules(loadouts);  // the host's own stay as its page has them
    return SetPcMapNumber(rules.pc_map);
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
    g_on = true;
    g_playing = false;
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
    chat::Frame(input::KeyboardPlayer());
    static bool was_on = false;
    if (was_on && !lan::On()) LeaveSession();
    was_on = lan::On();
    if (!was_on) return;
    Unlock(true);
    bool menus = R32(kLevel) == kMenusLevel;
    if (g_playing && menus) EndMatch();
    TakeEvents(ctx);
    TellBodies();
    if (g_playing) {
        TellDeaths();
        KeepClock();
        if (!R32(kMatchStep) || GunGame() || RoundModeOn()) ShareScores();  // its winner's last point ends it; the last round
    } else if (!g_on && menus) {
        KeepToPcContent();
        TakeHostTeams();
        lan::SetPlayers(OwnPlayers(ctx));
        if (lan::Hosting()) lan::SetRules(LanRules(), MapName(ctx));
    }
}

// cdecl (object, ...): counts a death. The game leaves the killer of the death before where nobody did it, and none where
// it was the dead one's own doing, which costs it a kill. A puppet's is counted as its own copy tells it (CountDeath).
X86_EXTERN_FUNC(__imp__sub_000A1FC0);
X86_FUNC(sub_000A1FC0) {
    game::GunGameCount count;
    int slot = g_playing ? SlotOf(R32(ctx.esp + 4)) : -1;
    if (slot < 0) return __imp__sub_000A1FC0(ctx, base);
    if (Puppet(slot)) {
        std::array<uint8_t, kSlots * kSlotSize> before;
        std::memcpy(before.data(), &G<uint8_t>(kScores), before.size());
        __imp__sub_000A1FC0(ctx, base);
        auto back = [&](uint32_t field, size_t size) {
            for (uint32_t at = field; at < before.size(); at += kSlotSize) std::memcpy(&G<uint8_t>(kScores + at), &before[at], size);
        };
        for (uint32_t field : {kKills, kDeaths, kStreak}) back(field, 4);
        back(kKiller, 2);
        if (PointsForKills()) back(kScore, 4);
        return;
    }
    auto kills = [slot] { return int32_t(R32(ScoreOf(slot) + kKills)); };
    int32_t before = kills();
    G<int16_t>(ScoreOf(slot) + kKiller) = -1;
    __imp__sub_000A1FC0(ctx, base);
    g_own_doing[size_t(slot)] = kills() < before;
}

// a match is made, its level there
X86_EXTERN_FUNC(__imp__sub_000A25F0);
X86_FUNC(sub_000A25F0) {
    if (g_on) WriteBots(Seated());
    __imp__sub_000A25F0(ctx, base);
    game::StartMatchStats();
    game::LoadFaces(ctx);
    g_named = g_on;
    if (!g_on) return NameBots(ctx);
    NameAll();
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
