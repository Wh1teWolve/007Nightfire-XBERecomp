// The counting behind a match's statistics. A kill's weapon is that of the last hit its killer landed on the dead one:
// in a LAN match the death of another copy's player comes a moment after it.
#include "game/match_stats.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "common/guest_call.h"
#include "common/match_slots.h"
#include "common/translations.h"
#include "common/ui_atlas.h"
#include "game/bones.h"
#include "game/kill_feed.h"
#include "game/knife.h"
#include "game/pc_guns.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using Clock = std::chrono::steady_clock;

namespace slots = match_slots;
constexpr uint32_t kMultiplayer = 0x260018, kLevel = 0x1F658C, kMenusLevel = 0x07000048;
constexpr uint32_t kTeamPlay = 0x260024, kMatchStep = 0x262920, kFrames = 0x1F65B4;
constexpr uint32_t kKills = slots::kScores + 0x04, kDeaths = slots::kScores + 0x08, kKiller = slots::kScores + 0x28;

// objects, and a round's data
constexpr uint32_t kState = 0xB8, kData = 0xBC, kInHand = 0x52;
constexpr uint32_t kShooter = 0x24, kRoundRecord = 0x38;

constexpr uint32_t kWeapons = 0x18CFA0, kWeaponSize = 0x10C, kLastWeapon = 0x5E;
constexpr uint32_t kBase = 0x02, kMode = 0x30, kName = 0x38;
constexpr uint32_t kUnarmed = 0x01, kScopedSg5 = 0x19, kSilenced = 0x500000F;
constexpr uint32_t kFirstGun = 0x02, kLastGun = 0x29, kLauncherUnderRifle = 0x1B;
constexpr uint32_t kOtherGuns[] = {0x32, 0x33, 0x42};  // the Samurai, the Golden Gun
constexpr uint32_t kText = 0x6D460;                    // cdecl (id, 0)

constexpr auto kHitCounts = std::chrono::seconds(3);  // a death that comes later is not that hit's
constexpr uint32_t kBlastSoon = 30;                   // frames

struct LastHit {
    uint32_t weapon = 0;  // a record's number
    Clock::time_point when{};
    bool head = false;  // it struck the head
};
struct WeaponKills {
    uint32_t name;  // the text's, the same for a weapon's firing modes
    int kills = 0;
    wheel::Item item;
};
struct Shot {
    int number = 0;
    bool hit = false;
};
struct Counted {
    game::PlayerStats stats;
    std::vector<WeaponKills> weapons;
    int streak = 0;
    uint32_t shot_frame = 0;
    std::array<Shot, 64> shots{};                // the last, by their number
};
struct Round {
    uint32_t slot;
    int shot;
};
struct Burst {
    uint32_t shooter = 0, frame = 0, weapon = 0;
};
struct Match {
    std::array<Counted, slots::kPeople> players;
    std::array<std::pair<uint32_t, uint32_t>, slots::kAll> score{};  // everyone's kills and deaths, the frame before
    std::unordered_map<uint32_t, Round> rounds;                      // in flight, or their objects' last
    std::array<Burst, 16> bursts{};
    size_t next_burst = 0;
    std::array<std::array<LastHit, slots::kAll>, slots::kAll> landed{};  // everyone's on each of the others, for the feed
};
Match g_match;

bool Playing() { return R32(kMultiplayer) && R32(kLevel) != kMenusLevel; }

uint32_t At(uint32_t slot) { return slot * slots::kSize; }

uint32_t SlotOf(uint32_t object) {  // kAll for none
    uint32_t s = 0;
    while (s < slots::kAll && (!object || R32(slots::kObjects + At(s)) != object)) s++;
    return s;
}

bool SameSide(uint32_t a, uint32_t b) {
    return R32(kTeamPlay) && R32(slots::kTeams + At(a)) == R32(slots::kTeams + At(b));
}

uint32_t Record(uint32_t weapon) { return kWeapons + weapon * kWeaponSize; }

uint32_t NumberOf(uint32_t record) {
    uint32_t off = record - kWeapons;
    return record >= kWeapons && off % kWeaponSize == 0 && off / kWeaponSize <= kLastWeapon ? off / kWeaponSize : 0;
}

bool Aimed(uint32_t weapon) {
    if (!weapon) return false;
    if (game::PcGunAt(weapon) >= 0) return true;
    return (weapon >= kFirstGun && weapon <= kLastGun && weapon != kLauncherUnderRifle) ||
           std::ranges::find(kOtherGuns, weapon) != std::end(kOtherGuns);
}

// its name is taken in the match, whose texts and lent records the menus after it may not have
wheel::Item ItemOf(X86Context& ctx, uint32_t weapon) {
    wheel::Item item;
    item.record = int(weapon);
    if (weapon == kUnarmed) {
        item.name = game::PanelText("Melee");  // UTF-8, as the feed and the stats draw it
        return item;
    }
    const X86Context before = ctx;
    uint32_t text = kernel::CallGuest(ctx, kText, {R32(Record(weapon) + kName), 0});
    ctx = before;
    constexpr size_t kMost = 40;
    if (text) item.name = ui::Utf8({&G<char>(text), strnlen(&G<char>(text), kMost)});
    item.knife = weapon == game::kKnifeRecord && game::KnifeInPlay();
    item.pc_gun = game::GunPictureAt(weapon);
    item.silenced = R32(Record(weapon) + kMode) == kSilenced;
    item.pair = G<uint8_t>(Record(weapon) + kBase) == wheel::kPairOfGlocks;
    if (item.pair && item.pc_gun < 0) item.name = game::PanelText("Dual Glock 17");  // the game names it as the one
    item.scoped = item.pc_gun < 0 && G<uint8_t>(Record(weapon) + kBase) == kScopedSg5;
    return item;
}

}  // namespace

uint32_t game::KillWeapon(uint32_t by, uint32_t victim) {
    if (by >= slots::kAll || victim >= slots::kAll) return 0;
    const LastHit& hit = g_match.landed[by][victim];
    uint32_t weapon = hit.weapon;
    if (!weapon || Clock::now() - hit.when > kHitCounts) {  // by hand, as no round says
        uint32_t object = R32(slots::kObjects + At(by)), state = object ? R32(object + kState) : 0;
        weapon = state ? G<uint8_t>(state + kInHand) : 0;
    }
    return weapon <= kLastWeapon ? weapon : 0;
}

namespace {

void CountKill(X86Context& ctx, uint32_t by, uint32_t victim, uint32_t weapon) {
    Counted& killer = g_match.players[by];
    killer.stats.streak = std::max(killer.stats.streak, ++killer.streak);
    if (!weapon) return;
    constexpr uint32_t kOfTwo = 1u << 31;  // the pair of Glocks has the one's name, and counts for itself
    const uint32_t name = R32(Record(weapon) + kName) | (G<uint8_t>(Record(weapon) + kBase) == wheel::kPairOfGlocks ? kOfTwo : 0);
    auto found = std::ranges::find(killer.weapons, name, &WeaponKills::name);
    if (found == killer.weapons.end()) found = killer.weapons.insert(found, {name, 0, ItemOf(ctx, weapon)});
    if (++found->kills > killer.stats.weapon_kills) killer.stats.weapon = found->item, killer.stats.weapon_kills = found->kills;
}

}  // namespace

void game::StartMatchStats() {
    if (R32(kLevel) == kMenusLevel) return;  // the menus after a match are made the same way
    g_match = {};
    game::StartKillFeed();
}

// The game's own score says who died and by whom. It leaves the killer of the death before where nobody did it, so that
// one counts only as its kills have gone up.
void game::MatchStatsFrame(X86Context& ctx) {
    if (!Playing() || !R32(slots::kObjects)) return;
    std::array<int, slots::kAll> kills{};
    std::array<bool, slots::kAll> died{};
    for (uint32_t s = 0; s < slots::kAll; s++) {
        std::pair now{R32(kKills + At(s)), R32(kDeaths + At(s))};
        kills[s] = int(now.first - g_match.score[s].first);
        died[s] = now.second > g_match.score[s].second;
        g_match.score[s] = now;
    }
    for (uint32_t s = 0; s < slots::kAll; s++) {
        if (!died[s]) continue;
        int by = G<int16_t>(kKiller + At(s));
        // a kill of one's own side takes one away
        bool killed = by >= 0 && by < int(slots::kAll) && uint32_t(by) != s && kills[size_t(by)] != 0;
        uint32_t weapon = killed ? game::KillWeapon(uint32_t(by), s) : 0;
        const LastHit* last = killed ? &g_match.landed[size_t(by)][s] : nullptr;
        bool head = last && last->head && Clock::now() - last->when <= kHitCounts;
        game::FeedDeath(ctx, killed ? by : -1, s, weapon ? ItemOf(ctx, weapon) : wheel::Item{}, head);
        if (!killed || kills[size_t(by)] < 0) continue;
        kills[size_t(by)]--;
        if (by < int(slots::kPeople)) CountKill(ctx, uint32_t(by), s, weapon);
    }
    for (uint32_t s = 0; s < slots::kPeople; s++)
        if (died[s]) g_match.players[s].streak = 0;
}

game::PlayerStats game::StatsOf(uint32_t slot) { return slot < slots::kPeople ? g_match.players[slot].stats : PlayerStats{}; }

void game::StatsRound(uint32_t round, uint32_t shooter, uint32_t record) {
    if (!Playing()) return;
    g_match.rounds.erase(round);  // its object may have been another's
    uint32_t slot = SlotOf(shooter);
    if (slot >= slots::kPeople || R32(kMatchStep) || !Aimed(NumberOf(record))) return;
    Counted& p = g_match.players[slot];
    // a shotgun's pellets all come in one frame
    uint32_t frame = R32(kFrames);
    if (!p.stats.shots || frame != p.shot_frame) {
        p.shot_frame = frame;
        p.stats.shots++;
        p.shots[size_t(p.stats.shots) % p.shots.size()] = {p.stats.shots, false};
    }
    g_match.rounds[round] = {slot, p.stats.shots};
}

namespace {

// whether a round's contact is on the head: over the neck's end (bone 5) and no farther from it than a head is wide
bool OnHead(uint32_t character, uint32_t contact) {
    constexpr uint32_t kInstance = 0x58, kNeck = 5, kContactPosition = 0x38;
    constexpr float kBelow = 0.04f, kAbove = 0.4f, kAside = 0.3f;
    uint32_t holder = character && contact ? R32(character + bones::kHolder) : 0;
    uint32_t world = holder ? R32(holder + kInstance + bones::kWorld) : 0;
    if (!world) return false;
    bones::V neck = bones::Load(world + kNeck * bones::kMatrixSize).t;
    bones::V at = G<bones::V>(contact + kContactPosition);
    if (!bones::Finite(neck) || !bones::Finite(at)) return false;
    float x = at.x - neck.x, z = at.z - neck.z;
    return at.y > neck.y - kBelow && at.y < neck.y + kAbove && x * x + z * z < kAside * kAside;
}

}  // namespace

void game::StatsContact(uint32_t round, uint32_t character, uint32_t contact) {
    uint32_t data = Playing() && round ? R32(round + kData) : 0;
    uint32_t by = data ? SlotOf(R32(data + kShooter)) : slots::kAll;
    uint32_t on = by < slots::kAll ? SlotOf(character) : slots::kAll;
    if (on == slots::kAll || on == by) return;
    // the knife strikes with the fists' round
    uint32_t weapon = game::KnifeRound(round) ? game::kKnifeRecord : NumberOf(R32(data + kRoundRecord));
    g_match.landed[by][on] = {weapon, Clock::now(), OnHead(character, contact)};
    if (by >= slots::kPeople) return;
    Counted& p = g_match.players[by];
    auto found = g_match.rounds.find(round);
    if (found == g_match.rounds.end() || found->second.slot != by || SameSide(by, on)) return;
    Shot& shot = p.shots[size_t(found->second.shot) % p.shots.size()];
    if (shot.number != found->second.shot || shot.hit) return;
    shot.hit = true;
    p.stats.hits++;
}

void game::StatsBurst(uint32_t what) {
    uint32_t data = Playing() && what ? R32(what + kData) : 0;
    uint32_t weapon = data ? NumberOf(R32(data + kRoundRecord)) : 0;
    if (weapon) g_match.bursts[g_match.next_burst++ % g_match.bursts.size()] = {R32(data + kShooter), R32(kFrames), weapon};
}

// what a blast does not say: the weapon is that of its shooter's last to go off
void game::StatsBlast(uint32_t shooter, uint32_t character) {
    uint32_t by = Playing() ? SlotOf(shooter) : slots::kAll;
    if (by >= slots::kAll) return;
    uint32_t on = SlotOf(character), now = R32(kFrames);
    if (on == slots::kAll || on == by) return;
    const Burst* last = nullptr;
    for (const Burst& b : g_match.bursts)
        if (b.weapon && b.shooter == shooter && now - b.frame <= kBlastSoon && (!last || b.frame >= last->frame)) last = &b;
    if (last) g_match.landed[by][on] = {last->weapon, Clock::now()};
}

// a player of this copy is hurt by another or by a blast of theirs, cdecl (slot, round or character, health before):
// a round's touch has told of itself
X86_EXTERN_FUNC(__imp__sub_0009D700);
X86_FUNC(sub_0009D700) {
    uint32_t slot = kernel::R16(ctx.esp + 4), by = R32(ctx.esp + 8);
    if (slot < slots::kAll && by) game::StatsBlast(by, R32(slots::kObjects + At(slot)));
    __imp__sub_0009D700(ctx, base);
}
