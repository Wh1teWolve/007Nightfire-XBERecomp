// A level now loads in a moment, and its loading screen came and went before its hint could be read. It stays up for
// at least kLeast: once the level is in, 0xDFF90 ends the loading and the game goes on, so before that the screen's
// dots keep moving (0xDC8A0, a frame of them) until then. The dots stepped once in twelve of those frames, which a
// level loaded in a few dozen frames hardly showed; they step by the clock instead. The same frames go on while the
// shaders for the level are being made, on a first start.
//
// Only a mission's first load waits so, and a match's: on to its next section, or back to one, the game goes on as soon
// as the level is in.
//
// In a match over the network each copy loads the level on its own and the guests then keep the host's match clock,
// while the network runs on a thread of its own: every copy waits the same, so none falls behind for it.
#include "game/loading_hints.h"

#include <chrono>
#include <thread>

#include "common/save_keep.h"
#include "d3d/shader_store.h"
#include "core/log.h"
#include "game/mission_time.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using Clock = std::chrono::steady_clock;

constexpr auto kLeast = std::chrono::milliseconds(2500);
constexpr auto kDotStep = std::chrono::milliseconds(110);  // one more dot lit, or one fewer
constexpr auto kFrame = std::chrono::microseconds(16667);

constexpr uint32_t kDotFrames = 0x2ADF54;    // the dots' frames; they step once in kFramesPerStep
constexpr uint32_t kFramesPerStep = 12;
constexpr uint32_t kDotFrame = 0xDC8A0;      // (): presents a frame of the dots

constexpr uint32_t kNextLevel = 0x1F6588, kNextIsMatch = 0x1F65D4;
constexpr uint32_t kLevelOf = 0xFF00FFFF;  // without the mark of its film

Clock::time_point g_up;  // the loading screen's
bool g_stays = true;     // for kLeast
uint32_t g_last = 0;     // the level loaded last, 0 since the menus or for a match
save::Keep g_keep{g_last};

}  // namespace

// a frame of the loading screen's dots, ()
X86_EXTERN_FUNC(__imp__sub_000DC8A0);
X86_FUNC(sub_000DC8A0) {
    auto steps = (Clock::now() - g_up) / kDotStep;
    kernel::W32(kDotFrames, uint32_t(steps) * kFramesPerStep);
    __imp__sub_000DC8A0(ctx, base);
}

bool game::LoadingScreen() { return kernel::G<uint8_t>(0x2ADF50); }

void game::LoadingScreenUp() {
    g_up = Clock::now();
    const uint32_t level = kernel::R32(kNextLevel) & kLevelOf;
    const bool match = kernel::R32(kNextIsMatch) != 0;
    g_stays = match || !g_last || !SameMission(g_last, level);
    g_last = match ? 0 : level;
    LOGI("loading: level %08X, its screen %s", level, g_stays ? "stays a while" : "goes once it is in");
}

void game::MenusLoad() { g_last = 0; }

// the level is in, ()
X86_EXTERN_FUNC(__imp__sub_000DFF90);
X86_FUNC(sub_000DFF90) {
    if (game::LoadingScreen()) {
        X86Context before = ctx;
        for (auto next = Clock::now(); (g_stays && next - g_up < kLeast) || gpu::store::Making(); next += kFrame) {
            kernel::CallGuest(ctx, kDotFrame, {});
            std::this_thread::sleep_until(next + kFrame);
        }
        ctx = before;
    }
    __imp__sub_000DFF90(ctx, base);
}
