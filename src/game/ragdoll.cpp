// Ragdolls. A character who dies goes limp and falls with its weight, the push of the shot that killed it and what it
// lands on, in place of the death animations. Only its bones are laid: its object, its own fall and what the AI does
// with it go on underneath. From 007 Nightfire Remastered (MIT, third_party/nightfire_remastered).
//
// At the first dead frame the bones' matrices are kept and 17 joints become points that move on as they moved. The
// points fall in steps of a sixtieth, keep their distances, the torso as one piece, and meet the level along the game's
// ray. A bone's matrix is then its kept one, moved as its joint moved: the torso turned with its points, a limb's bone
// aimed at its next joint, and hands, face and clothes carried with what they hang from. A body that lies still sleeps,
// until a bullet goes into it or someone walks into it. Set to AFTER, the death animation plays to its end first.
#include <iterator>
#include <unordered_map>
#include <vector>

#include "common/options.h"
#include "core/log.h"
#include "game/bones.h"
#include "game/feats.h"
#include "game/fpsfixes/step.h"

namespace {

using namespace bones;

enum Joint {
    kPelvis, kChest, kHead,
    kShoulderL, kElbowL, kHandL,
    kShoulderR, kElbowR, kHandR,
    kHipL, kKneeL, kAnkleL, kToeL,
    kHipR, kKneeR, kAnkleR, kToeR,
    kJoints
};
constexpr uint32_t kBoneOf[kJoints] = {0, 3, 5, 19, 20, 21, 31, 32, 33, 49, 50, 51, 52, 53, 54, 55, 56};
constexpr float kRadius[kJoints] = {0.12f, 0.12f, 0.1f,  0.07f, 0.05f, 0.05f, 0.07f, 0.05f, 0.05f,
                                    0.08f, 0.06f, 0.05f, 0.04f, 0.08f, 0.06f, 0.05f, 0.04f};
constexpr Joint kTorso[] = {kPelvis, kChest, kShoulderL, kShoulderR, kHipL, kHipR};

constexpr float kStep = 1.0f / 60;
constexpr float kGravity = 11.0f;   // units a second squared
constexpr float kKept = 0.995f;     // a step's motion kept into the next
constexpr float kSliding = 0.55f;   // and of a point's on the ground
constexpr float kSticks = 0.004f;   // a step's sliding less than this stops
constexpr float kMostLiving = 6.0f;  // units a second: what moved faster was put there
constexpr float kMostFalling = 9.0f;
constexpr int kPasses = 10;
constexpr float kPush = 3.5f;  // the killing shot's, a second, where it went in
constexpr float kPushReach = 0.08f;
constexpr float kPushAll = 0.25f;  // the share of it the whole body takes
constexpr float kPushUp = 0.15f;
constexpr uint32_t kPushFrames = 10;  // the hit is this recent
constexpr float kOwnReach = 2.5f;     // a joint further from the pelvis is one the model doesn't pose
constexpr float kStill = 0.0015f;     // a step's motion
constexpr int kStillSteps = 24;
constexpr int kAnchorSteps = 30;  // or the pelvis and head hardly moved in this long
constexpr int kMostSteps = 480;
constexpr int kMostAtOnce = 4;
constexpr float kFloorSlope = 0.3f;

// AFTER: the death animation is over once the joints stay this slow for this long
constexpr float kPlayedSpeed = 0.25f;
constexpr float kPlayedStill = 0.12f;
constexpr float kPlayedLeast = 0.5f;  // seconds, as a fall can start slowly
constexpr float kPlayedMost = 6.0f;

// a bullet into a body on the ground: what of its way is level, and a hop, as the floor would take the rest
constexpr float kHop = 0.4f;
constexpr float kBodyPush = 8.0f;  // a second, where it went in
constexpr float kMostStray = 1.2f;  // from its object, which says whether it is drawn

// someone walking into one: upright, round, about the object's middle
constexpr float kWalkerRadius = 0.28f;
constexpr float kWalkerFeet = 0.95f;  // below it
constexpr float kWalkerTop = 0.6f;
constexpr float kWalks = 0.4f;        // units a second: slower ones are stood on
constexpr float kMostWalks = 12.0f;   // faster was put there
constexpr float kShoved = 0.5f;       // of the way out of them, a step
constexpr uint32_t kObjects = 0x1DF34C;
constexpr uint32_t kNextObject = 0x14;

// distances kept
struct Link {
    Joint a;
    Joint b;
    float least = 0;       // not 0: only this far apart at least
    Joint by = kJoints;    // and then a share of the limb's length over this joint
};
std::vector<Link> MakeLinks() {
    std::vector<Link> links;
    for (size_t i = 0; i < std::size(kTorso); i++) {
        for (size_t j = i + 1; j < std::size(kTorso); j++) links.push_back({kTorso[i], kTorso[j]});
    }
    for (Joint to : {kChest, kShoulderL, kShoulderR, kPelvis}) links.push_back({kHead, to});
    constexpr Link kLimbs[] = {{kShoulderL, kElbowL}, {kElbowL, kHandL}, {kShoulderR, kElbowR}, {kElbowR, kHandR},
                               {kHipL, kKneeL}, {kKneeL, kAnkleL}, {kAnkleL, kToeL}, {kKneeL, kToeL},
                               {kHipR, kKneeR}, {kKneeR, kAnkleR}, {kAnkleR, kToeR}, {kKneeR, kToeR},
                               // elbows and knees don't fold flat
                               {kShoulderL, kHandL, 0.35f, kElbowL}, {kShoulderR, kHandR, 0.35f, kElbowR},
                               {kHipL, kAnkleL, 0.5f, kKneeL}, {kHipR, kAnkleR, 0.5f, kKneeR},
                               // limbs stay out of the body and each other
                               {kHandL, kHipR, 0.25f}, {kHandR, kHipL, 0.25f},
                               {kKneeL, kKneeR, 0.12f}, {kAnkleL, kAnkleR, 0.12f}};
    links.insert(links.end(), std::begin(kLimbs), std::end(kLimbs));
    return links;
}
const std::vector<Link>& Links() {
    static const std::vector<Link> links = MakeLinks();
    return links;
}

// the joint a limb's bone points at
Joint AimOf(Joint joint) {
    switch (joint) {
        case kShoulderL: case kElbowL: case kShoulderR: case kElbowR:
        case kHipL: case kKneeL: case kAnkleL: case kHipR: case kKneeR: case kAnkleR:
            return Joint(joint + 1);
        default:
            return kJoints;
    }
}
Joint JointOf(uint32_t bone) {
    return Joint(std::find(std::begin(kBoneOf), std::end(kBoneOf), bone) - std::begin(kBoneOf));
}

struct Axes {
    V side;
    V up;
    V front;
};
Axes TorsoAxes(const V (&at)[kJoints]) {
    V up = Unit(at[kChest] - at[kPelvis]);
    V side = (at[kShoulderL] - at[kShoulderR]) + (at[kHipR] - at[kHipL]);
    side = Unit(side - up * Dot(side, up));
    return {side, up, Cross(side, up)};
}

struct Body {
    uint32_t holder = 0;
    uint32_t frame = 0;  // the last counted
    M kept[kBones];
    M away[kBones];  // their inverses
    M laid[kBones];
    V start[kJoints];
    V at[kJoints];
    V last[kJoints];    // a step ago, as the next step takes it
    V before[kJoints];  // a step ago, as it was
    bool posed[kJoints];
    std::vector<float> lengths;  // of Links
    Axes axes;                   // at the start
    V anchor[2];
    float owed = 0;  // seconds not stepped yet
    int still = 0;
    int steps = 0;
    bool asleep = false;
    bool whole = true;  // it has a torso to fall with
};

struct Living {
    uint32_t holder = 0;
    uint32_t frame = 0;
    float seconds = 0;  // between at and before
    V at[kJoints];
    V before[kJoints];
};

struct Shot {
    uint32_t frame = 0;
    V at;
    V way;
};

// by object
std::unordered_map<uint32_t, Body> g_bodies;
std::unordered_map<uint32_t, Living> g_living;
std::unordered_map<uint32_t, Shot> g_shots;

// a death animation being waited for
struct Dying {
    uint32_t holder = 0;
    float seconds = 0;
    float still = 0;
    V at[kJoints];
};
std::unordered_map<uint32_t, Dying> g_dying;

// the living, by object, and those of them who walk this frame
struct Walker {
    uint32_t object;
    V at;
};
std::unordered_map<uint32_t, V> g_stood;
std::vector<Walker> g_walkers;

void Watch(uint32_t object, uint32_t holder, uint32_t world, uint32_t frame) {
    Living& l = g_living[object];
    if (l.frame == frame && l.holder == holder) return;
    bool next = l.holder == holder && frame == l.frame + 1;
    for (int i = 0; i < kJoints; i++) {
        V at = G<V>(world + kBoneOf[i] * kMatrixSize + 0x30);
        l.before[i] = next ? l.at[i] : at;
        l.at[i] = at;
    }
    l.seconds = next ? FrameSeconds() : 0;
    l.holder = holder;
    l.frame = frame;
}

void MoveOn(Body& b, const Living& l) {
    if (l.holder != b.holder || b.frame - l.frame > 2 || l.seconds <= 0) return;
    for (int i = 0; i < kJoints; i++) {
        V speed = (l.at[i] - l.before[i]) * (1 / l.seconds);
        if (Length(speed) > kMostLiving) speed = Unit(speed) * kMostLiving;
        b.last[i] = b.at[i] - speed * kStep;
    }
}

void Push(Body& b, const Shot& shot, float push = kPush) {
    if (b.frame - shot.frame > kPushFrames) return;
    for (int i = 0; i < kJoints; i++) {
        V off = b.at[i] - shot.at;
        float share = kPushAll + (1 - kPushAll) * std::exp(-Dot(off, off) / kPushReach);
        b.last[i] = b.last[i] - shot.way * (push * share * kStep);
    }
}

void Start(Body& b, uint32_t object, uint32_t holder, uint32_t world, uint32_t frame) {
    b = {};
    b.holder = holder;
    b.frame = frame;
    for (uint32_t i = 0; i < kBones; i++) {
        b.kept[i] = b.laid[i] = Load(world + i * kMatrixSize);
        if (Inverse(b.kept[i], b.away[i])) continue;
        b.away[i] = kSame;
        b.away[i].t = b.kept[i].t * -1;
    }
    for (int i = 0; i < kJoints; i++) {
        V at = b.kept[kBoneOf[i]].t;
        b.posed[i] = Finite(at) && Length(at - b.kept[0].t) < kOwnReach;
        b.start[i] = b.posed[i] ? at : b.kept[0].t;
    }
    std::copy(std::begin(b.start), std::end(b.start), b.at);
    std::copy(std::begin(b.start), std::end(b.start), b.last);
    for (Joint joint : kTorso) b.whole &= b.posed[joint];
    if (!b.whole) {
        b.asleep = true;  // nothing to lay it by: it stays in the game's pose of the moment
        LOGR("ragdoll: %08X has no torso to fall with", object);
        return;
    }
    for (const Link& l : Links()) {
        float length = Length(b.at[l.b] - b.at[l.a]);
        if (l.least > 0) length = l.least;
        if (l.by != kJoints) length *= Length(b.at[l.by] - b.at[l.a]) + Length(b.at[l.b] - b.at[l.by]);
        b.lengths.push_back(length);
    }
    b.axes = TorsoAxes(b.at);
    if (auto it = g_living.find(object); it != g_living.end()) MoveOn(b, it->second);
    if (auto it = g_shots.find(object); it != g_shots.end()) Push(b, it->second);
    std::copy(std::begin(b.at), std::end(b.at), b.before);
    static int logged = 0;
    if (logged++ < 8) LOGR("ragdoll: %08X falls, %zu bodies", object, g_bodies.size());
}

// what each point meets this step: on the way it moved, else the ground under it, from above so one that sank comes up
void Meet(X86Context& ctx, uint32_t object, const Body& b, Hit (&hits)[kJoints]) {
    for (int i = 0; i < kJoints; i++) {
        if (!b.posed[i]) continue;
        V moved = b.at[i] - b.last[i];
        if (Length(moved) > 0.005f) {
            Hit hit = Ray(ctx, object, b.last[i], b.at[i] + Unit(moved) * kRadius[i]);
            if (hit.met && Dot(hit.normal, moved) > 0) hit.normal = hit.normal * -1;
            hits[i] = hit;
        }
        if (hits[i].met) continue;
        Hit floor = Ray(ctx, object, b.at[i] + kUp * 0.35f, b.at[i] - kUp * (kRadius[i] + 0.05f));
        if (floor.normal.y > kFloorSlope) hits[i] = floor;
    }
}

float Over(const Body& b, const Hit& hit, int joint) {
    return Dot(b.at[joint] - hit.at, hit.normal) - kRadius[joint];
}

void KeepOut(Body& b, const Hit (&hits)[kJoints]) {
    for (int i = 0; i < kJoints; i++) {
        if (!hits[i].met) continue;
        if (float over = Over(b, hits[i], i); over < 0) b.at[i] = b.at[i] - hits[i].normal * over;
    }
}

void BendKneesForward(Body& b) {
    V front = TorsoAxes(b.at).front;
    for (Joint hip : {kHipL, kHipR}) {
        Joint knee = Joint(hip + 1);
        Joint ankle = Joint(hip + 2);
        if (!b.posed[knee] || !b.posed[ankle]) continue;
        V way = Unit(b.at[ankle] - b.at[hip]);
        V ahead = Unit(front - way * Dot(front, way));
        float bent = Dot(b.at[knee] - b.at[hip], ahead);
        if (bent < 0) b.at[knee] = b.at[knee] - ahead * bent;
    }
}

void Wake(Body& b) {
    b.still = 0;
    b.steps = 0;
    if (!b.asleep || !b.whole) return;
    b.asleep = false;
    b.owed = 0;
    std::copy(std::begin(b.at), std::end(b.at), b.last);
    std::copy(std::begin(b.at), std::end(b.at), b.before);
}

bool Reaches(const Walker& w, V at, float radius) {
    V off = at - w.at;
    return off.y > -kWalkerFeet - radius && off.y < kWalkerTop && std::hypot(off.x, off.z) < kWalkerRadius + radius;
}

bool WalkedInto(const Body& b) {
    for (const Walker& w : g_walkers) {
        for (int i = 0; i < kJoints; i++) {
            if (b.posed[i] && Reaches(w, b.at[i], kRadius[i])) return true;
        }
    }
    return false;
}

// a push's level part, less what would take the body out of its object's reach
V Within(uint32_t object, const Body& b, V push) {
    V stray = b.at[kPelvis] - G<V>(object + kPosition);
    stray.y = 0;
    V out = Unit(stray);
    float further = Dot(push, out);
    return Length(stray) > kMostStray && further > 0 ? push - out * further : push;
}

// the joints someone walks into give way, some of it a step
void Shoved(uint32_t object, Body& b) {
    for (const Walker& w : g_walkers) {
        for (int i = 0; i < kJoints; i++) {
            if (!Reaches(w, b.at[i], kRadius[i])) continue;
            V off = b.at[i] - w.at;
            off.y = 0;
            float deep = kWalkerRadius + kRadius[i] - Length(off);
            b.at[i] = b.at[i] + Within(object, b, Unit(off) * (deep * kShoved));
        }
    }
}

void Solve(Body& b, const Hit (&hits)[kJoints]) {
    const std::vector<Link>& links = Links();
    for (int pass = 0; pass < kPasses; pass++) {
        for (size_t i = 0; i < links.size(); i++) {
            const Link& l = links[i];
            if (!b.posed[l.a] || !b.posed[l.b]) continue;
            V apart = b.at[l.b] - b.at[l.a];
            float length = Length(apart);
            if (length < 1e-5f || (l.least > 0 && length >= b.lengths[i])) continue;
            V half = apart * ((length - b.lengths[i]) / length * 0.5f);
            b.at[l.a] = b.at[l.a] + half;
            b.at[l.b] = b.at[l.b] - half;
        }
        KeepOut(b, hits);
    }
    BendKneesForward(b);
    KeepOut(b, hits);
}

// on a surface: no bounce off it, and little sliding
void Drag(Body& b, const Hit (&hits)[kJoints]) {
    for (int i = 0; i < kJoints; i++) {
        if (!hits[i].met || Over(b, hits[i], i) > 0.01f) continue;
        V normal = hits[i].normal;
        V moved = b.at[i] - b.last[i];
        V along = moved - normal * Dot(moved, normal);
        b.at[i] = b.at[i] - (Length(along) < kSticks ? along : along * (1 - kSliding));
        if (float off = Dot(b.at[i] - b.last[i], normal); off > 0) b.last[i] = b.last[i] + normal * off;
    }
}

void Rest(Body& b) {
    float most = 0;
    for (int i = 0; i < kJoints; i++) most = std::max(most, Length(b.at[i] - b.before[i]));
    b.still = most < kStill ? b.still + 1 : 0;
    bool settled = false;  // a limb on an edge can tremble for good
    if (b.steps % kAnchorSteps == 0) {
        settled = b.steps > 0 && Length(b.at[kPelvis] - b.anchor[0]) < 0.02f && Length(b.at[kHead] - b.anchor[1]) < 0.03f;
        b.anchor[0] = b.at[kPelvis];
        b.anchor[1] = b.at[kHead];
    }
    b.asleep = ++b.steps > kMostSteps || b.still > kStillSteps || settled;
}

void Step(X86Context& ctx, uint32_t object, Body& b) {
    std::copy(std::begin(b.at), std::end(b.at), b.before);
    for (int i = 0; i < kJoints; i++) {
        V moved = b.at[i] - b.last[i];
        b.last[i] = b.at[i];
        b.at[i] = b.at[i] + moved * kKept - kUp * (kGravity * kStep * kStep);
    }
    Shoved(object, b);
    Hit hits[kJoints];
    Meet(ctx, object, b, hits);
    Solve(b, hits);
    Drag(b, hits);
    bool sound = true;
    for (int i = 0; i < kJoints; i++) {
        V moved = b.at[i] - b.last[i];
        constexpr float kMost = kMostFalling * kStep;
        if (Length(moved) > kMost) b.last[i] = b.at[i] - Unit(moved) * kMost;
        sound &= Finite(b.at[i]);
    }
    if (!sound) {
        std::copy(std::begin(b.before), std::end(b.before), b.at);
        std::copy(std::begin(b.before), std::end(b.before), b.last);
    }
    Rest(b);
}

// the bones where the points are, between the last two steps
void Lay(Body& b, uint32_t parents) {
    V at[kJoints];
    float share = b.asleep ? 1.0f : b.owed / kStep;
    for (int i = 0; i < kJoints; i++) at[i] = Mix(b.before[i], b.at[i], share);
    Axes to = TorsoAxes(at);
    auto part = [&](float side, float up, float front) { return to.side * side + to.up * up + to.front * front; };
    M torso;
    torso.r[0] = part(b.axes.side.x, b.axes.up.x, b.axes.front.x);
    torso.r[1] = part(b.axes.side.y, b.axes.up.y, b.axes.front.y);
    torso.r[2] = part(b.axes.side.z, b.axes.up.z, b.axes.front.z);
    torso.t = at[kPelvis] - Turned(b.start[kPelvis], torso);
    M moved[kBones];  // from each bone's kept place to its new one
    for (uint32_t i = 0; i < kBones; i++) {
        uint32_t parent = Parent(parents, i);
        bool root = i == 0 || parent >= i;
        const M& with = root ? torso : moved[parent];
        M now = Then(b.kept[i], with);
        Joint joint = JointOf(i);
        Joint aim = joint < kJoints ? AimOf(joint) : kJoints;
        if (!root && aim < kJoints && b.posed[aim] && b.posed[joint]) {
            now.t = at[joint];
            V was = Unit(Turned(b.start[aim] - b.start[joint], with));
            now = Then(now, TurnAbout(was, Unit(at[aim] - at[joint]), now.t));
        }
        b.laid[i] = now;
        moved[i] = Then(b.away[i], now);
    }
}

// a level's start counts its frames from 1
void ForgetLastLevel(uint32_t frame) {
    static uint32_t last = 0;
    if (frame < last) {
        g_bodies.clear();
        g_living.clear();
        g_shots.clear();
        g_dying.clear();
        g_stood.clear();
        g_walkers.clear();
    }
    last = frame;
    constexpr uint32_t kForgotten = 600;
    if (frame % kForgotten) return;
    std::erase_if(g_living, [&](const auto& l) { return frame - l.second.frame > kForgotten; });
    std::erase_if(g_shots, [&](const auto& s) { return frame - s.second.frame > kForgotten; });
}

bool Alive(uint32_t object) {
    uint32_t data = R32(object + kObjectData);
    uint8_t type = G<uint8_t>(object + kObjectType);
    if (!data || (type != kCharacter && type != kPlayer)) return false;
    return G<float>(data + (type == kPlayer ? kPlayerHealth : kHealth)) > 0;
}

void FindWalkers(uint32_t frame) {
    static uint32_t found = 0;
    if (frame == found) return;
    bool next = frame == found + 1;
    found = frame;
    g_walkers.clear();
    std::unordered_map<uint32_t, V> stood;
    float seconds = FrameSeconds();
    for (uint32_t object = R32(kObjects); object; object = R32(object + kNextObject)) {
        if (!Alive(object)) continue;
        V at = G<V>(object + kPosition);
        stood[object] = at;
        auto was = g_stood.find(object);
        if (!next || seconds <= 0 || was == g_stood.end()) continue;
        float speed = Length(at - was->second) / seconds;
        if (speed > kWalks && speed < kMostWalks) g_walkers.push_back({object, at});
    }
    g_stood = std::move(stood);
}

// AFTER: true once the death animation has played
bool Played(uint32_t object, uint32_t holder, uint32_t world) {
    auto [it, fresh] = g_dying.try_emplace(object);
    Dying& d = it->second;
    if (d.holder != holder) d = {.holder = holder};
    float seconds = FrameSeconds();
    float most = 0;
    for (int i = 0; i < kJoints; i++) {
        V at = G<V>(world + kBoneOf[i] * kMatrixSize + 0x30);
        if (Length(at - G<V>(world + 0x30)) < kOwnReach) most = std::max(most, Length(at - d.at[i]));
        d.at[i] = at;
    }
    if (seconds <= 0) return false;
    d.seconds += seconds;
    d.still = most < kPlayedSpeed * seconds ? d.still + seconds : 0;
    if ((d.seconds < kPlayedLeast || d.still < kPlayedStill) && d.seconds < kPlayedMost) return false;
    g_dying.erase(it);
    return true;
}

}  // namespace

void game::ShoveBody(uint32_t object, const float at[3], const float way[3]) {
    auto it = g_bodies.find(object);
    if (it == g_bodies.end() || !it->second.whole) return;
    Body& b = it->second;
    V level = Within(object, b, {way[0], 0, way[2]});
    Wake(b);
    Push(b, {.frame = b.frame, .at = {at[0], at[1], at[2]}, .way = level + kUp * kHop}, kBodyPush);
}

void game::BodyPlace(uint32_t object, float at[3]) {
    auto it = g_bodies.find(object);
    if (it == g_bodies.end()) return;
    V pelvis = it->second.at[kPelvis];
    at[0] = pelvis.x, at[1] = pelvis.y, at[2] = pelvis.z;
}

bool game::BodyFalls(X86Context& ctx, uint32_t object, uint32_t instance, uint32_t parents) {
    if (Opt().ragdolls == kRagdollsOff) {
        g_bodies.clear();
        g_dying.clear();
        return false;
    }
    uint32_t data = R32(object + kObjectData);
    if (!data || G<uint8_t>(object + kObjectType) != kCharacter) return false;
    uint32_t world = R32(instance + kWorld);
    uint32_t holder = R32(object + kHolder);
    uint32_t frame = R32(kFrameCount);
    ForgetLastLevel(frame);
    if (G<float>(data + kHealth) > 0) {
        g_bodies.erase(object);
        g_dying.erase(object);
        Watch(object, holder, world, frame);
        return false;
    }
    FindWalkers(frame);
    bool waits = Opt().ragdolls == kRagdollsAfter && !g_bodies.contains(object);
    if (waits && !Played(object, holder, world)) return false;
    auto [it, fresh] = g_bodies.try_emplace(object);
    Body& b = it->second;
    if (fresh || b.holder != holder) Start(b, object, holder, world, frame);
    if (b.whole && WalkedInto(b)) Wake(b);
    if (!b.asleep && frame != b.frame) {
        b.frame = frame;
        b.owed += FrameSeconds();
        for (int i = 0; i < kMostAtOnce && b.owed >= kStep && !b.asleep; i++) {
            b.owed -= kStep;
            Step(ctx, object, b);
        }
        b.owed = std::min(b.owed, kStep);
        Lay(b, parents);
    }
    for (uint32_t i = 0; i < kBones; i++) Store(world + i * kMatrixSize, b.laid[i]);
    return true;
}

// a hit's damage, cdecl (who: an object and its data, hit, scale)
X86_EXTERN_FUNC(__imp__sub_0003D900);
X86_FUNC(sub_0003D900) {
    constexpr uint32_t kHitNormal = 0x10;
    constexpr uint32_t kHitPosition = 0x38;
    constexpr uint32_t kHitShot = 0x4C;  // the round's object
    constexpr uint32_t kShooter = 0x24;  // in the round's data
    uint32_t who = R32(ctx.esp + 4);
    uint32_t hit = R32(ctx.esp + 8);
    uint32_t round = hit ? R32(hit + kHitShot) : 0;
    uint32_t round_data = round ? R32(round + kObjectData) : 0;
    uint32_t shooter = round_data ? R32(round_data + kShooter) : 0;
    if (who && round) game::SawHit(R32(who), round);
    if (game::Opt().ragdolls == game::kRagdollsOn && who && hit) {
        Shot shot{.frame = R32(game::kFrameCount), .at = G<V>(hit + kHitPosition)};
        V way = shooter ? Unit(shot.at - G<V>(shooter + kPosition)) : Unit(G<V>(hit + kHitNormal) * -1);
        shot.way = Unit(way + kUp * kPushUp);  // a little up: not into the floor
        if (Finite(shot.at) && Finite(shot.way) && Length(way) > 0.5f) g_shots[R32(who)] = shot;
    }
    __imp__sub_0003D900(ctx, base);
}
