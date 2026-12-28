// A level now loads in a moment, and its loading screen came and went before its hint could be read. It stays up for
// at least kLeast: once the level is in, 0xDFF90 ends the loading and the game goes on, so before that the screen's
// dots keep moving (0xDC8A0, a frame of them) until then. The dots stepped once in twelve of those frames, which a
// level loaded in a few dozen frames hardly showed; they step by the clock instead. The same frames go on while the
// shaders for the level are being made, on a first start.
//
// In a match over the network each copy loads the level on its own and the guests then keep the host's match clock,
// while the network runs on a thread of its own: every copy waits the same, so none falls behind for it.
#include "game/loading_hints.h"

#include <chrono>
#include <thread>

#include "d3d/shader_store.h"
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

Clock::time_point g_up;  // the loading screen's

}  // namespace

// a frame of the loading screen's dots, ()
X86_EXTERN_FUNC(__imp__sub_000DC8A0);
X86_FUNC(sub_000DC8A0) {
    auto steps = (Clock::now() - g_up) / kDotStep;
    kernel::W32(kDotFrames, uint32_t(steps) * kFramesPerStep);
    __imp__sub_000DC8A0(ctx, base);
}

bool game::LoadingScreen() { return kernel::G<uint8_t>(0x2ADF50); }

void game::LoadingScreenUp() { g_up = Clock::now(); }

// the level is in, ()
X86_EXTERN_FUNC(__imp__sub_000DFF90);
X86_FUNC(sub_000DFF90) {
    if (game::LoadingScreen()) {
        X86Context before = ctx;
        for (auto next = Clock::now(); next - g_up < kLeast || gpu::store::Making(); next += kFrame) {
            kernel::CallGuest(ctx, kDotFrame, {});
            std::this_thread::sleep_until(next + kFrame);
        }
        ctx = before;
    }
    __imp__sub_000DFF90(ctx, base);
}
