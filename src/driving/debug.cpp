#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <string>

#include "common/achievements.h"
#include "common/guest_call.h"
#include "common/options.h"
#include "common/save_state.h"
#include "common/seed_tour.h"
#include "core/log.h"
#include "common/photo_mode.h"
#include "game/bomb_mode.h"
#include "xdk/hle.h"

// The debug page in Driving.xbe, which has no debug menu of its own. The player's health (+0x49C) is what the car's
// damage (0x6F470, 0x6F780) takes from through its health pointer (+0x58, which 0x6F7E0 points there); invincibility
// leaves it. A shot (0xBB2B0) takes its count off the weapon's ammo and its clip; infinite ammo skips both for the
// player's weapons. A level asked for ends the mission as failed and goes back to default.xbe (0x130740), which
// loads it from its menus.
namespace {

using kernel::R32;

constexpr uint32_t kPlayer = 0x239220;
constexpr uint32_t kPlayerHealth = 0x49C;
constexpr uint32_t kCarHealth = 0x58;  // pointer
constexpr uint32_t kPlayerWeapons = 0x23923C;
// the launch data, as default.xbe handed it over and reads it back
constexpr uint32_t kLaunchData = 0x243B90;
constexpr uint32_t kResult = 0x244508;
constexpr uint32_t kFailed = 1;
constexpr uint32_t kReturn = 0x130740;  // thiscall (launch data, image)
constexpr uint32_t kDefaultXbe = 0;

bool KeepsHealth(uint32_t car) {
    uint32_t player = R32(kPlayer);
    bool own = player && R32(car + kCarHealth) == player + kPlayerHealth;
    return game::kDebug && game::Opt().invincibility && own;
}

}  // namespace

bool game::HasNoclip() { return false; }

bool game::ScoresMissions() { return false; }
uint32_t game::RunHeadshots() { return 0; }
uint32_t game::PistolUpgradesWon() { return 0; }
bool game::HasAchievementsScreen() { return false; }

bool game::HasPhotoMode() { return false; }
bool game::BombSwapped() { return false; }
void game::RequestPhotoMode() {}
void game::RequestCheckpointsPage() {}
bool game::PhotoPanelToShow(PhotoPanel&) { return false; }
bool game::PhotoColour(std::array<float, 9>&) { return false; }

// at 0xBB8F5 and 0xBB92B, in place of the ammo's and the clip's update; the weapons in edi
bool DrivingKeepAmmo(X86Context& ctx, uint8_t*) {
    return game::kDebug && game::Opt().infinite_ammo && ctx.edi == R32(kPlayerWeapons);
}

// XBE_SEED_TOUR's level (seed_tour.h) played its time with the keys it names, then back to default.xbe for the next
static void TourFrame(X86Context& ctx) {
    static ULONGLONG arrived = 0;
    static bool left = false;
    uint32_t player = R32(kPlayer);
    const tour::Step* step = tour::Current();
    if (!step) tour::Done();
    if (!player || left) return;
    ULONGLONG now = GetTickCount64();
    if (!arrived) {
        arrived = now;
        LOGR("tour: in %08X for %.0f s", step->level, double(step->seconds));
    }
    double t = double(now - arrived) / 1000.0;
    const std::string& keys = step->keys;
    tour::Hold(VK_LBUTTON, keys.find('f') != std::string::npos && t > 2 && int(t * 2) % 3 == 0);
    tour::Hold('W', keys.find('w') != std::string::npos && t > 1);
    if (t < double(step->seconds)) return;
    LOGR("tour: leaving %08X", step->level);
    tour::Next();
    left = true;
    kernel::W32(kResult, kFailed);
    game::CallThis(ctx, kReturn, kLaunchData, {kDefaultXbe});
}

// at 0x5BA80, the main loop's frame
void DrivingDebugFrame(X86Context& ctx, uint8_t*) {
    if (tour::On()) TourFrame(ctx);
    if (!game::kDebug || !game::Opt().debug_level) return;
    kernel::W32(kResult, kFailed);
    game::CallThis(ctx, kReturn, kLaunchData, {kDefaultXbe});
}

// a car's damage, thiscall (amount)
X86_EXTERN_FUNC(__imp__sub_0006F470);
X86_FUNC(sub_0006F470) {
    if (KeepsHealth(ctx.ecx)) return kernel::Return(ctx, 0, 1);
    __imp__sub_0006F470(ctx, base);
}

// a car's hit, thiscall with six arguments, the amount third; 0x20 back
X86_EXTERN_FUNC(__imp__sub_0006F780);
X86_FUNC(sub_0006F780) {
    constexpr uint32_t kHitResult = 0x20;
    if (KeepsHealth(ctx.ecx)) return kernel::Return(ctx, kHitResult, 6);
    __imp__sub_0006F780(ctx, base);
}
