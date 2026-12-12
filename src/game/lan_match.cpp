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

#include "game/lan_match.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <optional>
#include <string>

#include "common/guest_call.h"
#include "common/options.h"
#include "core/log.h"
#include "game/bones.h"
#include "game/pc_guns.h"
#include "game/pc_maps.h"
#include "game/tight_movement.h"
#include "game/weapon_sets.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kLevel = 0x1F658C, kMenusLevel = 0x07000048;
constexpr uint32_t kOptions = 0x260030, kMode = 0x26003C, kMap = 0x260040, kHumans = 0x260044, kBots = 0x260048;
constexpr uint32_t kMatchStep = 0x262920, kPlayed = 0x262928, kLimit = 0x26292C;

// everyone in the match: four places for this copy's players, then six for bots
constexpr uint32_t kScores = 0x262738, kSlotSize = 0x30;
constexpr uint32_t kKills = 0x04, kDeaths = 0x08, kStreak = 0x10, kScore = 0x18, kSlotObject = 0x1C, kKiller = 0x28;
constexpr uint32_t kNames = 0x25FE38, kNameSize = 16;
constexpr int kFirstBot = 4, kMostBots = 6, kSlots = kFirstBot + kMostBots;

// the join page's records, and those of the bots set up
constexpr uint32_t kJoined = 0x245240, kJoinSize = 0x10, kJoinTeam = 4, kJoinCharacter = 8;
constexpr uint32_t kSetup = 0x245280, kSetupCount = 0x245281, kBotRecords = 0x245282, kBotSize = 0x12;
constexpr uint32_t kSetupSize = 2 + kMostBots * kBotSize;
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
constexpr int64_t kKeepScores = 4000;  // ms: the game counts a puppet's death too, in its own way
constexpr int64_t kHitterFor = 2000;

struct Seat {  // a bot's place
    bool taken = false;
    lan::Player who{};
    float crouch = 0;
    int weapon = -1;
};
std::array<Seat, kMostBots> g_seats;
bool g_on = false;       // a match of this session is set up or played
bool g_playing = false;  // and its characters are there
bool g_named = false;    // the last match made was one, its names still there
std::optional<std::array<uint8_t, kSetupSize>> g_own_setup;  // the host's bots as it chose them
bool g_replaying = false;
bool g_own_posture = false;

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
    constexpr uint32_t kFirst = 2, kNone = 0x3E7;
    const char* codename = &G<char>(kCodename);
    if (R32(kCodenameLoaded) >= kFirst && R32(kCodenameLoaded) < kNone && *codename)
        return {codename, strnlen(codename, kNameSize - 1)};
    char user[64] = {};
    DWORD size = sizeof user;
    return GetUserNameA(user, &size) && *user ? std::string(user).substr(0, kNameSize - 1) : "Bond";
}

// the host's with its computer players
std::vector<lan::Player> OwnPlayers() {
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
        std::snprintf(p.name, sizeof p.name, "Bot %u", i + 1);
        all.push_back(p);
    }
    return all;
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
        const void* skills = ours ? g_own_setup->data() + 2 + own * kBotSize : &G<uint8_t>(kPlainBot);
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

struct Kept {
    uint8_t score[kSlotObject];
    int16_t killer;
    int64_t until;
};
std::map<int, Kept> g_kept;  // by slot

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

// what comes over the internet may be anything
bool SoundHit(const lan::Event& e) {
    constexpr uint32_t kVectors[] = {0x10, 0x2C, 0x38};
    constexpr float kMostDamage = 10000;
    float damage;
    std::memcpy(&damage, e.data, sizeof damage);
    return damage > 0 && damage <= kMostDamage && AllFinite(e.data + kHitTime - kDamage, 1) &&
           std::ranges::all_of(kVectors, [&](uint32_t at) { return AllFinite(e.data + at - kDamage, 3); });
}

void TakeHit(const lan::Event& e) {
    int slot = SlotOf(e.victim_peer, e.victim_local), by = SlotOf(e.by_peer, e.by_local);
    uint32_t victim = slot >= 0 ? ObjectIn(slot) : 0, shooter = by >= 0 ? ObjectIn(by) : 0;
    int64_t late = lan::Online() ? kLateHitOnline : kLateHit;
    if (!victim || !shooter || lan::Clock() - int64_t(e.time) > late || !SoundHit(e)) return;
    Pending hit{StandIn(by, shooter, e.weapon), {}};
    std::memcpy(hit.record, e.data, kHitSize);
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
    if (!shooter || !AllFinite(e.data, 6)) return;
    static const uint32_t ways = mem::AllocSystem(24);  // origin and direction
    std::memcpy(&G<uint8_t>(ways), e.data, 24);
    uint16_t sound;
    std::memcpy(&sound, e.data + 24, sizeof sound);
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

void Keep(int slot, int64_t until) {
    Kept& kept = g_kept[slot];
    std::memcpy(kept.score, &G<uint8_t>(ScoreOf(slot)), sizeof kept.score);
    kept.killer = G<int16_t>(ScoreOf(slot) + kKiller);
    kept.until = until;
}

// as the game counts one (0xA2211); by -1 or the victim for one of its own doing
void CountDeath(int victim, int by) {
    bool own = by < 0 || by == victim;
    uint32_t dead = ScoreOf(victim), killer = own ? dead : ScoreOf(by);
    W32(dead + kDeaths, R32(dead + kDeaths) + 1);
    G<int16_t>(dead + kKiller) = int16_t(own ? -1 : by);
    W32(killer + kKills, R32(killer + kKills) + (own ? uint32_t(-1) : 1));
    W32(killer + kStreak, own ? 0 : R32(killer + kStreak) + 1);
    if (PointsForKills()) G<float>(killer + kScore) += own ? -1.0f : 1.0f;
    if (auto kept = g_kept.find(by); kept != g_kept.end()) Keep(by, kept->second.until);
}

void TakeDeath(X86Context& ctx, const lan::Event& e) {
    int slot = SlotOf(e.victim_peer, e.victim_local);
    if (!Puppet(slot)) return;
    CountDeath(slot, SlotOf(e.by_peer, e.by_local));
    Keep(slot, lan::Clock() + kKeepScores);
    uint32_t handle = Handle(ctx, ObjectIn(slot));
    if (!handle || G<float>(R32(handle + 4) + kHealth) <= 0) return;
    G<float>(R32(handle + 4) + kHealth) = 0;
    Dies(ctx, handle);
}

void KeepScores() {
    std::erase_if(g_kept, [](const auto& k) {
        std::memcpy(&G<uint8_t>(ScoreOf(k.first)), k.second.score, sizeof k.second.score);
        G<int16_t>(ScoreOf(k.first) + kKiller) = k.second.killer;
        return lan::Clock() > k.second.until;
    });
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
        if (PointsForKills()) G<float>(score + kScore) += 1;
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
        int by = RightKiller(slot, G<int16_t>(ScoreOf(slot) + kKiller));
        if (by != slot) WhoIs(by, death.by_peer, death.by_local);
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
    g_seats = {};
    g_pending.clear();
    g_kept.clear();
    g_hitters = {};
    if (g_own_setup) {
        std::memcpy(&G<uint8_t>(kSetup), g_own_setup->data(), kSetupSize);
        W32(kBots, (*g_own_setup)[1]);
    }
    g_own_setup.reset();
    game::GiveMatchWeapons(nullptr);
    LOGR("lan: the match is over");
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

void LeaveSession() {
    if (g_on) EndMatch();
    Unlock(false);
    game::SetTightMovement(std::nullopt);
    game::SetMatchRadar(std::nullopt);
}

}  // namespace

bool game::LanMatchOn() { return g_on; }
bool game::LanPuppet(uint32_t object) { return g_playing && Puppet(SlotOf(object)); }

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
    rules.tight_movement = Opt().tight_movement;
    rules.radar = MatchRadar();
    return rules;
}

bool game::TakeLanRules(const lan::Rules& rules) {
    for (uint32_t weapon : rules.weapons)
        if (weapon > kLastWeapon && weapon - kPcGun >= kPcGuns) return false;
    uint32_t humans = R32(kHumans), bots = R32(kBots);
    std::memcpy(&G<uint8_t>(kOptions), rules.options, sizeof rules.options);
    W32(kHumans, humans);
    W32(kBots, bots);
    SetMatchWeaponSet(rules.weapon_set);
    SetTightMovement(rules.tight_movement != 0);
    SetMatchRadar(rules.radar != 0);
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
        g_own_setup.emplace();
        std::memcpy(g_own_setup->data(), &G<uint8_t>(kSetup), kSetupSize);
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

void game::LanFrame(X86Context& ctx) {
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
        KeepScores();
        TellDeaths();
        KeepClock();
    } else if (!g_on && menus) {
        lan::SetPlayers(OwnPlayers());
        if (lan::Hosting()) lan::SetRules(LanRules(), MapName(ctx));
    }
}

// a match is made, its level there
X86_EXTERN_FUNC(__imp__sub_000A25F0);
X86_FUNC(sub_000A25F0) {
    if (g_on) WriteBots(Seated());
    __imp__sub_000A25F0(ctx, base);
    g_named = g_on;
    if (!g_on) return;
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
    __imp__sub_00031530(ctx, base);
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
    __imp__sub_000341C0(ctx, base);
}

// a player moves and its list of hits is filled, which is gone through next, cdecl (object)
X86_EXTERN_FUNC(__imp__sub_000AB450);
X86_FUNC(sub_000AB450) {
    uint32_t object = R32(ctx.esp + 4);
    __imp__sub_000AB450(ctx, base);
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
    __imp__sub_0007EB90(ctx, base);
}

// the codename is saved
X86_EXTERN_FUNC(__imp__sub_00019A10);
X86_FUNC(sub_00019A10) {
    PutUnlocks(true);
    __imp__sub_00019A10(ctx, base);
    PutUnlocks(false);
}
