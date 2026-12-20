#include "common/driving_cheats.h"

#include <utility>

#include "common/guest_call.h"
#include "common/options.h"
#include "common/save_keep.h"
#include "core/log.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// The cheats chosen as default.xbe's menus started the mission, applied as their buttons in the pause menu (0xD9140)
// would. Most are bits of two words, the armour a multiple of the car's own. The two for Enemies Vanquished load another
// mission or car, so they are set before the first load.
namespace {

using kernel::R32;

constexpr uint32_t kFlags = 0x244530;
constexpr uint32_t kRaceOver = 0x80;  // the bonus race: back to the menus after it
constexpr uint32_t kSuv = 0x100;      // jungle_truck for the Vanquish, and back to the menus after it
constexpr uint32_t kFourMissiles = 0x08;  // Q's upgrade won: the weapons (0xBAD30) fire missiles four at a time
constexpr uint32_t kExplosiveShots = 0x1000;
constexpr uint32_t kBerserkFlags = 0x3006;  // those, unlimited ammo, health kept full, and berserk's own
constexpr uint32_t kRaceFlags = 0x244534;
constexpr uint32_t kDouble = 1;
constexpr uint32_t kTrails = 2;
constexpr uint32_t kMission = 0x244504;  // 1 to 8, in its low byte
constexpr uint32_t kVanquishMission = 6;
constexpr uint32_t kRaceMission = 8;
constexpr uint32_t kSetArmour = 0xB6690;  // thiscall (times the car's own), of the player

constexpr uint32_t kGameSpeed = 0x1E520C;    // its +0x20 a float, 1 unless double

uint32_t g_race_given = 0;  // of kRaceFlags, which the game never clears by itself
save::Keep g_keep{g_race_given};

// The number the mission list starts this one by. Island Infiltration is three missions, and the race is in place of
// Enemies Vanquished.
uint32_t ListedMission() {
    uint32_t mission = R32(kMission) & 0xFF;
    if (mission == 4 || mission == 7) return 3;
    return mission == kRaceMission ? kVanquishMission : mission;
}

uint32_t On() {
    const auto& o = game::Opt();
    return o.driving_mission && (o.driving_mission & 0xFF) == ListedMission() ? o.driving_cheats : 0;
}

uint32_t ArmourTimes() {
    if (On() & game::kQuadrupleArmour) return 4;
    if (On() & game::kTripleArmour) return 3;
    return On() & game::kDoubleArmour ? 2 : 0;
}

}  // namespace

// the mission's name from the launch data's number, once as the image starts
X86_EXTERN_FUNC(__imp__sub_000596A0);
X86_FUNC(sub_000596A0) {
    if (game::Opt().two_missiles && R32(kFlags) & kFourMissiles) {
        kernel::W32(kFlags, R32(kFlags) & ~kFourMissiles);
        LOGR("cheats: two missiles at a time, as asked");
    }
    if ((R32(kMission) & 0xFF) == kVanquishMission && On() & game::kVanquishCheats) {
        bool race = On() & game::kBonusRace;
        if (race) kernel::W32(kMission, kRaceMission);
        kernel::W32(kFlags, R32(kFlags) | (race ? kRaceOver : kSuv));
        LOGR("cheats: Enemies Vanquished %s", race ? "as the bonus race" : "with the SUV");
    }
    __imp__sub_000596A0(ctx, base);
}

// the player's health and armour as a mission starts, thiscall
X86_EXTERN_FUNC(__imp__sub_000B67F0);
X86_FUNC(sub_000B67F0) {
    uint32_t player = ctx.ecx;
    __imp__sub_000B67F0(ctx, base);
    uint32_t on = On();
    if (uint32_t given = std::exchange(g_race_given, 0)) {  // for the mission before
        kernel::W32(kRaceFlags, R32(kRaceFlags) & ~given);
        if (uint32_t speed = R32(kGameSpeed); speed && given & kDouble) kernel::G<float>(speed + 0x20) = 1.0f;
    }
    if (!on) return;
    uint32_t flags = 0, race = 0;
    if (on & game::kBerserk) flags |= kBerserkFlags, race |= kDouble | kTrails;
    if (on & game::kSuperBullets) flags |= kExplosiveShots;
    if (on & game::kDoubleSpeed) race |= kDouble;
    if (on & game::kSpeedTrails) race |= kTrails;
    kernel::W32(kFlags, R32(kFlags) | flags);
    g_race_given = race & ~R32(kRaceFlags);
    kernel::W32(kRaceFlags, R32(kRaceFlags) | race);
    if (uint32_t times = ArmourTimes()) game::CallThis(ctx, kSetArmour, player, {times});
    LOGR("cheats: driving with %X, armour times %u", on, ArmourTimes());
}
