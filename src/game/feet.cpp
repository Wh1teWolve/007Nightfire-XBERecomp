// Feet on slopes and steps. The walks and stands were made on flat ground, so on a slope one foot hung in the air and
// the other went into the ground. Each leg is bent here so its foot is as far over the ground under it as the animation
// has it over the ground under the body: the pelvis comes down for the lower foot, a higher one is lifted, and the foot
// tilts with the slope. From 007 Nightfire Remastered (MIT, third_party/nightfire_remastered).
#include <unordered_map>

#include "common/options.h"
#include "common/save_keep.h"
#include "game/bones.h"
#include "game/lan_match.h"
#include "game/fpsfixes/step.h"
#include "game/scene_pass.h"

namespace {

using namespace bones;

constexpr uint32_t kLegs[2][4] = {{49, 50, 51, 52}, {53, 54, 55, 56}};  // thigh, shin, foot, toes
constexpr uint32_t kAnkles[2] = {51, 55}, kToes[2] = {52, 56};
constexpr float kMostDown = 0.45f;  // how far a foot follows the ground
constexpr float kMostUp = 0.35f;
constexpr float kStandingOver = 0.35f;  // the lower ankle further over the ground than this: in the air
constexpr float kEase = 21.0f;          // a second: how fast a foot follows
constexpr float kTilt = 0.6f;           // how much of the slope a foot takes
constexpr float kSettled = 1e-3f;
constexpr float kFloorSlope = 0.5f;  // a normal's y: steeper is a wall
constexpr uint32_t kAway = 30;         // frames unseen
constexpr uint32_t kForgotten = 3000;

struct Feet {
    float over[2] = {};  // the ground under each foot over the ground under the body
    float drop = 0;      // the pelvis, down; up only in a cutscene with its own floor
    V normal[2] = {kUp, kUp};
    uint32_t seen = 0;
};
std::unordered_map<uint32_t, Feet> g_feet;  // by object
save::Keep g_keep{g_feet};

Hit Floor(X86Context& ctx, uint32_t object, V from, float up, float down) {
    Hit hit = Ray(ctx, object, from + kUp * up, from - kUp * down);
    hit.met = hit.met && hit.normal.y > kFloorSlope;
    return hit;
}

// ease is the share of the way the feet go there now; base is the floor the animation was made for, when it is known:
// the body goes up with both feet then
void Follow(X86Context& ctx, uint32_t object, const V (&ankles)[2], float ease, Feet& feet, std::optional<float> base) {
    float over[2] = {};
    V normal[2] = {kUp, kUp};
    Hit middle = Floor(ctx, object, G<V>(object + kPosition), 0.3f, 3.0f);
    if (base) middle.met = true, middle.at.y = *base;
    if (middle.met && std::min(ankles[0].y, ankles[1].y) - middle.at.y < kStandingOver) {
        for (int leg = 0; leg < 2; leg++) {
            Hit floor = Floor(ctx, object, ankles[leg], 0.6f, 0.9f);
            float height = floor.at.y - middle.at.y;
            if (!floor.met || height < -kMostDown) continue;  // over an edge
            over[leg] = std::min(height, kMostUp);
            normal[leg] = floor.normal;
        }
    }
    for (int leg = 0; leg < 2; leg++) {
        feet.over[leg] += (over[leg] - feet.over[leg]) * ease;
        feet.normal[leg] = Unit(Mix(feet.normal[leg], normal[leg], ease));
    }
    float lower = std::min(over[0], over[1]);
    feet.drop += ((base ? lower : std::min(0.0f, lower)) - feet.drop) * ease;
}

// a leg bent so its ankle comes to an end, the knee staying on the side it was
void BendLeg(M (&bone)[kBones], const uint32_t (&leg)[4], V end, V forward, V normal) {
    auto [thigh, shin, foot, toes] = leg;
    V hip = bone[thigh].t;
    V knee = bone[shin].t;
    V ankle = bone[foot].t;
    float upper = Length(knee - hip);
    float lower = Length(ankle - knee);
    M from_foot;
    if (upper < 1e-4f || lower < 1e-4f || !Inverse(bone[foot], from_foot)) return;
    V way = Unit(end - hip);
    float reach = std::clamp(Length(end - hip), std::abs(upper - lower) + 1e-3f, (upper + lower) * 0.999f);
    constexpr float kStraight = 0.03f;  // a knee nearer than this to the line says nothing of its side
    V off = (knee - hip) - way * Dot(knee - hip, way);
    V side = Length(off) < kStraight || Dot(off, forward) < 0 ? Unit(forward - way * Dot(forward, way)) : Unit(off);
    float along = std::clamp((upper * upper + reach * reach - lower * lower) / (2 * upper * reach), -1.0f, 1.0f);
    V new_knee = hip + way * (upper * along) + side * (upper * std::sqrt(1 - along * along));
    V new_ankle = hip + way * reach;
    M at_hip = TurnAbout(Unit(knee - hip), Unit(new_knee - hip), hip);
    M at_knee = TurnAbout(Unit(Turned(ankle - knee, at_hip)), Unit(new_ankle - new_knee), new_knee);
    M new_foot = bone[foot];
    new_foot.t = new_ankle;
    new_foot = Then(new_foot, TurnAbout(kUp, Unit(Mix(kUp, normal, kTilt)), new_ankle));
    bone[thigh] = Then(bone[thigh], at_hip);
    bone[shin] = Then(Then(bone[shin], at_hip), at_knee);
    bone[toes] = Then(Then(bone[toes], from_foot), new_foot);
    bone[foot] = new_foot;
}

// The foot that comes down below the other leaves its print. A player's do not step: they leave one each stride.
struct Steps {
    int down = -1;
    V left[2];  // where the last print is
};
std::unordered_map<uint32_t, Steps> g_steps;  // by object
save::Keep g_keep_steps{g_steps};
constexpr size_t kMostWalkers = 256;
constexpr float kBelow = 0.03f;
constexpr float kStride = 0.75f;
constexpr float kAside = 0.1f;   // of the middle
constexpr float kFloorUnder = 1.4f;  // a player's middle, at the most
constexpr float kApart = 0.3f;
constexpr float kAnkleOver = 0.2f;  // the ground at the most
constexpr float kSoleAhead = 0.06f;  // of the ankle

void Print(V floor, float yaw) {
    V sole = floor + V{std::sin(yaw), 0, std::cos(yaw)} * kSoleAhead;
    game::AddFootprint(&sole.x, yaw);
}

void Stride(X86Context& ctx, uint32_t object, Steps& steps, float yaw) {
    V at = G<V>(object + kPosition);
    int next = steps.down == 0 ? 1 : 0;
    if (Length(V{at.x - steps.left[1 - next].x, 0, at.z - steps.left[1 - next].z}) < kStride) return;
    V foot = at + V{std::cos(yaw), 0, -std::sin(yaw)} * (next ? kAside : -kAside);
    Hit floor = Ray(ctx, object, foot, foot - kUp * kFloorUnder);
    if (!floor.met) return;
    steps.down = next;
    steps.left[next] = at;
    Print(floor.at, yaw);
}

}  // namespace

void game::LeaveFootprints(X86Context& ctx, uint32_t object, uint32_t instance) {
    uint8_t type = G<uint8_t>(object + kObjectType);
    float seconds = FrameSeconds();
    // a cutscene's actors go where the script has them, not where their objects stand or face: none, as the game
    constexpr uint32_t kCutscene = 0x1F6678;
    if (!Opt().snow || R32(kCutscene) || (type != kCharacter && type != kPlayer) || seconds <= 0) return;
    if (g_steps.size() > kMostWalkers) g_steps.clear();
    Steps& steps = g_steps[object];
    uint32_t world = R32(instance + kWorld);
    float yaw = G<float>(object + kYaw);
    if (type == kPlayer) return Stride(ctx, object, steps, yaw);
    V ankles[2] = {Load(world + kAnkles[0] * kMatrixSize).t, Load(world + kAnkles[1] * kMatrixSize).t};
    if (!Finite(ankles[0]) || !Finite(ankles[1])) return;
    int leg = ankles[0].y < ankles[1].y ? 0 : 1;
    if (leg == steps.down || ankles[1 - leg].y - ankles[leg].y < kBelow) return;
    if (Length(ankles[leg] - steps.left[leg]) < kApart) return;
    Hit floor = Floor(ctx, object, ankles[leg], 0.3f, kAnkleOver);
    if (!floor.met) return;
    steps.down = leg;
    steps.left[leg] = ankles[leg];
    // the way the foot points: an animation may have the body turned from where its object faces
    constexpr float kFootSeen = 0.03f;
    V points = Load(world + kToes[leg] * kMatrixSize).t - ankles[leg];
    if (Length(V{points.x, 0, points.z}) > kFootSeen) yaw = std::atan2(points.x, points.z);
    Print(floor.at, yaw);
}

void game::FeetOnGround(X86Context& ctx, uint32_t object, uint32_t instance, uint32_t parents) {
    uint32_t data = R32(object + kObjectData);
    uint8_t type = G<uint8_t>(object + kObjectType);
    float crouch = LanCrouch(object);
    const std::optional<float> base = CutsceneFloor(object);
    if ((!Opt().feet_on_ground && !crouch && !base) || (type != kCharacter && type != kPlayer && !base)) return;
    if (!base && (!data || G<float>(data + (type == kPlayer ? kPlayerHealth : kHealth)) <= 0)) return;
    uint32_t world = R32(instance + kWorld);
    V ankles[2] = {Load(world + kAnkles[0] * kMatrixSize).t, Load(world + kAnkles[1] * kMatrixSize).t};
    if (!Finite(G<V>(object + kPosition)) || !Finite(ankles[0]) || !Finite(ankles[1])) return;
    Feet& feet = g_feet[object];
    uint32_t frame = R32(kFrameCount);
    if (frame < feet.seen || frame - feet.seen > kAway) feet = {};  // another level's, or not drawn for a while
    if (!feet.seen) {
        Follow(ctx, object, ankles, 1, feet, base);
    } else if (float seconds = FrameSeconds(); seconds > 0 && feet.seen != frame) {
        Follow(ctx, object, ankles, 1 - std::exp(-kEase * seconds), feet, base);
    }
    feet.seen = frame;
    if (frame % kForgotten == 0) std::erase_if(g_feet, [&](const auto& f) { return frame - f.second.seen > kForgotten; });
    if (std::abs(feet.over[0]) + std::abs(feet.over[1]) + std::abs(feet.drop) + crouch < kSettled) return;

    M was[kBones];
    M now[kBones];
    bool moved[kBones] = {};
    for (uint32_t i = 0; i < kBones; i++) {
        was[i] = now[i] = Load(world + i * kMatrixSize);
        now[i].t.y += feet.drop - crouch;
    }
    float yaw = G<float>(object + kYaw);
    V forward{std::sin(yaw), 0, std::cos(yaw)};
    if (base) {  // a cutscene's actor may face another way than her object: the way the feet point
        V points{};
        for (int leg = 0; leg < 2; leg++) points = points + Load(world + kToes[leg] * kMatrixSize).t - ankles[leg];
        points.y = 0;
        if (Length(points) > 0.05f) forward = Unit(points);
    }
    for (int leg = 0; leg < 2; leg++) {
        BendLeg(now, kLegs[leg], ankles[leg] + kUp * feet.over[leg], forward, feet.normal[leg]);
        for (uint32_t bone : kLegs[leg]) moved[bone] = true;
    }
    // what hangs from a leg goes with it
    for (uint32_t i = 0; i < kBones; i++) {
        uint32_t parent = Parent(parents, i);
        M away;
        if (moved[i] || parent >= i || !moved[parent] || !Inverse(was[parent], away)) continue;
        now[i] = Then(Then(was[i], away), now[parent]);
        moved[i] = true;
    }
    for (uint32_t i = 0; i < kBones; i++) {
        if (Finite(now[i].t)) Store(world + i * kMatrixSize, now[i]);
    }
}
