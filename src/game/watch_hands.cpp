#include "game/mission_time.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// The laser watch's hands. The game has an hour, a minute and a second hand (meshes 0x2000876 to 0x2000878) and a set of
// bright marks for the hours, and puts them on the dial each frame while the watch is worn in a mission. On this console
// the place they are put at lies under the dial: the hands are never seen and most of the marks are not either. Here
// that place, a point fixed to the wrist, is raised out of the dial by 2 mm. The hands show the mission's time as the
// other clocks do (mission_time.cpp); the game gave each mission an hour of its own, not the one its sky shows.
namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kLevel = 0x1F658C;       // the hour a mission starts at goes by it; none for a level not known
constexpr uint32_t kHundredths = 0x278EA0;  // of a second played in the level, added to that hour

constexpr uint32_t kPlayerController = 0xBC;
constexpr uint32_t kControllerModel = 0x778;  // the first person model
constexpr uint32_t kObjectActor = 0xB8;
constexpr uint32_t kActorAnimation = 0x74;
// animation
constexpr uint32_t kWatchAnimation = 0x500004B;  // its first word, its id
constexpr uint32_t kPoints = 0x1C;               // the points fixed to its bones
constexpr uint32_t kPointCount = 0x2B;           // byte
// point: its number, its bone, then where it is from the bone in metres, the first out of the dial
constexpr uint32_t kPointSize = 0x24;
constexpr uint32_t kPointOut = 8;  // float
constexpr uint32_t kDial = 2;      // the number
constexpr float kOut = 0.051f;     // the game's
constexpr float kRaised = kOut + 0.002f;

void RaiseHands(uint32_t player) {
    uint32_t model = R32(R32(player + kPlayerController) + kControllerModel);
    uint32_t actor = model ? R32(model + kObjectActor) : 0;
    uint32_t animation = actor ? R32(actor + kActorAnimation) : 0;
    if (!animation || R32(animation) != kWatchAnimation) return;
    uint32_t point = R32(animation + kPoints);
    for (uint32_t i = G<uint8_t>(animation + kPointCount); i > 0; i--, point += kPointSize) {
        if (R32(point) != kDial) continue;
        float& out = G<float>(point + kPointOut);
        if (out > kOut - 0.0005f && out < kOut + 0.0005f) out = kRaised;
    }
}

}  // namespace

// the hands' frame, cdecl (player's object)
X86_EXTERN_FUNC(__imp__sub_000B8CB0);
X86_FUNC(sub_000B8CB0) {
    if (R32(kMultiplayer)) {  // the game has none in a match
        __imp__sub_000B8CB0(ctx, base);
        return;
    }
    RaiseHands(R32(ctx.esp + 4));
    uint32_t level = R32(kLevel), hundredths = R32(kHundredths);
    kernel::W32(kLevel, 0);
    kernel::W32(kHundredths, uint32_t(game::ShownSeconds() * 100));
    __imp__sub_000B8CB0(ctx, base);
    kernel::W32(kLevel, level);
    kernel::W32(kHundredths, hundredths);
}
