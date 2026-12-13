#include <cstring>

#include "common/achievements.h"
#include "common/save_keep.h"
#include "core/log.h"
#include "driving/fpsfixes/frame_rate.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// The achievements for one Bond Move in each of these missions. A mission's script gives a Bond Move as one of an event's
// actions, with nothing to say which it is, so each is known by the points it gives or by the action before it.
namespace {

using kernel::R32;

constexpr uint32_t kMissionName = 0x244084;

// an action as the script has it: what it does, then its values, right after the last value of the one before
constexpr uint32_t kPoints = 0x4;
constexpr uint32_t kBefore = 0xC;         // back to the one before, where that has two values
constexpr uint32_t kKnockedDown = 0xA1;  // a guard, the first of its values

constexpr char kTwoWheels[] = "2WHEELS";
constexpr uint32_t kJustNow = 60;  // updates: Paris Prelude's script runs the same event for each of its moves

uint32_t g_on_two_wheels = 0;  // the update the script last saw the car so, 0 for never
save::Keep g_keep{g_on_two_wheels};

const char* Text(uint32_t at) { return static_cast<const char*>(kernel::HostPtr(at)); }

bool JustOnTwoWheels(uint32_t) { return g_on_two_wheels && driving::UpdateCount() - g_on_two_wheels < kJustNow; }
bool GondolaFell(uint32_t action) { return R32(action - kBefore) == kKnockedDown; }
template <uint32_t points>
bool Gives(uint32_t action) { return R32(action + kPoints) == points; }

struct Moment {
    const char* id;
    const char* mission;
    bool (*is)(uint32_t action);
};
constexpr Moment kMoments[] = {
    {"two_wheels", "paris_mis01", JustOnTwoWheels},
    {"gondola", "snow1a_mis3", GondolaFell},
    {"stairs", "snow2a_mis4", Gives<2000>},
    {"air_tanks", "uw_mis11", Gives<1>},  // either mini-sub's
    {"chasm", "junglea_mis13a", Gives<10000>},
};

}  // namespace

// an event gives a Bond Move, cdecl (the action)
X86_EXTERN_FUNC(__imp__sub_0003E5E0);
X86_FUNC(sub_0003E5E0) {
    uint32_t action = R32(ctx.esp + 4);
    LOGR("bond move: %s, %u points", Text(kMissionName), R32(action + kPoints));
    for (const Moment& m : kMoments) {
        if (!std::strcmp(Text(kMissionName), m.mission) && m.is(action)) game::Achieve(m.id);
    }
    __imp__sub_0003E5E0(ctx, base);
}

// whether the player's vehicle is what the script asks for, thiscall (its name), al back
X86_EXTERN_FUNC(__imp__sub_000BA4A0);
X86_FUNC(sub_000BA4A0) {
    bool wheels = !std::strcmp(Text(R32(ctx.esp + 4)), kTwoWheels);
    __imp__sub_000BA4A0(ctx, base);
    if (wheels && (ctx.eax & 0xFF)) g_on_two_wheels = driving::UpdateCount();
}
