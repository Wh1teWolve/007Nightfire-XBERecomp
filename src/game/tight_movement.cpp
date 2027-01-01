// Tighter Movement, from 007 Nightfire Remastered (third_party/nightfire_remastered/LICENSE): jumps as high as the
// game's with a quicker rise and fall, and grenades that fly faster and go off sooner. Always on, the same on every copy
// of a LAN or online match. The frag, stun and smoke grenades have a throw of their own, faster and further, a little above where it is
// aimed so that they arc, and quicker than the game's in all: faster, and falling faster along the same path. Their
// fuses are shortened as the remote mine's.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "game/crouch_height.h"
#include "game/exploding_arrows.h"
#include "game/explosions.h"
#include "game/feats.h"
#include "game/knife.h"
#include "game/lan_match.h"
#include "game/match_poses.h"
#include "game/match_stats.h"
#include "game/pc_guns.h"
#include "game/pc_water.h"
#include "game/radar_reveal.h"
#include "game/scope_recoil.h"
#include "game/weapon_fixes.h"
#include "common/save_keep.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr float kGravityScale = 1.6f;
constexpr uint32_t kGravity = 0x1F664C;  // the y of the vector at 0x1F6648, which players and thrown weapons fall by

constexpr uint32_t kObjectData = 0xBC;
constexpr uint32_t kPosture = 0xD2;  // s16
constexpr int16_t kStanding = 0;
constexpr int16_t kCrouching = 4;
// the controller
constexpr uint32_t kRise = 0x40;      // upwards speed
constexpr uint32_t kAirborne = 0x8DC;  // byte, 1 once a jump starts

// a round's data
constexpr uint32_t kSpeed = 0xD0;
constexpr uint32_t kFuse = 0xD4;  // frames left
constexpr float kThrowScale = 1.5f;
constexpr float kFuseScale = 0.7f;
// weapon records start with their number: the grenades, the remote mine after them stays as it is
constexpr uint16_t kFirstGrenade = 52;
constexpr uint16_t kLastGrenade = 55;
constexpr uint16_t kFrag = 52;
constexpr uint16_t kLastThrown = 54;  // the stun and smoke grenades are thrown as the frag is
// the throw's path is the same at any pace when speed goes up by k and gravity by k squared: this one is 1.4 times
// as quick as a throw of 1.6 under the game's gravity, which arced well but floated
constexpr float kFragPace = 1.4f;
constexpr float kFragThrow = 1.6f * kFragPace;
constexpr float kFragGravity = kFragPace * kFragPace;
constexpr float kFragLift = 0.17f;  // radians up from where it is aimed, about 10 degrees
constexpr float kFragSteepest = 1.4f;
constexpr uint32_t kDirection = 0x00;  // a round's way, a unit vector

std::array<uint32_t, 16> g_grenades{};  // in flight, the oldest replaced
size_t g_next = 0;
std::array<uint32_t, 16> g_frags{};  // in flight, as g_grenades
size_t g_next_frag = 0;
save::Keep g_keep{g_grenades, g_next, g_frags, g_next_frag};

// not in water, on a ladder or a cable
bool OnFoot(uint32_t object) {
    if (!object) return false;
    int16_t posture = G<int16_t>(object + kPosture);
    return posture == kStanding || posture == kCrouching;
}

bool Grenade(uint32_t object) {
    for (uint32_t g : g_grenades)
        if (g && g == object) return true;
    return false;
}

bool Frag(uint32_t object) {
    for (uint32_t g : g_frags)
        if (g && g == object) return true;
    return false;
}

// a thrown grenade's way turned up a little, so that thrown level it arcs
void Lift(uint32_t data) {
    float* way = &G<float>(data + kDirection);
    float level = std::hypot(way[0], way[2]);
    if (level < 1e-4f) return;
    float aimed = std::atan2(way[1], level);
    float up = std::max(std::min(aimed + kFragLift, kFragSteepest), aimed);
    float k = std::cos(up) / level;
    way[0] *= k, way[2] *= k, way[1] = std::sin(up);
}

// gravity scaled while it is in scope
class Heavier {
public:
    explicit Heavier(bool on, float scale = kGravityScale) : was_(G<float>(kGravity)), on_(on) {
        if (on_) G<float>(kGravity) = was_ * scale;
    }
    ~Heavier() {
        if (on_) G<float>(kGravity) = was_;
    }

private:
    float was_;
    bool on_;
};

}  // namespace

// a jump starts (eax the controller, ecx the object): the speed that keeps its height under the scaled gravity
X86_EXTERN_FUNC(__imp__sub_000A9990);
X86_FUNC(sub_000A9990) {
    uint32_t controller = ctx.eax;
    bool tight = OnFoot(ctx.ecx);
    bool grounded = tight && G<uint8_t>(controller + kAirborne) == 0;
    __imp__sub_000A9990(ctx, base);
    if (grounded && G<uint8_t>(controller + kAirborne) == 1) G<float>(controller + kRise) *= std::sqrt(kGravityScale);
}

// a player's movement and fall, cdecl (object)
X86_EXTERN_FUNC(__imp__sub_000AB5D0);
X86_FUNC(sub_000AB5D0) {
    uint32_t object = R32(ctx.esp + 4);
    game::PcMapMoving(ctx, object);
    {
        Heavier heavier(OnFoot(object));
        game::SmoothHeight smooth(object, true);
        __imp__sub_000AB5D0(ctx, base);
    }
    game::EyesWithLegs(object);
    game::PcMapMoved(ctx, object);
    game::KnifeLunged(ctx, object);
}

// What the others are to hear of a round of a person here, which is made without a sound: the first-person figure's
// animation has a carried weapon's, and a fixed gun's or a mini vehicle's own code plays it beside. By where the round
// is made from; 0 for none.
uint32_t SoundForOthers(const X86Context& ctx, uint32_t record) {
    constexpr uint32_t kCarried = 0xBB1F6, kFixedGun = 0x284D2, kHelicopterGun = 0x279B4, kHelicopterMissile = 0x27AD2, kTankGun = 0x26549;
    constexpr uint32_t kOfPellets = 0x30, kShotSound = 0x60, kNone = 0xFFFF, kNoShot = 0x5EF;
    constexpr uint32_t kLauncher = 0x2A, kLauncherShot = 0x40C;  // whose record has none
    switch (R32(ctx.esp)) {
        case kCarried: {
            if (!record || R32(ctx.esp + kOfPellets)) return 0;  // once for all the pellets of a shot
            const uint32_t sound = R32(record + kShotSound) & 0xFFFF;
            if (!sound && G<uint16_t>(record + 2) == kLauncher) return kLauncherShot;
            return sound == kNoShot ? 0 : sound;
        }
        case kFixedGun: return (ctx.ebx & 0xFFFF) == kNone ? 0 : ctx.ebx & 0xFFFF;
        case kHelicopterGun: return 0x5DF;
        case kHelicopterMissile: return 0x10C;
        case kTankGun: return 0x10A;
    }
    return 0;
}

// a round is made, cdecl (?, owner, shooter, weapon record, origin, direction, sound): its object
X86_EXTERN_FUNC(__imp__sub_000211F0);
X86_FUNC(sub_000211F0) {
    uint32_t record = R32(ctx.esp + 0x10);
    if (game::AimMelee(ctx)) return kernel::Return(ctx, 0, 0);
    kernel::W32(ctx.esp + 0x10, game::KnifeStrikeRecord(record));
    game::LanRound shot{R32(ctx.esp + 8), record, R32(ctx.esp + 0x14), R32(ctx.esp + 0x18), R32(ctx.esp + 0x1C)};
    // a computer player's rounds are made without a sound, which its own code plays after them (0x67BBF): told with the
    // first of a shot, for the other copies to have it
    constexpr uint32_t kOfComputer = 0x67B19, kShotSound = 0x60, kNoShot = 0x5EF;
    const bool of_computer = R32(ctx.esp) == kOfComputer && !uint16_t(ctx.ebx);
    if (of_computer && record)
        if (uint32_t sound = R32(record + kShotSound) & 0xFFFF; sound && sound != kNoShot) shot.sound = sound;
    if (uint32_t sound = SoundForOthers(ctx, record)) shot.sound = sound;
    if (!game::LanMayShoot(shot.shooter)) return kernel::Return(ctx, 0, 0);
    if (game::KnifeStrikeRecord(record) != record) game::KnifeStrikeMade(shot.shooter);
    __imp__sub_000211F0(ctx, base);
    game::KnifeStruck(record, ctx.eax);
    game::LanShot(shot);
    game::MatchRound(ctx.eax, shot.shooter, record, shot.origin);
    game::ScopeShot(shot.shooter, record);
    game::PcGunShot(shot.shooter);
    game::NoteGunfire(shot.shooter, shot.record);
    if (of_computer) game::SniperFlash(record, shot.origin);
    uint32_t object = ctx.eax;
    if (!object) return;
    game::SawRoundMade(object);
    game::StatsRound(object, shot.shooter, record);
    // the object may be a spent grenade's, made again
    for (uint32_t& g : g_grenades)
        if (g == object) g = 0;
    for (uint32_t& g : g_frags)
        if (g == object) g = 0;
    uint16_t weapon = record ? G<uint16_t>(record) : 0;
    bool grenade = weapon >= kFirstGrenade && weapon <= kLastGrenade;
    uint32_t data = R32(object + kObjectData);
    if (!grenade || !data) return;
    if (weapon >= kFrag && weapon <= kLastThrown) {
        Lift(data);
        G<float>(data + kSpeed) *= kFragThrow;
        G<float>(data + kFuse) *= kFuseScale;
        g_frags[g_next_frag] = object;
        g_next_frag = (g_next_frag + 1) % g_frags.size();
        return;
    }
    G<float>(data + kSpeed) *= kThrowScale;
    G<float>(data + kFuse) *= kFuseScale;
    g_grenades[g_next] = object;
    g_next = (g_next + 1) % g_grenades.size();
}

// A match's timed charge that is shot goes off at once. The game has the rounds that meet one in its list, for the
// gadgets that take its time away; the same on every copy of an online match, which all have each other's rounds.
static void ChargeShot(uint32_t object) {
    constexpr uint32_t kMatch = 0x260018, kRecord = 0x38, kFamily = 0x02, kState = 0xD0, kHits = 0xAC, kNextHit = 0x04;
    constexpr uint32_t kHitRound = 0x4C, kType = 0xDB;
    constexpr uint16_t kCharge = 0x3B, kStuck = 3, kLasers[] = {0x4E, 0x4F};
    constexpr uint8_t kRound = 5;
    const uint32_t data = object && R32(kMatch) ? R32(object + kObjectData) : 0, record = data ? R32(data + kRecord) : 0;
    if (!record || G<uint16_t>(record + kFamily) != kCharge || G<uint16_t>(object + kState) != kStuck) return;
    for (uint32_t hit = R32(object + kHits); hit; hit = R32(hit + kNextHit)) {
        const uint32_t round = R32(hit + kHitRound);
        if (!round || round == object || G<uint8_t>(round + kType) != kRound) continue;
        const uint32_t by = R32(round + kObjectData) ? R32(R32(round + kObjectData) + kRecord) : 0;
        if (!by || std::ranges::find(kLasers, G<uint16_t>(by + kFamily)) != std::end(kLasers)) continue;
        G<float>(data + kFuse) = 0;
        return;
    }
}

// The game draws a streak only for the rounds of computer players, and only of some guns. In a match all bullets have
// one, by a flag of the weapon's that asks for it whoever fires.
class Streak {
public:
    explicit Streak(uint32_t object) {
        constexpr uint32_t kRecord = 0x38, kFlags = 0x6C, kAlways = 0x1000;
        const uint32_t record = game::LeavesStreak(object) ? R32(R32(object + kObjectData) + kRecord) : 0;
        if (!record) return;
        at_ = record + kFlags, was_ = R32(at_);
        G<uint32_t>(at_) = was_ | kAlways;
    }
    ~Streak() { if (at_) G<uint32_t>(at_) = was_; }
    Streak(const Streak&) = delete;
    Streak& operator=(const Streak&) = delete;

private:
    uint32_t at_ = 0, was_ = 0;
};

// a round's update, cdecl (object)
X86_EXTERN_FUNC(__imp__sub_00023670);
X86_FUNC(sub_00023670) {
    uint32_t object = R32(ctx.esp + 4);
    ChargeShot(object);
    game::ArrowStep(ctx, object);
    Heavier heavier(Grenade(object) || Frag(object), Frag(object) ? kFragGravity : kGravityScale);
    const Streak streak(object);
    __imp__sub_00023670(ctx, base);
}
