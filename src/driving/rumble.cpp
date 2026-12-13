#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "xdk/hle.h"

// The driving missions rumble for crashes, damage, weapons and explosions on a thread of their own at 60 Hz (0x4FBC0).
// A motor's strength there is mostly how often it is switched on, 0xB34C or nothing anew each 1/60 s, which floods a
// wireless controller with commands. The motors are set to the strength that averages instead, which the road's own rumble
// keeps moving a little: small moves are left out.
namespace {

constexpr double kFull = 255.0;
constexpr double kSwitchedOn = 0xB34C / kFull;  // the strength while on, in the 255 parts the steady one has

constexpr uint32_t kPads = 0x1E44AC;  // where esi points in the first port's
constexpr uint32_t kPadSize = 0x34;
constexpr uint32_t kPorts = 4;
constexpr int32_t kLeast = 6;  // of 255, under which no motor turns
constexpr int32_t kMove = 10;

thread_local double g_share = 0.0;  // of the time the motors are on, 0 to 1

void Share(uint32_t level) { g_share = std::clamp(double(int32_t(level)) / kFull, 0.0, 1.0); }

}  // namespace

// at 0x4FC8A, 0x4FCBF and 0x4FCE4, where the level meets the dither table
void DrivingRumbleEdx(X86Context& ctx, uint8_t*) { Share(ctx.edx); }
void DrivingRumbleEax(X86Context& ctx, uint8_t*) { Share(ctx.eax); }
void DrivingRumbleEdi(X86Context& ctx, uint8_t*) { Share(ctx.edi); }

// at 0x4FD0F: eax is the steady strength, edx whether the motors are switched on this time
void DrivingRumbleSteady(X86Context& ctx, uint8_t*) {
    static int32_t last[kPorts] = {};
    double steady = double(int32_t(ctx.eax));
    int32_t strength = int32_t(std::lround(steady + (kSwitchedOn - steady) * g_share));
    int32_t& set = last[(ctx.esi - kPads) / kPadSize % kPorts];
    if (strength < kLeast) set = 0;
    else if (!set || std::abs(strength - set) >= kMove) set = strength;
    ctx.eax = uint32_t(set);
    ctx.edx = 0;
}
