// Checkpoints in Deep Descent, which has none of its own: losing at the attack sub went back to the mission's start.
// The level's script goes through numbered states, and as one that begins a stage is reached the game as it stands is
// kept (common/save_state.h). The failure screen and the pause menu go back to it (options_menu.cpp).
#include "driving/checkpoints.h"

#include <algorithm>
#include <cstring>

#include "common/save_keep.h"
#include "common/save_state.h"
#include "core/log.h"
#include "driving/fpsfixes/frame_rate.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMission = 0x244084;  // its name
constexpr char kDeepDescent[] = "uw_mis11";
constexpr uint32_t kPlayer = 0x239220;
constexpr uint32_t kScriptState = 0x20;  // the level script's main state
constexpr uint32_t kHealth = 0x49C;      // float
constexpr uint32_t kFullHealth = 0x4A0;
constexpr uint32_t kEscapeTimer = 0x374;  // byte, set while the count to get out after the charges runs
constexpr uint32_t kTicks = 0x234E34;     // the game clock, which stands still in the pause
constexpr uint32_t kTicksPerSecond = 0x234E2C;

// the script's states that begin a stage, in order: after the mini-sub, the laser grid down, the missile silo, the
// yellow sub's chase, the ambush at the docks, the hangar
constexpr uint32_t kStages[] = {2, 5, 9, 10, 18, 30};
constexpr uint32_t kFirstState = 1;  // the scene the mission opens with; 0 before it
constexpr uint32_t kAttackSubGone = 63;  // a state beside the hangar's
constexpr uint32_t kCalm = 2;            // seconds in play unhurt first, so a checkpoint is not the moment of a hit
constexpr uint32_t kGiveUp = 3;          // seconds, then it is asked for again
constexpr float kLeastHealth = 0.5f;     // of full, on going back

struct Progress {
    uint32_t kept = 0;       // the stage of the last checkpoint
    bool sub_gone = false;   // the attack sub
    uint32_t calm_from = 0;  // ticks
    float health = 0;
};
Progress g_progress;
save::Keep g_keep{g_progress};

uint32_t g_asked_stage = 0;
uint32_t g_asked_at = 0;
uint32_t g_taken = 0;
uint32_t g_loaded = 0;

// 0 where no stage begins
uint32_t Stage(uint32_t state) {
    if (std::find(std::begin(kStages), std::end(kStages), state) == std::end(kStages)) return 0;
    return state == kStages[std::size(kStages) - 1] && g_progress.sub_gone ? kAttackSubGone : state;
}

void Forget() {
    g_progress = {};
    g_asked_stage = 0;
    if (game::HasCheckpoint()) game::DropCheckpoint();
}

}  // namespace

void driving::CheckpointFrame(float health) {
    uint32_t player = R32(kPlayer);
    uint32_t state = player ? R32(player + kScriptState) : 0;
    bool here = state && !std::strcmp(static_cast<const char*>(kernel::HostPtr(kMission)), kDeepDescent);
    if (!here || state == kFirstState) return Forget();  // a restart or another mission
    if (g_loaded != game::CheckpointsLoaded()) {
        g_loaded = game::CheckpointsLoaded();
        g_asked_stage = 0;
        float least = G<float>(player + kFullHealth) * kLeastHealth;
        if (health < least) G<float>(player + kHealth) = health = least;
        g_progress.health = health;
    }
    uint32_t now = R32(kTicks);
    uint32_t second = R32(kTicksPerSecond);
    if (g_asked_stage && g_taken != game::CheckpointsTaken()) {
        LOGR("checkpoints: stage %u kept, health %.0f", g_asked_stage, health);
        g_asked_stage = 0;
    } else if (g_asked_stage && now - g_asked_at > kGiveUp * second) {
        g_progress.kept = 0;
        g_asked_stage = 0;
    }
    uint32_t stage = Stage(state);
    bool fresh = stage && stage != g_progress.kept;
    bool hurt = health < g_progress.health;
    g_progress.health = health;
    if (!fresh || hurt || health <= 0 || driving::Cutscene() || G<uint8_t>(player + kEscapeTimer)) {
        g_progress.calm_from = now;
        return;
    }
    if (now - g_progress.calm_from < kCalm * second) return;
    g_asked_stage = stage;
    g_asked_at = now;
    g_progress.kept = stage;  // in the checkpoint too, so that going back to it does not take it again
    g_taken = game::CheckpointsTaken();
    game::RequestCheckpoint();
}

// the script's start of a state beside the main one, cdecl (its parameters, the state second)
X86_EXTERN_FUNC(__imp__sub_0003EB30);
X86_FUNC(sub_0003EB30) {
    if (R32(R32(ctx.esp + 4) + 4) == kAttackSubGone) g_progress.sub_gone = true;
    __imp__sub_0003EB30(ctx, base);
}
