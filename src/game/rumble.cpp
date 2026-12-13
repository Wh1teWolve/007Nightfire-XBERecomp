#include <algorithm>

#include "game/fpsfixes/step.h"
#include "xdk/hle.h"

// On foot the game rumbles for the player's own shots, each weapon at its own strength (its record's +0x94, at least 30
// of 100), for damage, by how much, and where a level's script asks (0x6CC00, which heeds the VIBRATION option).
namespace {

using kernel::G;

constexpr uint32_t kFramesLeft = 0x19481C;  // int for each port, below 0 when still
constexpr uint32_t kPorts = 4;
constexpr uint32_t kVibration = 0x1FE6D9;  // a byte in each player's options
constexpr uint32_t kPlayerOptions = 0x158;
constexpr int32_t kFullStrength = 100;
constexpr double kMostFrames = 4.0;  // taken off at once after a slow frame

}  // namespace

// At 0xDD260, which takes one off every port's rumble each frame: they were sized for 60 a second, so a shot's 8 were
// over in a third of the time at 180 fps, before a motor gets going. True when no console frame went by.
bool RumbleFrame(X86Context&, uint8_t*) {
    static double due = 0.0;
    due = std::min(due + G<float>(game::kStepScale), kMostFrames);
    if (due < 1.0) return true;
    int32_t frames = int32_t(due);
    due -= frames;
    for (uint32_t port = 0; port < kPorts; port++) {
        int32_t& left = G<int32_t>(kFramesLeft + port * 4);
        if (left > 0) left = std::max(left - (frames - 1), 0);  // the game takes the last one
    }
    return false;
}

// cdecl (port, left, right): the motors' strength, which past 100 overflowed, so the heaviest hits were barely felt
X86_EXTERN_FUNC(__imp__sub_000E7FB0);
X86_FUNC(sub_000E7FB0) {
    for (uint32_t motor : {8, 12}) {
        int32_t& strength = G<int32_t>(ctx.esp + motor);
        strength = std::clamp(strength, 0, kFullStrength);
    }
    __imp__sub_000E7FB0(ctx, base);
}

// The options as the game starts, before a codename brings its own: a new codename's has vibration on, these left it
// off for who plays without one.
X86_EXTERN_FUNC(__imp__sub_0006C940);
X86_FUNC(sub_0006C940) {
    __imp__sub_0006C940(ctx, base);
    for (uint32_t player = 0; player < kPorts; player++) G<uint8_t>(kVibration + player * kPlayerOptions) = 1;
}
