#include "game/scope_recoil.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>

#include "common/save_keep.h"
#include "game/exploding_arrows.h"
#include "game/play_clock.h"
#include "game/scope_pictures.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kPlayers = 4;
constexpr uint32_t kPlayerObjects = 0x1F6654, kViews = 0x1F661C;
constexpr uint32_t kController = 0xBC;
constexpr uint32_t kPitch = 0x838;  // quarter turns, up positive
constexpr uint32_t kZoom = 0x860;
constexpr uint32_t kPlayerIndex = 0x8DE;  // signed byte
constexpr uint32_t kViewAngle = 0x104;    // vertical, radians
constexpr float kQuarterTurnsPerRadian = 0.63661975f;

// how far up one shot takes the view, in halves of its height, by the weapon's record
struct Strength {
    int first, last;
    float kick;
};
constexpr float kOther = 0.04f;
constexpr Strength kStrengths[] = {
    {0x11, 0x11, 0.05f},   // crossbow
    {0x16, 0x1A, 0.032f},  // SG 552, AIMS-20
    {0x1B, 0x1B, 0.09f},   // its grenades
    {0x1E, 0x29, 0.11f},   // sniper rifles
    {0x2A, 0x2B, 0.1f},    // grenade launcher
    {0x2C, 0x31, 0.13f},   // rocket launchers
};

struct Kick {
    float at = 0, speed = 0;  // halves of the view's height, and a second
    float slope = 0;          // the tangent of the view's half angle at the shot
    float applied = 0;        // in the pitch now
    Clock::time_point last;
};
std::array<Kick, kPlayers> g_kicks;
save::Keep g_keep{g_kicks};

// the kick is a spring's that comes back without passing its rest: highest after 1 / kStiff seconds
constexpr float kStiff = 13, kMost = 0.2f;

Kick* KickOf(uint32_t controller) {
    int index = controller ? G<int8_t>(controller + kPlayerIndex) : -1;
    return index >= 0 && index < int(kPlayers) ? &g_kicks[size_t(index)] : nullptr;
}

}  // namespace

void game::ScopeShot(uint32_t shooter, uint32_t record) {
    constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C;
    uint32_t index = 0;
    while (index < kPlayers && R32(kPlayerObjects + index * 4) != shooter) index++;
    if (!shooter || index == kPlayers || !LooksThroughScope(shooter)) return;
    uint32_t controller = R32(shooter + kController);
    Kick* kick = KickOf(controller);
    uint32_t view = kick ? R32(kViews + uint32_t(G<int8_t>(controller + kPlayerIndex)) * 4) : 0;
    if (!view) return;
    int weapon = record >= kRecords ? int(LikeBow((record - kRecords) / kRecordSize)) : 0;
    float up = kOther;
    for (const Strength& s : kStrengths)
        if (weapon >= s.first && weapon <= s.last) up = s.kick;
    kick->slope = std::tan(G<float>(view + kViewAngle) / 2 / std::max(G<float>(controller + kZoom), 1.0f));
    kick->speed += up * 2.7182818f * kStiff;
    if (kick->at == 0) kick->last = game::PlayNow();
}

void game::LiftScopeKick(uint32_t controller) {
    if (Kick* kick = KickOf(controller); kick && kick->applied != 0) {
        G<float>(controller + kPitch) -= kick->applied;
        kick->applied = 0;
    }
}

void game::AddScopeKick(uint32_t controller) {
    Kick* kick = KickOf(controller);
    if (!kick || (kick->at == 0 && kick->speed == 0)) return;
    Clock::time_point now = game::PlayNow();
    float passed = std::min(std::chrono::duration<float>(now - kick->last).count(), 0.05f);
    kick->last = now;
    float fades = std::exp(-kStiff * passed), run = kick->speed + kStiff * kick->at;
    kick->at = (kick->at + run * passed) * fades;
    kick->speed = (kick->speed - kStiff * run * passed) * fades;
    if (kick->at > kMost) kick->at = kMost, kick->speed = std::min(kick->speed, 0.0f);
    if (std::fabs(kick->at) < 1e-4f && std::fabs(kick->speed) < 1e-3f) {
        kick->at = kick->speed = 0;
        return;
    }
    kick->applied = std::atan(kick->at * kick->slope) * kQuarterTurnsPerRadian;
    G<float>(controller + kPitch) += kick->applied;
}

float game::ScopeKick(uint32_t player) {
    constexpr float kShare = 0.35f, kFarthest = 0.045f;
    return player < kPlayers ? std::clamp(g_kicks[player].at * kShare, 0.0f, kFarthest) : 0;
}
