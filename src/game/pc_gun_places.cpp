#include <cmath>
#include <iterator>

#include "core/log.h"
#include "game/pc_guns.h"
#include "game/weapon_sets.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// The PC version's P90 in the missions: some lie where the player can find them, and some of Drake's guards carry one.
// A level's things are a list of records, and the second pass over it (0xA66F0), after all the level's files are
// loaded, makes the guards and the weapons that lie about: the guards' records are changed right before it, and ours
// are laid down right after.
namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kLevel = 0x1F6588;
constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kLayWeapon = 0xA7380;  // what a lying weapon's record calls

// a thing's record
constexpr uint32_t kKind = 0x08;         // word
constexpr uint32_t kTraitCount = 0x48;   // then pairs: the trait and its value
constexpr uint32_t kFixedSize = 0x4C;
constexpr uint32_t kGuard = 0x0F;
constexpr uint32_t kGuardWeapon = 9;

// the game's tables by weapon that its records do not hold, a byte each: how a guard fights with it and what it is
struct Table {
    uint32_t at;
    uint32_t first;  // the weapon the first byte is for
} constexpr kTables[] = {{0x429B0, 0}, {0x1EB18, 1}, {0x1EE0C, 1}};

struct Place {
    uint32_t level;
    float at[3], turned[3];
    uint32_t guards_with;  // the weapon of the guards some of whom have a P90 instead
    uint32_t one_in;
};
constexpr float kOnItsSide = 1.571f;
constexpr Place kPlaces[] = {
    // Chain Reaction: by the Delta Repeater
    {0x0700000C, {47.35f, 8.75f, -155.0f}, {0, 0.6f, kOnItsSide}, 0x12, 4},
    // Phoenix Fire: the stash with the satchels
    {0x07000011, {15.35f, 15.05f, 5.2f}, {0, 0.6f, kOnItsSide}, 0x19, 4},
    // Countdown: the weapons store's table
    {0x07000014, {-35.18f, 2.03f, 32.5f}, {0, 1.9f, kOnItsSide}, 0x14, 5},
    // The Nightshift: the helicopter's seat, by the golf bag with the rocket launcher
    {0x0700000B, {1.7f, 58.8f, 42.0f}, {0, 0.3f, kOnItsSide}, 0x19, 4},
};
constexpr uint32_t kRounds = 50;

void LikeItsLender() {
    for (const Table& t : kTables)
        G<uint8_t>(t.at + game::kMissionGun - t.first) = G<uint8_t>(t.at + game::MissionGunLender() - t.first);
}

void ArmGuards(const Place& place, uint32_t list, uint32_t size) {
    uint32_t seen = 0, armed = 0;
    for (uint32_t r = list, end = list + size; r + kFixedSize <= end;) {
        uint32_t traits = R32(r + kTraitCount);
        for (uint32_t i = 0; G<uint16_t>(r + kKind) == kGuard && i < traits; i++) {
            uint32_t pair = r + kFixedSize + i * 8;
            if (R32(pair) != kGuardWeapon || R32(pair + 4) != place.guards_with) continue;
            if (++seen % place.one_in) continue;
            W32(pair + 4, game::kMissionGun);
            armed++;
        }
        r += kFixedSize + traits * 8;
    }
    LOGR("pc guns: %u of %u guards carry the P90", armed, seen);
}

void Lay(X86Context& ctx, const Place& place, uint32_t mesh) {
    static const uint32_t at = mem::AllocSystem(sizeof place.at + sizeof place.turned);
    for (uint32_t i = 0; i < 3; i++) {
        G<float>(at + i * 4) = place.at[i];
        G<float>(at + 12 + i * 4) = place.turned[i];
    }
    kernel::CallGuest(ctx, kLayWeapon,
                      {at, at + 12, 0, mesh, 0, game::kMissionGun, kRounds, 0, 0xFFFF, 1, 0, 0, 0});
}

}  // namespace

// the second pass over a level's things, cdecl (the list's size, the list, the level is loaded)
X86_EXTERN_FUNC(__imp__sub_000A66F0);
X86_FUNC(sub_000A66F0) {
    uint32_t size = R32(R32(ctx.esp + 4)), list = R32(ctx.esp + 8), loaded = R32(ctx.esp + 12);
    const X86Context before = ctx;
    uint32_t mesh = loaded && !R32(kMultiplayer) ? game::LendMissionGun(ctx) : 0;
    ctx = before;
    const Place* place = nullptr;
    for (const Place& p : kPlaces)
        if (mesh && p.level == R32(kLevel)) place = &p;
    if (mesh) LikeItsLender();
    if (place && size > 4) ArmGuards(*place, list + 4, size - 4);
    if (size > 4) game::ShareWeaponPlaces(list + 4, size - 4);
    __imp__sub_000A66F0(ctx, base);
    game::PutBackWeaponPlaces();
    if (!place) return;
    const X86Context after = ctx;
    Lay(ctx, *place, mesh);
    ctx = after;
}
