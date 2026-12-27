#include "game/radar_reveal.h"

#include <algorithm>
#include <array>
#include <chrono>

#include "common/match_slots.h"
#include "game/bones.h"
#include "game/knife.h"
#include "game/name_colours.h"
#include "game/pc_guns.h"
#include "kernel/memory.h"

namespace {

using bones::V;
using kernel::G;
using kernel::R32;
namespace slots = match_slots;

// weapon records
constexpr uint32_t kWeapons = 0x18CFA0, kWeaponSize = 0x10C, kWeaponCount = 0x5F;
constexpr uint32_t kFlags = 0x68;
constexpr uint32_t kNoiseless = 0x80;  // the silenced modes, the SG 552 Commando, the crossbow and the covert sniper rifle
constexpr uint32_t kUnarmed = 0x01, kFirstThrown = 0x34, kLastThrown = 0x41, kFirstGadget = 0x47;

// objects
constexpr uint32_t kPosition = 0x24, kYaw = 0x40, kType = 0xDB;
constexpr uint8_t kDeadPlayer = 0x12;

// views, a player's own while they are not watching another
constexpr uint32_t kViews = 0x1F661C, kViewForward = 0x128, kViewAt = 0x138;
constexpr uint32_t kHumans = 0x260044;

constexpr float kAhead = 0.7071f;  // the cosine of the half of the cone the modern radars draw
constexpr float kBeside = 1.0f;    // metres: that near, ahead or not
constexpr uint64_t kLookEvery = 100, kSeenFor = 300;  // ms
constexpr uint64_t kReveal = uint64_t(game::kRevealSeconds * 1000);

enum class Noise { None, Silenced, Loud };

struct Fired {
    uint64_t loud = 0, silenced = 0;
};
std::array<Fired, slots::kAll> g_fired;

struct Look {
    uint64_t next = 0, seen = 0;
};
std::array<std::array<Look, slots::kAll>, slots::kAll> g_looks;

uint64_t NowMs() {
    using namespace std::chrono;
    return uint64_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

uint32_t Object(uint32_t slot) { return R32(slots::kObjects + slot * slots::kSize); }

bool IsPlayer(uint32_t object) {
    uint8_t type = G<uint8_t>(object + kType);
    return type == bones::kPlayer || type == kDeadPlayer;
}

// a computer player's place is at its feet, a player's at its middle
V Middle(uint32_t object) { return G<V>(object + kPosition) + bones::kUp * (IsPlayer(object) ? 0.0f : 0.8f); }

Noise NoiseOf(uint32_t record) {
    if (record < kWeapons || record >= kWeapons + kWeaponCount * kWeaponSize) return Noise::None;
    uint32_t weapon = (record - kWeapons) / kWeaponSize;
    // the PC's and RetroWars's guns may be in the knife's record or a gadget's
    if (game::PcGunAt(weapon) < 0) {
        bool thrown = weapon >= kFirstThrown && weapon <= kLastThrown;
        if (weapon <= kUnarmed || thrown || weapon == game::kKnifeRecord || weapon >= kFirstGadget) return Noise::None;
    }
    return R32(record + kFlags) & kNoiseless ? Noise::Silenced : Noise::Loud;
}

// where the slot's player looks from, and which way
void Eyes(uint32_t slot, uint32_t object, V& at, V& way) {
    uint32_t view = slot < std::min<uint32_t>(R32(kHumans), slots::kPeople) ? R32(kViews + slot * 4) : 0;
    if (view) {
        at = G<V>(view + kViewAt);
        way = bones::Unit(G<V>(view + kViewForward));
        return;
    }
    constexpr float kEyes = 0.6f;  // over the middle
    float yaw = G<float>(object + kYaw);
    at = Middle(object) + bones::kUp * kEyes;
    way = {std::sin(yaw), 0, std::cos(yaw)};
}

// nothing of the level between; a ray that starts from a computer player's object meets nothing, so theirs start from
// its room
bool Clear(X86Context& ctx, uint32_t viewer, V from, V to) {
    return !(IsPlayer(viewer) ? bones::Ray(ctx, viewer, from, to, bones::kLevelOnly)
                              : bones::RayFrom(ctx, R32(viewer + bones::kRoom), from, to, bones::kLevelOnly)).met;
}

bool InSight(X86Context& ctx, uint32_t viewer, uint32_t own, uint32_t object) {
    V eyes, way;
    Eyes(viewer, own, eyes, way);
    V middle = Middle(object), to = middle - eyes;
    float far = bones::Length(to);
    if (!bones::Finite(eyes) || !bones::Finite(to) || far > game::kSightReach) return false;
    if (far > kBeside && bones::Dot(to, way) < far * kAhead) return false;
    if (!R32(own + bones::kRoom)) return false;
    constexpr float kHead = 0.6f;  // over the middle
    const X86Context before = ctx;
    bool clear = Clear(ctx, own, eyes, middle + bones::kUp * kHead) || Clear(ctx, own, eyes, middle);
    ctx = before;
    return clear;
}

}  // namespace

void game::NoteGunfire(uint32_t shooter, uint32_t record) {
    if (!shooter) return;
    Noise noise = NoiseOf(record);
    if (noise == Noise::None) return;
    for (uint32_t slot = 0; slot < slots::kAll; slot++)
        if (Object(slot) == shooter) (noise == Noise::Loud ? g_fired[slot].loud : g_fired[slot].silenced) = NowMs();
}

bool game::RevealedTo(X86Context& ctx, uint32_t viewer, uint32_t other) {
    if (viewer >= slots::kAll || other >= slots::kAll) return false;
    if (viewer == other || !RadarEnemy(viewer, other)) return true;
    uint32_t own = Object(viewer), object = Object(other);
    if (!own || !object) return false;
    const uint64_t now = NowMs();
    const Fired& fired = g_fired[other];
    if (now - fired.loud < kReveal) return true;
    if (now - fired.silenced < kReveal && bones::Length(Middle(object) - Middle(own)) <= kSilencedReach) return true;
    Look& look = g_looks[viewer][other];
    if (now >= look.next) {
        look.next = now + kLookEvery;
        if (InSight(ctx, viewer, own, object)) look.seen = now;
    }
    return now - look.seen < kSeenFor;
}
