#pragma once
#include <cstdint>

// The driving missions' cheats, which Driving.xbe takes as buttons in its pause menu. The page
// that starts a driving mission (src/game/driving_start.cpp) keeps those chosen in Options::driving_cheats, for the one
// mission in driving_mission, and src/driving/cheats.cpp applies them as it starts.
namespace game {

enum DrivingCheat : uint32_t {
    kDoubleSpeed = 1 << 0,
    kSpeedTrails = 1 << 1,
    kBerserk = 1 << 2,
    kSuperBullets = 1 << 3,
    kDoubleArmour = 1 << 4,
    kTripleArmour = 1 << 5,
    kQuadrupleArmour = 1 << 6,
    kBonusRace = 1 << 7,  // in place of Enemies Vanquished
    kDriveSuv = 1 << 8,   // in Enemies Vanquished
};
// only one of each of these can be on
inline constexpr uint32_t kArmourCheats = kDoubleArmour | kTripleArmour | kQuadrupleArmour;
inline constexpr uint32_t kVanquishCheats = kBonusRace | kDriveSuv;

}  // namespace game
