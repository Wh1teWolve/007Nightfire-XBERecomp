// Quick save and load in Driving.xbe. Its helper threads (file reads, streaming, sound) are held while a state is taken
// or put back, each in the wait its loop comes back to. The sound thread's is a sleep, which the kernel does on its own:
// the helpers' sleeps are a wait for nothing here, so that they can be held in one.
#include "driving/save_state.h"

#include <atomic>

#include "common/achievements.h"
#include "common/save_state.h"
#include "driving/checkpoints.h"
#include "kernel/kernel.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kPlayer = 0x239220;
constexpr uint32_t kPlayerHealth = 0x49C;  // float
constexpr uint32_t kHud = 0x23F44C;       // pointer
constexpr uint32_t kEndStep = 0x314;      // in it: 0 while the mission is played
constexpr uint32_t kForever = 0xFFFFFFFF;

std::atomic<kernel::Thread*> g_main{nullptr};  // which runs the frames, its sleeps stay the kernel's

}  // namespace

void driving::StateFrame(X86Context& ctx) {
    g_main = kernel::Current();
    uint32_t player = R32(kPlayer);
    float health = player ? G<float>(player + kPlayerHealth) : 0;
    game::WatchForDeath(player, health);
    CheckpointFrame(health);
    const uint32_t hud = R32(kHud);
    const bool ended = hud && R32(hud + kEndStep);
    game::StateFrame(ctx, health > 0 && !ended, true);
}

// SleepEx, stdcall (ms, alertable)
X86_EXTERN_FUNC(__imp__sub_0010E947);
X86_FUNC(sub_0010E947) {
    uint32_t ms = R32(ctx.esp + 4);
    kernel::Thread* main = g_main;
    if (!ms || !main || kernel::Current() == main) return __imp__sub_0010E947(ctx, base);
    constexpr int64_t kPerMs = 10000;  // 100 ns
    int64_t timeout = ms == kForever ? INT64_MAX : -int64_t(ms) * kPerMs;
    bool alertable = R32(ctx.esp + 8) != 0;
    uint32_t ended = kernel::Wait({}, false, timeout, alertable);
    kernel::Return(ctx, ended == kernel::kUserApc ? ended : 0, 2);
}
