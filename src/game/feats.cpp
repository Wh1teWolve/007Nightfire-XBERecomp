#include "game/feats.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "common/achievements.h"
#include "common/screenshot.h"
#include "game/character_hit.h"
#include "game/fpsfixes/step.h"
#include "game/pc_maps.h"
#include "game/photo_mode.h"
#include "kernel/kernel.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kLevel = 0x1F658C;
constexpr uint32_t kMenusLevel = 0x07000048;
constexpr uint32_t kMission = 0x25FE20;  // the one being played, its first level

// player 1
constexpr uint32_t kPlayer = 0x1F6654;
constexpr uint32_t kView = 0x1F661C;
constexpr uint32_t kVisionMode = 0x206;  // u16, in the view
constexpr uint16_t kXray = 3;
constexpr uint32_t kPosition = 0x24;  // an object's
constexpr uint32_t kObjectData = 0xBC;
constexpr uint32_t kPlayerState = 0xBC;  // what he carries and his health
constexpr uint32_t kHealth = 0x824;      // float, of 100
constexpr uint32_t kArmour = 0x840;
constexpr uint32_t kSlots = 0x15C;  // a weapon's, the rounds in it first, u16
constexpr uint32_t kSlotSize = 12;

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
constexpr uint32_t kSilenced = 0x500000F;
constexpr int kBareHands = 0x01;
constexpr int kGoldenGun = 0x42;
constexpr int kOddjobsHat = 0x45;
constexpr int kFirstStunner = 0x4A;
constexpr int kLastStunner = 0x4D;

constexpr uint32_t kLastWeapon = 0x5E;

constexpr float kLongShot = 60;         // meters
constexpr uint32_t kDiesWithin = 90;    // frames: a death shows a few after its hit
constexpr float kFullHealth = 100;
constexpr float kBarelyAlive = 10;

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

// the mission as played since it was chosen
struct Run {
    uint32_t mission = 0;
    bool played = false;  // player 1 was in it, here rather than in Driving.xbe
    bool died = false;
    bool hurt = false;
    uint32_t frame = 0;
    float health = 0;
    float armour = 0;
};
Run g_run;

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

void Killed(const Hit& hit) {
    game::CountTowards("licence_to_kill");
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

void WatchRun(uint32_t player) {
    uint32_t mission = R32(kMission);
    if (mission != g_run.mission || R32(kLevel) == kMenusLevel) g_run = {.mission = mission};
    uint32_t state = player ? R32(player + kPlayerState) : 0;
    if (!state) return;
    float health = G<float>(state + kHealth), armour = G<float>(state + kArmour);
    g_run.played = true;
    g_run.died |= health <= 0;
    uint32_t frame = R32(game::kFrameCount);
    if (frame < g_run.frame) {  // a level starts and sets them
        if (R32(kLevel) == mission) g_run.hurt = health < kFullHealth;  // from the beginning, or a checkpoint there
    } else {
        g_run.hurt |= health < g_run.health || armour < g_run.armour;
    }
    g_run.frame = frame;
    g_run.health = health;
    g_run.armour = armour;
}

void MissionDone() {
    if (!g_run.played) return;
    if (g_run.died) game::Achieve("only_live_twice");
    if (!g_run.hurt) game::Achieve("no_time_to_die");
    if (g_run.health > 0 && g_run.health <= kBarelyAlive) game::Achieve("die_another_day");
}

}  // namespace

// a blast reaches a character (who, blast), cdecl
X86_EXTERN_FUNC(__imp__sub_00031F80);
X86_FUNC(sub_00031F80) {
    uint32_t who = R32(ctx.esp + 4), blast = R32(ctx.esp + 8), player = R32(kPlayer);
    if (blast && player && R32(blast + kBlastShooter) == player && Target(who)) {
        uint32_t frame = R32(game::kFrameCount);
        float at = G<float>(blast + kBlastPosition);
        if (frame != g_blast.frame || at != g_blast.at) g_blast = {g_blast.number + 1, frame, at, 0};
        Hit hit = NewHit(who);
        hit.blast = g_blast.number;
        Remember(hit);
    }
    __imp__sub_00031F80(ctx, base);
}

void game::SawHit(uint32_t character, uint32_t round) {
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

void game::SawContact(uint32_t round) {
    int weapon = WeaponOf(round);
    if (weapon >= kFirstStunner && weapon <= kLastStunner) Achieve("stunning");
}

void game::FeatsFrame() {
    uint32_t player = R32(kPlayer);
    if (!player) g_hits.clear();
    WatchHits(R32(game::kFrameCount));
    if (PhotoActive() && ScreenshotJustSaved()) Achieve("say_cheese");
    if (R32(kMultiplayer)) {
        uint32_t level = R32(kLevel), pc_map = PcMapNumber();
        if (player && level != kMenusLevel) CountOnce("world_is_not_enough", pc_map ? pc_map : level);
        return;
    }
    if (MissionResultsUp()) return MissionDone();
    WatchRun(player);
}
