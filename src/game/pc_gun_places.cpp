#include <cmath>
#include <iterator>

#include "core/log.h"
#include "game/level_additions.h"
#include "game/medic_box.h"
#include "game/pc_guns.h"
#include "game/weapon_sets.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// The PC version's guns and the FAMAS in the missions: some lie where the player can find them, and some guards carry one.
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

enum : size_t { kP90, kMac, kMinigun, kFamas = game::kFamas };
struct Place {
    uint32_t level;
    size_t gun;
    uint32_t guards_with;  // the weapon of the guards some of whom have it instead; 0 for none
    uint32_t one_in;
    uint32_t rounds;  // of the one that lies there; 0 for none
    float at[3], turned[3];
};
constexpr float kOnItsSide = 1.571f;
constexpr Place kPlaces[] = {
    // Chain Reaction: by the Delta Repeater
    {0x0700000C, kP90, 0x12, 4, 50, {47.35f, 8.75f, -155.0f}, {0, 0.6f, kOnItsSide}},
    // Phoenix Fire: the stash with the satchels
    {0x07000011, kP90, 0x19, 4, 50, {15.35f, 15.05f, 5.2f}, {0, 0.6f, kOnItsSide}},
    // Countdown: the weapons store's table
    {0x07000014, kP90, 0x14, 5, 50, {-35.18f, 2.03f, 32.5f}, {0, 1.9f, kOnItsSide}},
    // The Nightshift: the helicopter's seat, by the golf bag with the rocket launcher
    {0x0700000B, kP90, 0x19, 4, 50, {1.7f, 58.8f, 42.0f}, {0, 0.3f, kOnItsSide}},
    // Double Cross: guards alone in the first part, and by the sniper rifle in the second
    {0x07000001, kMac, 0x12, 4, 0, {}, {}},
    {0x07000002, kMac, 0x12, 4, 64, {-74.3f, 5.62f, 23.2f}, {0, 0.6f, kOnItsSide}},
    // Phoenix Fire: by the SG 552 and the Desert Eagle
    {0x07000012, kFamas, 0x19, 4, 75, {5.95f, 0.525f, 20.05f}, {0, 0.15f, kOnItsSide}},
    // Countdown, the last before the Moon: on the floor by the crates, as it is out of reach on top of them
    {0x07000016, kMinigun, 0, 0, 200, {3.72f, -0.075f, -133.1f}, {0, 0, kOnItsSide}},
};

// a gun fights as its lender does, and a record that is not lent as the game has it
void LikeTheirLenders() {
    static uint8_t own[std::size(kTables)][game::kPcGuns][2];
    static bool kept = false;
    for (bool back : {true, false})  // two guns may have one record, in different levels
        for (size_t t = 0; t < std::size(kTables); t++)
            for (size_t gun = 0; gun < game::kPcGuns; gun++)
                for (uint32_t mode : {0u, 1u}) {
                    if (mode && gun != kFamas) continue;
                    const uint32_t table = kTables[t].at - kTables[t].first, record = game::MissionRecord(gun) + mode;
                    if (back && !kept) own[t][gun][mode] = G<uint8_t>(table + record);
                    else if (back) G<uint8_t>(table + record) = own[t][gun][mode];
                    else if (uint32_t lender = game::MissionGunLender(gun)) G<uint8_t>(table + record) = G<uint8_t>(table + lender);
                }
    kept = true;
}

void ArmGuards(const Place& place, uint32_t list, uint32_t size) {
    uint32_t seen = 0, armed = 0;
    for (uint32_t r = list, end = list + size; r + kFixedSize <= end;) {
        uint32_t traits = R32(r + kTraitCount);
        for (uint32_t i = 0; G<uint16_t>(r + kKind) == kGuard && i < traits; i++) {
            uint32_t pair = r + kFixedSize + i * 8;
            if (R32(pair) != kGuardWeapon || R32(pair + 4) != place.guards_with) continue;
            if (++seen % place.one_in) continue;
            W32(pair + 4, game::MissionRecord(place.gun));
            armed++;
        }
        r += kFixedSize + traits * 8;
    }
    LOGR("pc guns: %u of %u guards carry gun %u", armed, seen, uint32_t(place.gun));
}

void Lay(X86Context& ctx, const Place& place) {
    static const uint32_t at = mem::AllocSystem(sizeof place.at + sizeof place.turned);
    for (uint32_t i = 0; i < 3; i++) {
        G<float>(at + i * 4) = place.at[i];
        G<float>(at + 12 + i * 4) = place.turned[i];
    }
    kernel::CallGuest(ctx, kLayWeapon,
                      {at, at + 12, 0, game::MissionGunMesh(place.gun), 0, game::MissionRecord(place.gun), place.rounds, 0,
                       0xFFFF, 1, 0, 0, 0});
}

}  // namespace

// the second pass over a level's things, cdecl (the list's size, the list, the level is loaded)
X86_EXTERN_FUNC(__imp__sub_000A66F0);
X86_FUNC(sub_000A66F0) {
    static const uint32_t our_size_at = mem::AllocSystem(4);
    const uint32_t args = ctx.esp + 4, own_size_at = R32(args), own_list = R32(args + 4);
    uint32_t list = own_list, size = R32(own_size_at);
    game::AddLevelThings(list, size);  // the pass goes over ours too, as the first one did
    if (list != own_list) W32(our_size_at, size), W32(args, our_size_at), W32(args + 4, list);
    const uint32_t loaded = R32(ctx.esp + 12);
    const X86Context before = ctx;
    if (loaded && !R32(kMultiplayer)) game::LendMissionGuns(ctx);
    if (loaded) LikeTheirLenders();
    ctx = before;
    auto here = [&](const Place& place) {
        return loaded && place.level == R32(kLevel) && game::MissionGunLender(place.gun);
    };
    for (const Place& place : kPlaces)
        if (here(place) && place.guards_with && size > 4) ArmGuards(place, list + 4, size - 4);
    if (size > 4) game::ShareWeaponPlaces(list + 4, size - 4);
    if (loaded && size > 4) game::PlanMedicBoxes(ctx, list + 4, size - 4);
    __imp__sub_000A66F0(ctx, base);
    game::PutBackWeaponPlaces();
    game::LayMoreWeapons(ctx);
    if (loaded) game::LayMedicBox(ctx);
    const X86Context after = ctx;
    for (const Place& place : kPlaces)
        if (here(place) && place.rounds) Lay(ctx, place);
    ctx = after;
    W32(args, own_size_at), W32(args + 4, own_list);
}
