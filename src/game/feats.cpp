#include "game/feats.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <vector>

#include "common/achievements.h"
#include "common/save_keep.h"
#include "common/screenshot.h"
#include "game/character_hit.h"
#include "game/fpsfixes/step.h"
#include "game/exchange_lines.h"
#include "game/exploding_arrows.h"
#include "game/knife.h"
#include "game/level_start.h"
#include "game/lan_match.h"
#include "game/match_stats.h"
#include "game/pc_guns.h"
#include "game/pc_maps.h"
#include "game/photo_mode.h"
#include "game/scene_pass.h"
#include "kernel/kernel.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kLevel = 0x1F658C;
constexpr uint32_t kMenusLevel = 0x07000048;

// player 1
constexpr uint32_t kPlayer = 0x1F6654;
constexpr uint32_t kView = 0x1F661C;
constexpr uint32_t kVisionMode = 0x206;  // u16, in the view
constexpr uint16_t kXray = 3;
constexpr uint32_t kPosition = 0x24;  // an object's
constexpr uint32_t kObjectData = 0xBC;
constexpr uint32_t kPlayerState = 0xBC;  // what he carries
constexpr uint32_t kSlots = 0x15C;  // a weapon's, the rounds in it first, u16
constexpr uint32_t kSlotSize = 12;
constexpr uint32_t kHealth = 0x824;  // float

// a blast as a character gets it (0x31F80)
constexpr uint32_t kBlastPosition = 0x08;
constexpr uint32_t kBlastShooter = 0x14;

// a round's data
constexpr uint32_t kShooter = 0x24;
constexpr uint32_t kRoundRecord = 0x38;

// weapon records
constexpr uint32_t kRecords = 0x18CFA0;
constexpr uint32_t kRecordSize = 0x10C;
constexpr uint32_t kBase = 0x02;        // byte: the record it is a firing mode of
constexpr uint32_t kMagazine = 0x92;    // u16
constexpr uint32_t kMode = 0x30;        // text id
constexpr uint32_t kName = 0x38;        // text id, the same for a weapon's other modes and its golden one
constexpr uint32_t kSilenced = 0x500000F;
constexpr uint32_t kGuided = 0x5000008;
constexpr int kBareHands = 0x01;
constexpr int kGoldenGun = 0x42;
constexpr int kOddjobsHat = 0x45;
constexpr int kFirstStunner = 0x4A;
constexpr int kLastStunner = 0x4D;

constexpr uint32_t kLastWeapon = 0x5E;
// what "every weapon" takes, the first record of each
constexpr int kWeapons[] = {0x02, 0x06, 0x0A, 0x0E, 0x10, 0x11, 0x12, 0x14, 0x16, 0x1A, 0x1C,
                            0x1E, 0x24, 0x2A, 0x2C, 0x2E, 0x33, 0x34, 0x37, 0x3A, 0x3B, 0x42};
static_assert(std::size(kWeapons) == game::kEveryWeapon);

constexpr float kLongShot = 60;         // meters
constexpr float kBlastNear = 1;         // meters from where something went off to the blast it made
constexpr uint32_t kBlastSoon = 30;     // frames
constexpr uint32_t kDiesWithin = 90;    // frames: a death shows a few after its hit

// a level's switches, bytes; those from 0x65 to 0x6E are its Bond Moves (0xD3950)
constexpr uint32_t kSwitches = 0x1DF138;
struct Moment {
    const char* id;
    uint32_t level;
    uint32_t done;  // its switch
};
constexpr Moment kMoments[] = {
    {"trojan_horse", 0x07000005, 0x65},
    {"lights_out", 0x07000006, 0x67},
    {"high_wire", 0x07000008, 0x68},
    {"ducts", 0x0700000A, 0x67},
    {"bath_house", 0x07000002, 0x65},
    {"crane", 0x0700000D, 0x67},
    {"no_fly_zone", 0x07000012, 0x65},
    {"green_boards", 0x07000014, 0x65},
};

struct Hit {
    uint32_t character;
    uint32_t frame;
    int blast = 0;   // which of player 1's, 0 for a round
    int weapon = 0;  // its record, 0 unknown
    float away = 0;
    bool last_round = false;  // or so it seems
    bool killed = false;
    bool xray;
};
std::vector<Hit> g_hits;  // each character's last by player 1

// player 1's last explosion
struct Blast {
    int number = 0;
    uint32_t frame = 0;
    float at = 0;  // its x, enough to tell two of one frame apart
    int kills = 0;
};
Blast g_blast;

// what went off lately: a blast does not say what made it
struct Burst {
    int weapon = 0;
    uint32_t frame = 0;
    float at[3] = {};
};
std::array<Burst, 16> g_bursts;
size_t g_next_burst = 0;
save::Keep g_keep{g_hits, g_blast, g_bursts, g_next_burst};

// Who was last hurt by a round that only knocks out: a fist, a sleeping dart, a stunner. What put them down decides: a
// stray bullet or another guard's fist that finds them on the floor kills nobody.
std::vector<uint32_t> g_struck;
uint32_t g_struck_level = 0;  // LevelStarts() then: a quick save brings both back, or its load would seem another level
save::Keep g_keep_struck{g_struck, g_struck_level};

bool OnlyKnocksOut(int weapon) {
    constexpr int kKorsakov[] = {0x43, 0x44};  // the second its upgrade
    if (std::ranges::find(kKorsakov, weapon) != std::end(kKorsakov)) return game::PcGunAt(uint8_t(weapon)) < 0 && !game::IsExpBow(uint32_t(weapon));
    return weapon == kBareHands || (weapon >= kFirstStunner && weapon <= kLastStunner);
}

// a character out of health already
bool Down(uint32_t character) {
    constexpr uint32_t kTheirHealth = 0x90;
    const uint32_t data = character && game::IsCharacter(character) ? R32(character + kObjectData) : 0;
    return data && G<float>(data + kTheirHealth) <= 0;
}

uint32_t g_kiko_seen = 0;  // the frame that last drew her in the picture

uint32_t Record(int weapon) { return kRecords + uint32_t(weapon) * kRecordSize; }

float Between(uint32_t a, uint32_t b) {
    float sum = 0;
    for (uint32_t i = 0; i < 12; i += 4) {
        float d = G<float>(a + kPosition + i) - G<float>(b + kPosition + i);
        sum += d * d;
    }
    return std::sqrt(sum);
}

int WeaponOf(uint32_t round) {
    uint32_t data = R32(round + kObjectData);
    uint32_t off = data ? R32(data + kRoundRecord) - kRecords : 0;
    return off % kRecordSize == 0 && off / kRecordSize <= kLastWeapon ? int(off / kRecordSize) : 0;
}

int WeaponOfBlast(uint32_t blast) {
    uint32_t now = R32(game::kFrameCount);
    for (const Burst& b : g_bursts) {
        if (!b.weapon || now - b.frame > kBlastSoon) continue;
        float sum = 0;
        for (uint32_t i = 0; i < 3; i++) {
            float d = G<float>(blast + kBlastPosition + i * 4) - b.at[i];
            sum += d * d;
        }
        if (sum < kBlastNear * kBlastNear) return b.weapon;
    }
    return 0;
}

// one kill with each; a PC gun borrows another's record and is none of them
void CountWeapon(int weapon) {
    if (game::PcGunAt(uint32_t(weapon)) >= 0) return;
    for (int each : kWeapons) {
        if (R32(Record(each) + kName) == R32(Record(weapon) + kName)) return game::CountOnce("every_weapon", uint32_t(each));
    }
}

// in the picture being drawn, near enough to tell who it is
bool InPicture(uint32_t character) {
    constexpr float kNearest = 0.3f;                        // meters
    constexpr float kHighest = 6;                          // what the picture shows of a wall beside them, half
    constexpr float kParts[] = {0.0f, 0.3f, 0.6f};         // up from the waist, where a character's position is
    game::PassParams view = game::BasePassParams();        // first what the picture is wide and high a meter ahead
    float at[3] = {G<float>(character + kPosition), 0, G<float>(character + kPosition + 8)};
    return std::ranges::any_of(kParts, [&](float up) {
        float seen[3];
        at[1] = G<float>(character + kPosition + 4) + up;
        game::ToView(at, 1, seen);
        return seen[2] > kNearest && view[1] * seen[2] < kHighest && std::fabs(seen[0]) < view[0] * seen[2] &&
               std::fabs(seen[1]) < view[1] * seen[2];
    });
}

void Killed(const Hit& hit) {
    if (hit.weapon) CountWeapon(hit.weapon);
    game::CountTowards("licence_to_kill");
    if (hit.weapon && R32(Record(hit.weapon) + kMode) == kGuided) game::Achieve("overkill");
    if (hit.xray) game::Achieve("for_your_eyes_only");
    if (hit.blast) {
        if (hit.blast == g_blast.number && ++g_blast.kills == 3) game::Achieve("live_and_let_die");
        return;
    }
    if (!hit.weapon) return;
    if (hit.weapon == kBareHands) return game::CountTowards("jaws");
    if (hit.weapon == kGoldenGun) game::Achieve("golden_gun");
    if (hit.weapon == kOddjobsHat) game::Achieve("hats_off");
    if (R32(Record(hit.weapon) + kMode) == kSilenced) game::CountTowards("living_daylights");
    if (hit.away >= kLongShot) game::Achieve("view_to_a_kill");
}

bool Target(uint32_t character) {
    return character && character != R32(kPlayer) && game::IsCharacter(character) && !game::IsDeadCharacter(character);
}

Hit NewHit(uint32_t character) {
    uint32_t view = R32(kView);
    return {.character = character,
            .frame = R32(game::kFrameCount),
            .xray = view && G<uint16_t>(view + kVisionMode) == kXray};
}

void Remember(const Hit& hit) {
    std::erase_if(g_hits, [&](const Hit& h) { return h.character == hit.character; });
    g_hits.push_back(hit);
}

// left in the weapon's magazine, -1 where it has none or holds but one
int RoundsIn(int weapon) {
    uint32_t player = R32(kPlayer);
    uint32_t state = player ? R32(player + kPlayerState) : 0;
    if (!state || weapon <= kBareHands || weapon >= kFirstStunner) return -1;
    if (G<uint16_t>(Record(weapon) + kMagazine) < 2) return -1;
    return G<uint16_t>(state + kSlots + G<uint8_t>(Record(weapon) + kBase) * kSlotSize);
}

void WatchHits(uint32_t frame) {
    std::erase_if(g_hits, [&](Hit& hit) {
        if (frame - hit.frame > kDiesWithin) return true;
        if (!hit.killed && !game::IsDeadCharacter(hit.character)) return false;
        if (!hit.killed) Killed(hit);
        hit.killed = true;
        // the count goes down a little after the round has hit
        if (!hit.last_round) return true;
        if (RoundsIn(hit.weapon) == 0) game::Achieve("last_round");
        return false;
    });
}

// each is won as its switch goes on, not where a checkpoint brings it back on
void WatchMoments(uint32_t level) {
    static uint32_t watched = 0;
    static bool off[std::size(kMoments)] = {};
    if (level != watched) std::ranges::fill(off, false);
    watched = level;
    for (size_t i = 0; i < std::size(kMoments); i++) {
        if (kMoments[i].level != level) continue;
        bool done = G<uint8_t>(kSwitches + kMoments[i].done);
        if (done && off[i]) game::Achieve(kMoments[i].id);
        off[i] = !done;
    }
}

}  // namespace

// a blast reaches a character (who, blast), cdecl
X86_EXTERN_FUNC(__imp__sub_00031F80);
X86_FUNC(sub_00031F80) {
    uint32_t who = R32(ctx.esp + 4), blast = R32(ctx.esp + 8), player = R32(kPlayer);
    if (who && blast) game::StatsBlast(R32(blast + kBlastShooter), who);
    if (!game::LanMayHurt(who, 0)) return kernel::Return(ctx, 0, 0);
    if (!Down(who)) std::erase(g_struck, who);
    if (blast && player && R32(blast + kBlastShooter) == player && Target(who)) {
        uint32_t frame = R32(game::kFrameCount);
        float at = G<float>(blast + kBlastPosition);
        if (frame != g_blast.frame || at != g_blast.at) g_blast = {g_blast.number + 1, frame, at, 0};
        Hit hit = NewHit(who);
        hit.blast = g_blast.number;
        hit.weapon = WeaponOfBlast(blast);
        Remember(hit);
    }
    __imp__sub_00031F80(ctx, base);
}

void game::SawBurst(uint32_t what, uint32_t where) {
    int weapon = what && where ? WeaponOf(what) : 0;
    if (!weapon) return;
    Burst& b = g_bursts[g_next_burst++ % g_bursts.size()];
    b = {.weapon = weapon, .frame = R32(game::kFrameCount)};
    for (uint32_t i = 0; i < 3; i++) b.at[i] = G<float>(where + i * 4);
}

// a character is about to be hurt by a round
static void SawHit(uint32_t character, uint32_t round) {
    uint32_t player = R32(kPlayer);
    uint32_t data = round ? R32(round + kObjectData) : 0;
    if (!data || !Target(character)) return;
    if (R32(data + kShooter) != player) return;
    Hit hit = NewHit(character);
    hit.weapon = WeaponOf(round);
    int left = RoundsIn(hit.weapon);
    hit.last_round = left == 0 || left == 1;
    hit.away = Between(player, character);
    Remember(hit);
}

// a hit's damage, cdecl (who: an object and its data, hit, scale)
X86_EXTERN_FUNC(__imp__sub_0003D900);
X86_FUNC(sub_0003D900) {
    constexpr uint32_t kHitRound = 0x4C, kHitDamage = 0x08;
    uint32_t who = R32(ctx.esp + 4);
    uint32_t hit = R32(ctx.esp + 8);
    uint32_t round = hit ? R32(hit + kHitRound) : 0;
    if (who && !game::LanMayHurt(R32(who), round)) return kernel::Return(ctx, 0, 0);
    if (who && round) {
        SawHit(R32(who), round);
        if (!Down(R32(who))) {
            std::erase(g_struck, R32(who));
            if (!game::KnifeRound(round) && OnlyKnocksOut(WeaponOf(round))) g_struck.push_back(R32(who));
        }
    }
    if (hit && game::KnifeRound(round)) {
        G<float>(hit + kHitDamage) = game::kKnifeKills;
    }
    __imp__sub_0003D900(ctx, base);
}

// A player is hurt: his state in esi, what by in bx, (object, amount) on the stack. A fall's damage comes as he lands.
X86_EXTERN_FUNC(__imp__sub_000AC0A0);
X86_FUNC(sub_000AC0A0) {
    constexpr uint16_t kFall = 6;
    uint32_t state = ctx.esi, player = R32(kPlayer);
    bool fell = uint16_t(ctx.ebx) == kFall && player && state == R32(player + kPlayerState) && G<float>(state + kHealth) > 0;
    __imp__sub_000AC0A0(ctx, base);
    if (fell && G<float>(state + kHealth) <= 0) game::Achieve("mind_the_gap");
}

// a lock opens, cdecl (player, lock, quietly)
X86_EXTERN_FUNC(__imp__sub_000D0310);
X86_FUNC(sub_000D0310) {
    constexpr uint32_t kLastDigitFound = 0x000D1962;  // returns there when the Decryptor has the whole code
    if (R32(ctx.esp) == kLastDigitFound) game::CountTowards("decryptor");
    __imp__sub_000D0310(ctx, base);
}

// a computer's update, cdecl (computer): its state leaves 0 as the Q-Worm goes in
X86_EXTERN_FUNC(__imp__sub_000D04C0);
X86_FUNC(sub_000D04C0) {
    constexpr uint32_t kState = 0xD0;
    uint32_t computer = R32(ctx.esp + 4);
    bool clean = G<uint16_t>(computer + kState) == 0;
    __imp__sub_000D04C0(ctx, base);
    if (clean && G<uint16_t>(computer + kState)) game::Achieve("q_worm");
}

bool game::KnockedOut(uint32_t character) {
    constexpr uint32_t kType = 0xDB, kTheirHealth = 0x90;
    constexpr uint8_t kCharacter = 2;
    if (!character || G<uint8_t>(character + kType) != kCharacter || std::ranges::find(g_struck, character) == g_struck.end()) return false;
    const uint32_t data = R32(character + kObjectData);
    return data && G<float>(data + kTheirHealth) <= 0;
}

// who has surrendered or is dazed falls to one blow, with no damage counted: what struck them is seen here
void game::SawStruck(uint32_t character, uint32_t round) {
    if (!round || !game::IsCharacter(character) || Down(character)) return;
    std::erase(g_struck, character);
    if (!game::KnifeRound(round) && OnlyKnocksOut(WeaponOf(round))) g_struck.push_back(character);
}

void game::SawContact(uint32_t round) {
    int weapon = WeaponOf(round);
    if (weapon >= kFirstStunner && weapon <= kLastStunner) Achieve("stunning");
}

// the lighter's camera takes a picture by firing a round, which only its objectives' targets mind
void game::SawRoundMade(uint32_t round) {
    constexpr uint32_t kCamera = 0x54, kJustNow = 3;  // frames
    int weapon = WeaponOf(round);
    if (!weapon || G<uint8_t>(Record(weapon) + kBase) != kCamera) return;
    if (R32(R32(round + kObjectData) + kShooter) != R32(kPlayer)) return;
    if (g_kiko_seen && R32(game::kFrameCount) - g_kiko_seen <= kJustNow) Achieve("photo_evidence");
}

void game::SawDrawn(uint32_t mesh, uint32_t object) {
    constexpr uint32_t kFirstOfExchange = 0x07000005, kLastOfExchange = 0x07000008;
    constexpr uint32_t kMeshRecords = 0x2A0E68, kMeshNumber = 0x04, kVertices = 0x08, kIndices = 0x0C;
    struct Model {
        uint32_t vertices, indices;
    };
    constexpr Model kKiko[] = {{0x782, 0x110B}, {0x943, 0x1530}};  // in her party dress
    uint32_t level = R32(kLevel);
    if (level < kFirstOfExchange || level > kLastOfExchange || !mesh || !object || R32(kMultiplayer)) return;
    uint32_t record = R32(kMeshRecords + R32(mesh + kMeshNumber) * 4);
    if (!record) return;
    Model drawn{R32(record + kVertices), R32(record + kIndices)};
    auto same = [&](const Model& m) { return m.vertices == drawn.vertices && m.indices == drawn.indices; };
    if (!std::ranges::any_of(kKiko, same)) return;
    game::SawKiko(object);
    if (InPicture(object)) g_kiko_seen = R32(game::kFrameCount);
}

void game::FeatsFrame() {
    constexpr uint32_t kType = 0xDB;
    constexpr uint8_t kAlive = 3, kDead = 0x12;
    uint32_t player = R32(kPlayer);
    // as a level ends he is freed some frames before he is forgotten
    uint8_t type = player ? G<uint8_t>(player + kType) : 0;
    if (type != kAlive && type != kDead) player = 0;
    if (!player) g_hits.clear();
    // not as he is away for a while, as in a cutscene: who lies there stays warm
    if (g_struck_level != LevelStarts()) g_struck_level = LevelStarts(), g_struck.clear();
    uint32_t state = player ? R32(player + kPlayerState) : 0;
    WatchForDeath(state, state ? G<float>(state + kHealth) : 0);
    WatchHits(R32(game::kFrameCount));
    if (PhotoActive() && ScreenshotJustSaved()) Achieve("say_cheese");
    if (R32(kMultiplayer)) {
        uint32_t level = R32(kLevel), pc_map = PcMapNumber();
        if (player && level != kMenusLevel && !OnCustomMap()) CountOnce("world_is_not_enough", pc_map ? pc_map : level);
        return;
    }
    WatchMoments(player ? R32(kLevel) : 0);
}
