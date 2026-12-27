// Checkpoints in Deep Descent, which has none of its own: losing at the attack sub went back to the mission's start.
// The level's script goes through numbered states, and as one that begins a stage is reached the game as it stands is
// kept (common/save_state.h). The failure screen and the pause menu go back to it (options_menu.cpp), where the car
// starts still, as it would at the start of a mission.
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
constexpr uint32_t kVehicles = 0x234E40;  // a pointer to the first of a list, the player's
constexpr uint32_t kVehicleBody = 0x4A;   // int16, its number
// the bodies, as 0xB2700 has them: two lists, the one before the last step and the one after it
constexpr uint32_t kBodies = 0x233FF0;
constexpr uint32_t kBodyLists[] = {0x1C, 0x28};
constexpr uint32_t kBodySize = 0x80;
constexpr uint32_t kBodyAt = 0x10;
// its motion, as a step (0xB0EC0) moves it: velocity, spin, momentum (+0x4C its mass) and its spin's
constexpr uint32_t kBodyMotion[] = {0x20, 0x24, 0x28, 0x30, 0x34, 0x38, 0x40, 0x44, 0x48, 0x50, 0x54, 0x58};

// the stages, in order: the script's states that begin one (the laser grid down, the missile silo, the yellow sub's
// chase, the ambush at the docks, the hangar), and between the first two the second laser gate, before the second
// minefield, which the script has no state for. The comms relay, so soon after the start, has none.
constexpr uint32_t kLaserGate = 1000;  // no state of the script's
constexpr uint32_t kAttackSubGone = 63;  // a state beside the hangar's
constexpr uint32_t kStages[] = {5, kLaserGate, 9, 10, 18, 30, kAttackSubGone};
constexpr uint32_t kFirstState = 1;  // the scene the mission opens with; 0 before it
constexpr uint32_t kGridDown = 5;
constexpr float kGate[3] = {1274, -120, 1149};  // the second gate's lasers (trigger 0x8F; its box, 0xCA, below)
constexpr float kGateNear = 60;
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

bool InDeepDescent() { return !std::strcmp(static_cast<const char*>(kernel::HostPtr(kMission)), kDeepDescent); }

uint32_t PlayerBody(uint32_t list) {
    uint32_t vehicles = R32(kVehicles), car = vehicles ? R32(vehicles) : 0, bodies = R32(kBodies + list);
    return car && bodies ? bodies + uint32_t(int32_t(G<int16_t>(car + kVehicleBody))) * kBodySize : 0;
}

bool NearGate() {
    uint32_t body = PlayerBody(kBodyLists[G<uint8_t>(kBodies + 4) ? 1 : 0]);  // the list 0xB2700 reads
    if (!body) return false;
    float far = 0;
    for (int i = 0; i < 3; i++) far += (G<float>(body + kBodyAt + i * 4) - kGate[i]) * (G<float>(body + kBodyAt + i * 4) - kGate[i]);
    return far < kGateNear * kGateNear;
}

// the stage the player is in, 0 where none has begun
uint32_t Stage(uint32_t state) {
    if (state == kStages[5] && g_progress.sub_gone) return kAttackSubGone;
    if (state == kGridDown && NearGate()) return kLaserGate;
    return std::find(std::begin(kStages), std::end(kStages), state) == std::end(kStages) ? 0 : state;
}

// how far along a stage is: a checkpoint is only ever kept further on
size_t Rank(uint32_t stage) {
    auto at = std::find(std::begin(kStages), std::end(kStages), stage);
    return at == std::end(kStages) ? 0 : size_t(at - std::begin(kStages)) + 1;
}

// the car still, in both lists of bodies
void Stop() {
    if (uint32_t body = PlayerBody(kBodyLists[0]))
        LOGR("checkpoints: the car stopped from %.1f %.1f %.1f", G<float>(body + 0x20), G<float>(body + 0x24), G<float>(body + 0x28));
    for (uint32_t list : kBodyLists)
        if (uint32_t body = PlayerBody(list))
            for (uint32_t at : kBodyMotion) kernel::W32(body + at, 0);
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
    bool here = state && InDeepDescent();
    if (!here || state == kFirstState) return Forget();  // a restart or another mission
    if (g_loaded != game::CheckpointsLoaded()) {
        g_loaded = game::CheckpointsLoaded();
        g_asked_stage = 0;
        Stop();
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
    bool fresh = Rank(stage) > Rank(g_progress.kept);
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

// The script's set of one of its timers, cdecl (its parameters: the timer second, then its seconds). The first of them
// counts from the first charge placed, in the missile silo and in the hangar, to getting out: 91, 61 or 51 seconds and
// 150, 120 or 90 by the difficulty, which players found too short. They have twice as long.
X86_EXTERN_FUNC(__imp__sub_00044910);
X86_FUNC(sub_00044910) {
    constexpr uint32_t kChargeTimer = 1;
    constexpr float kLonger = 2;
    const uint32_t set = R32(ctx.esp + 4);
    if (!InDeepDescent() || R32(set + 4) != kChargeTimer) return __imp__sub_00044910(ctx, base);
    float& seconds = G<float>(set + 8);
    const float given = seconds;
    seconds = given * kLonger;
    LOGR("deep descent: %.0f seconds to place the charges and leave", seconds);
    __imp__sub_00044910(ctx, base);
    seconds = given;
}

// The hit on a car, thiscall with six arguments: how much third, of what fifth. The hangar's attack submarine takes 2000 of
// the car's 2640 with each torpedo, so that two of them ended the mission through full armour; it takes 30% of that.
X86_EXTERN_FUNC(__imp__sub_0006B6F0);
X86_FUNC(sub_0006B6F0) {
    constexpr uint32_t kHangar = 30, kMissile = 3;
    constexpr float kTorpedo = 1000, kPart = 0.3f;  // the least one takes, and what is left of it
    const uint32_t player = R32(kPlayer), cars = R32(kVehicles);
    const bool own = player && cars && ctx.ecx == R32(cars);
    float& amount = G<float>(ctx.esp + 0xC);
    if (own && InDeepDescent() && R32(player + kScriptState) == kHangar && R32(ctx.esp + 0x14) == kMissile && amount >= kTorpedo)
        amount *= kPart;
    __imp__sub_0006B6F0(ctx, base);
}
