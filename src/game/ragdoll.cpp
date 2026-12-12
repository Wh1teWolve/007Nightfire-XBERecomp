// Ragdolls. A character who dies goes limp and falls with its weight, the push of the shot that killed it and what it
// lands on, in place of the death animations. Only its bones are laid: its object, its own fall and what the AI does
// with it go on underneath. From 007 Nightfire Remastered (MIT, third_party/nightfire_remastered).
//
// At the first dead frame the bones' matrices are kept and 17 joints become points that move on as they moved. The
// points fall in steps of a sixtieth, keep their distances, the torso as one piece, and meet the level along the game's
// ray. Arms and legs stay within what a shoulder, hip, knee and ankle allow, their swinging dies out, and a body holds
// the pose it has against small pushes, more so once it has lain still. A bone's matrix is then its kept one, moved as its joint moved: the torso turned with its points, a limb's bone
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
#include "game/level_start.h"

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
constexpr Joint kHeld[] = {kElbowL, kHandL, kElbowR, kHandR, kKneeL, kAnkleL, kKneeR, kAnkleR};

constexpr float kStep = 1.0f / 60;
constexpr float kGravity = 11.0f;   // units a second squared
constexpr float kKept = 0.985f;     // a step's motion kept into the next
constexpr float kSliding = 0.35f;   // and of a point's on the ground
constexpr float kSticks = 0.004f;   // a step's sliding less than this stops
constexpr float kMostLiving = 3.0f;  // units a second: what moved faster was put there
constexpr float kMostFalling = 7.0f;
constexpr int kPasses = 10;
constexpr float kPush = 1.4f;  // the killing shot's, a second, where it went in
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
constexpr uint32_t kUnseenFrames = 10;  // not drawn this long, it falls on unseen
constexpr int kMostUnseen = 100;
constexpr float kFloorSlope = 0.3f;
constexpr float kSunk = 0.1f;  // a point further under a surface is beside or below it, not on it

// AFTER: the death animation is over once the joints stay this slow for this long
constexpr float kPlayedSpeed = 0.25f;
constexpr float kPlayedStill = 0.12f;
constexpr float kPlayedLeast = 0.5f;  // seconds, as a fall can start slowly
constexpr float kPlayedMost = 6.0f;

// a bullet into a body on the ground: what of its way is level, and a hop, as the floor would take the rest
constexpr float kHop = 0.1f;
constexpr float kBodyPush = 3.0f;  // a second, where it went in
constexpr float kNextPellet = 0.06f;  // the share of it each further one in a frame gets: a shotgun's

// an explosion: what it throws a body at where it went off, a second, less further out
constexpr float kBlastOut = 3.5f;
constexpr float kBlastUp = 2.4f;
constexpr float kBlastLain = 0.6f;    // of it, for a body that lay there already
constexpr float kBlastReach = 1.2f;   // times its radius
constexpr float kBlastSpin = 0.35f;   // how much more the near side of a body gets
constexpr float kBlastRise = 0.3f;    // off the floor it lies on
constexpr uint32_t kBlastFrames = 30;  // who dies this soon after died of it

// the object goes with its body, as it says whether the body is drawn, once this far off
constexpr float kObjectStrays = 0.15f;

// someone walking into one: upright, round, about the object's middle
constexpr float kWalkerRadius = 0.28f;
constexpr float kWalkerFeet = 0.95f;  // below it
constexpr float kWalkerTop = 0.6f;
constexpr float kWalks = 0.4f;        // units a second: slower ones are stood on
constexpr float kMostWalks = 12.0f;   // faster was put there
constexpr float kShoved = 0.25f;      // of the way out of them, a step
constexpr float kTorsoShoved = 0.08f;  // and of a torso's, which is heavy
constexpr float kMostShoved = 0.012f;

// how a torso's weight shares a limb's pull
constexpr float kTorsoGives = 0.2f;
constexpr float kNeckHolds = 0.5f;

// of how a limb moves apart from what it hangs from, lost a step
constexpr float kJointDrag = 0.05f;

// of a knee or foot that points backwards, put right a step
constexpr float kRoundShare = 0.2f;
constexpr float kRoundMost = 0.02f;

// the pose a body holds: what of the way back to it a step takes, and how fast it gives in to the new one
constexpr float kLimpHolds = 0.002f;
constexpr float kLimpYields = 0.2f;
constexpr float kLainHolds = 0.04f;
constexpr float kLainYields = 0.01f;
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

// how far an upper arm and a thigh turn from their middle, in the torso's axes; out is away from the body
struct Reach {
    Joint from;
    Joint to;
    float side;
    float up;
    float front;
    float degrees;
};
constexpr Reach kReaches[] = {{kShoulderL, kElbowL, 0.8f, -0.5f, 0.5f, 88},
                              {kShoulderR, kElbowR, -0.8f, -0.5f, 0.5f, 88},
                              // the hips' bones are named for the other side
                              {kHipL, kKneeL, -0.15f, -1, 0.55f, 58},
                              {kHipR, kKneeR, 0.15f, -1, 0.55f, 58}};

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

// from the body as it was to its new axes
M TurnTo(const Axes& was, const Axes& to) {
    auto part = [&](float side, float up, float front) { return to.side * side + to.up * up + to.front * front; };
    M turn = kSame;
    turn.r[0] = part(was.side.x, was.up.x, was.front.x);
    turn.r[1] = part(was.side.y, was.up.y, was.front.y);
    turn.r[2] = part(was.side.z, was.up.z, was.front.z);
    return turn;
}

struct Body {
    uint32_t holder = 0;
    uint32_t frame = 0;  // the last counted
    uint32_t shot = 0;   // the last one it was shot in
    M kept[kBones];
    M away[kBones];  // their inverses
    M laid[kBones];
    V start[kJoints];
    V at[kJoints];
    V last[kJoints];    // a step ago, as the next step takes it
    V before[kJoints];  // a step ago, as it was
    float radius[kJoints];
    bool posed[kJoints];
    std::vector<float> lengths;  // of Links
    std::vector<float> held;     // the pose it holds: from each of kHeld to each of kTorso
    Axes axes;                   // at the start
    V anchor[2];
    float owed = 0;  // seconds not stepped yet
    int still = 0;
    int steps = 0;
    bool asleep = false;
    bool whole = true;  // it has a torso to fall with
    bool measured = false;  // radius is
    bool lain = false;      // still once, or its death animation played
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

struct Blast {
    uint32_t frame = 0;
    V at;
    float reach = 0;
};
std::vector<Blast> g_blasts;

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

float BlastShare(const Blast& blast, V at) { return std::clamp(1 - Length(at - blast.at) / blast.reach, 0.0f, 1.0f); }

void Throw(Body& b, const Blast& blast, float share) {
    V out = b.at[kPelvis] - blast.at;
    out.y = 0;
    V speed = Unit(out) * kBlastOut + kUp * kBlastUp;
    float near_by = Length(b.at[kPelvis] - blast.at);
    for (int i = 0; i < kJoints; i++) {
        float nearer = std::clamp(near_by - Length(b.at[i] - blast.at), -1.0f, 1.0f);
        b.last[i] = b.last[i] - speed * (share * (1 + kBlastSpin * nearer) * kStep);
    }
}

// true when an explosion killed it
bool BlownUp(Body& b) {
    const Blast* worst = nullptr;
    float most = 0;
    for (const Blast& blast : g_blasts) {
        float share = b.frame - blast.frame <= kBlastFrames ? BlastShare(blast, b.at[kPelvis]) : 0;
        if (share > most) most = share, worst = &blast;
    }
    if (worst) Throw(b, *worst, std::sqrt(most));
    return worst;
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
    std::copy(std::begin(kRadius), std::end(kRadius), b.radius);
    for (Joint limb : kHeld) {
        for (Joint torso : kTorso) b.held.push_back(Length(b.at[limb] - b.at[torso]));
    }
    b.lain = game::Opt().ragdolls == game::kRagdollsAfter;
    if (b.lain) {
        std::copy(std::begin(b.at), std::end(b.at), b.before);
        return;
    }
    if (auto it = g_living.find(object); it != g_living.end()) MoveOn(b, it->second);
    auto shot = g_shots.find(object);
    if (!BlownUp(b) && shot != g_shots.end()) Push(b, shot->second);
    std::copy(std::begin(b.at), std::end(b.at), b.before);
    static int logged = 0;
    if (logged++ < 8) LOGR("ragdoll: %08X falls, %zu bodies", object, g_bodies.size());
}

// what is solid to a body: not people, who would carry it on their heads as they walk into it
Hit Solid(X86Context& ctx, uint32_t object, V from, V to) {
    Hit hit = Ray(ctx, object, from, to);
    uint8_t type = hit.on ? G<uint8_t>(hit.on + kObjectType) : 0;
    return type == kCharacter || type == kPlayer ? Ray(ctx, object, from, to, kLevelOnly) : hit;
}

// what each point meets this step: on the way it moved, else the ground under it, from above so one that sank comes up
void Meet(X86Context& ctx, uint32_t object, const Body& b, Hit (&hits)[kJoints]) {
    for (int i = 0; i < kJoints; i++) {
        if (!b.posed[i]) continue;
        V moved = b.at[i] - b.last[i];
        if (Length(moved) > 0.005f) {
            Hit hit = Solid(ctx, object, b.last[i], b.at[i] + Unit(moved) * b.radius[i]);
            if (hit.met && Dot(hit.normal, moved) > 0) hit.normal = hit.normal * -1;
            hits[i] = hit;
        }
        if (hits[i].met) continue;
        Hit floor = Solid(ctx, object, b.at[i] + kUp * kSunk, b.at[i] - kUp * (b.radius[i] + 0.05f));
        // what it was under already, as a rail, doesn't lift it
        bool was_over = b.steps == 0 || Dot(b.last[i] - floor.at, floor.normal) > 0;
        if (floor.normal.y > kFloorSlope && was_over) hits[i] = floor;
    }
}

float Over(const Body& b, const Hit& hit, int joint) {
    return Dot(b.at[joint] - hit.at, hit.normal) - b.radius[joint];
}

void KeepOut(Body& b, const Hit (&hits)[kJoints]) {
    for (int i = 0; i < kJoints; i++) {
        if (!hits[i].met) continue;
        if (float over = Over(b, hits[i], i); over < 0) b.at[i] = b.at[i] - hits[i].normal * over;
    }
}

// the game's poses sink a little into the floor: a joint that starts so stays so, and isn't lifted off it
void Measure(Body& b, const Hit (&hits)[kJoints]) {
    constexpr float kLeast = 0.01f;
    for (int i = 0; i < kJoints; i++) {
        if (hits[i].met) b.radius[i] = std::clamp(b.radius[i] + Over(b, hits[i], i), kLeast, b.radius[i]);
    }
    b.measured = true;
}

bool OfTorso(Joint joint) { return std::find(std::begin(kTorso), std::end(kTorso), joint) != std::end(kTorso); }

// the torso's points back where one piece has them, and the head nearly
void OnePiece(Body& b) {
    M turn = TurnTo(b.axes, TorsoAxes(b.at));
    V middle{};
    for (Joint i : kTorso) middle = middle + b.at[i] - Turned(b.start[i] - b.start[kPelvis], turn);
    middle = middle * (1.0f / float(std::size(kTorso)));
    for (Joint i : kTorso) b.at[i] = middle + Turned(b.start[i] - b.start[kPelvis], turn);
    if (!b.posed[kHead]) return;
    V head = middle + Turned(b.start[kHead] - b.start[kPelvis], turn);
    b.at[kHead] = Mix(b.at[kHead], head, kNeckHolds);
}

void WithinReach(Body& b) {
    Axes axes = TorsoAxes(b.at);
    for (const Reach& r : kReaches) {
        if (!b.posed[r.from] || !b.posed[r.to]) continue;
        V middle = Unit(axes.side * r.side + axes.up * r.up + axes.front * r.front);
        V limb = b.at[r.to] - b.at[r.from];
        V way = Unit(limb);
        float most = r.degrees * 3.14159265f / 180;
        float along = Dot(way, middle);
        if (along >= std::cos(most)) continue;
        V aside = Unit(way - middle * along);
        V allowed = (middle * std::cos(most) + aside * std::sin(most)) * Length(limb);
        V back = (allowed - limb) * 0.5f;
        Joint end = Joint(r.to + 1);
        b.at[r.to] = b.at[r.to] + back * (1 - kTorsoGives);
        if (b.posed[end]) b.at[end] = b.at[end] + back * (1 - kTorsoGives);
        b.at[r.from] = b.at[r.from] - back * kTorsoGives;
    }
}

// towards the pose it holds, which gives in a little to where the limbs are. Each pull has its equal on the torso, so
// that a body doesn't lift or roll itself
void Hold(Body& b) {
    float holds = b.lain ? kLainHolds : kLimpHolds;
    float yields = b.lain ? kLainYields : kLimpYields;
    size_t next = 0;
    for (Joint limb : kHeld) {
        for (Joint torso : kTorso) {
            float& held = b.held[next++];
            if (!b.posed[limb]) continue;
            V apart = b.at[limb] - b.at[torso];
            float length = Length(apart);
            if (length < 1e-4f) continue;
            V pull = apart * ((held - length) / length * holds);
            b.at[limb] = b.at[limb] + pull * (1 - kTorsoGives);
            b.at[torso] = b.at[torso] - pull * kTorsoGives;
            held += (length - held) * yields;
        }
    }
}

// a limb swings less and less about what it hangs from
void SlowJoints(Body& b) {
    for (const Link& l : Links()) {
        if (l.least > 0 || OfTorso(l.b) || !b.posed[l.a] || !b.posed[l.b]) continue;
        V apart = (b.at[l.b] - b.last[l.b]) - (b.at[l.a] - b.last[l.a]);
        b.last[l.b] = b.last[l.b] + apart * kJointDrag;
        if (!OfTorso(l.a)) b.last[l.a] = b.last[l.a] - apart * (kJointDrag * 0.5f);
    }
}

// a joint that points the wrong way comes round a little each step, without gaining speed by it
void ComeRound(Body& b, Joint joint, V ahead, float behind) {
    if (behind >= 0) return;
    V by = ahead * std::min(-behind * kRoundShare, kRoundMost);
    b.at[joint] = b.at[joint] + by;
    b.last[joint] = b.last[joint] + by;
}

// knees bend forward and toes point that way
void BendForward(Body& b) {
    V front = TorsoAxes(b.at).front;
    for (Joint hip : {kHipL, kHipR}) {
        Joint knee = Joint(hip + 1);
        Joint ankle = Joint(hip + 2);
        Joint toe = Joint(hip + 3);
        if (!b.posed[knee] || !b.posed[ankle]) continue;
        V way = Unit(b.at[ankle] - b.at[hip]);
        V ahead = Unit(front - way * Dot(front, way));
        ComeRound(b, knee, ahead, Dot(b.at[knee] - b.at[hip], ahead));
        if (!b.posed[toe]) continue;
        V shin = Unit(b.at[ankle] - b.at[knee]);
        ahead = Unit(front - shin * Dot(front, shin));
        ComeRound(b, toe, ahead, Dot(b.at[toe] - b.at[ankle], ahead));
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

// the joints someone walks into give way, some of it a step
void Shoved(Body& b) {
    for (const Walker& w : g_walkers) {
        for (int i = 0; i < kJoints; i++) {
            if (!Reaches(w, b.at[i], kRadius[i])) continue;
            V off = b.at[i] - w.at;
            off.y = 0;
            float deep = kWalkerRadius + kRadius[i] - Length(off);
            float share = OfTorso(Joint(i)) ? kTorsoShoved : kShoved;
            V shove = Unit(off) * std::clamp(deep * share, 0.0f, kMostShoved);
            b.at[i] = b.at[i] + shove;
            b.last[i] = b.last[i] + shove;  // moved aside, not thrown
        }
    }
}

void Solve(Body& b, const Hit (&hits)[kJoints]) {
    const std::vector<Link>& links = Links();
    BendForward(b);
    for (int pass = 0; pass < kPasses; pass++) {
        for (size_t i = 0; i < links.size(); i++) {
            const Link& l = links[i];
            bool heavy_a = OfTorso(l.a);
            bool heavy_b = OfTorso(l.b);
            if (!b.posed[l.a] || !b.posed[l.b] || (heavy_a && heavy_b)) continue;
            V apart = b.at[l.b] - b.at[l.a];
            float length = Length(apart);
            if (length < 1e-5f || (l.least > 0 && length >= b.lengths[i])) continue;
            V over = apart * ((length - b.lengths[i]) / length);
            float share = heavy_a == heavy_b ? 0.5f : heavy_a ? kTorsoGives : 1 - kTorsoGives;
            b.at[l.a] = b.at[l.a] + over * share;
            b.at[l.b] = b.at[l.b] - over * (1 - share);
        }
        WithinReach(b);
        OnePiece(b);
        KeepOut(b, hits);
    }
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
    for (int i = 0; i < kJoints; i++) {
        if (b.posed[i]) most = std::max(most, Length(b.at[i] - b.before[i]));
    }
    b.still = most < kStill ? b.still + 1 : 0;
    bool settled = false;  // a limb on an edge can tremble for good
    if (b.steps % kAnchorSteps == 0) {
        settled = b.steps > 0 && Length(b.at[kPelvis] - b.anchor[0]) < 0.02f && Length(b.at[kHead] - b.anchor[1]) < 0.03f;
        b.anchor[0] = b.at[kPelvis];
        b.anchor[1] = b.at[kHead];
    }
    b.asleep = ++b.steps > kMostSteps || b.still > kStillSteps || settled;
    b.lain |= b.asleep;
}

void Step(X86Context& ctx, uint32_t object, Body& b) {
    std::copy(std::begin(b.at), std::end(b.at), b.before);
    SlowJoints(b);
    for (int i = 0; i < kJoints; i++) {
        if (!b.posed[i]) continue;
        V moved = b.at[i] - b.last[i];
        b.last[i] = b.at[i];
        b.at[i] = b.at[i] + moved * kKept - kUp * (kGravity * kStep * kStep);
    }
    Hold(b);
    Shoved(b);
    Hit hits[kJoints];
    Meet(ctx, object, b, hits);
    if (!b.measured) Measure(b, hits);
    Solve(b, hits);
    Drag(b, hits);
    bool sound = true;
    for (int i = 0; i < kJoints; i++) {
        V moved = b.at[i] - b.last[i];
        constexpr float kMost = kMostFalling * kStep;
        if (Length(moved) > kMost) b.last[i] = b.at[i] - Unit(moved) * kMost;
        // nor does what it met or hangs from throw it further
        V jump = b.at[i] - b.before[i];
        if (Length(jump) > kMost) b.at[i] = b.before[i] + Unit(jump) * kMost;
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
    M torso = TurnTo(b.axes, to);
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

// the game throws the object its own way, and a body shot about leaves it behind
void Follow(uint32_t object, const Body& b) {
    V off = b.at[kPelvis] - G<V>(object + kPosition);
    off.y = 0;
    if (Length(off) > kObjectStrays) G<V>(object + kPosition) = G<V>(object + kPosition) + off;
}

void ForgetLastLevel(uint32_t frame) {
    static uint32_t last = 0;
    if (game::LevelStarts() != last) {  // a restart too
        g_bodies.clear();
        g_living.clear();
        g_shots.clear();
        g_blasts.clear();
        g_dying.clear();
        g_stood.clear();
        g_walkers.clear();
    }
    last = game::LevelStarts();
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
    V level{way[0], 0, way[2]};
    Wake(b);
    uint32_t frame = R32(kFrameCount);
    float share = b.shot == frame ? kNextPellet : 1;
    b.shot = frame;
    Push(b, {.frame = b.frame, .at = {at[0], at[1], at[2]}, .way = level + kUp * kHop}, kBodyPush * share);
}

void game::BlastBodies(X86Context& ctx, const float at[3], float radius) {
    if (Opt().ragdolls == kRagdollsOff) return;
    Blast blast{.frame = R32(kFrameCount), .at = V{at[0], at[1], at[2]} + kUp * kBlastRise, .reach = radius * kBlastReach};
    if (!Finite(blast.at)) return;
    std::erase_if(g_blasts, [&](const Blast& b) { return blast.frame - b.frame > kBlastFrames; });
    g_blasts.push_back(blast);
    for (auto& [object, b] : g_bodies) {
        V pelvis = b.at[kPelvis];
        float share = b.whole ? BlastShare(blast, pelvis) : 0;
        if (share <= 0 || Ray(ctx, object, blast.at, pelvis + kUp * kBlastRise, kLevelOnly).met) continue;
        Wake(b);
        Throw(b, blast, std::sqrt(share) * kBlastLain);
    }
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
    if (fresh || b.holder != holder) {
        Start(b, object, holder, world, frame);
        auto alive = g_living.find(object);
        uint32_t seen = alive == g_living.end() ? 0 : alive->second.frame;
        if (frame - seen > kUnseenFrames) b.frame = seen;  // it died out of sight
    }
    if (b.whole && WalkedInto(b)) Wake(b);
    if (!b.asleep && frame != b.frame) {
        uint32_t frames = frame - b.frame;
        bool unseen = frames > kUnseenFrames;
        b.frame = frame;
        b.owed += FrameSeconds() * (unseen ? float(frames) : 1.0f);
        for (int i = 0; i < (unseen ? kMostUnseen : kMostAtOnce) && b.owed >= kStep && !b.asleep; i++) {
            b.owed -= kStep;
            Step(ctx, object, b);
        }
        b.owed = std::min(b.owed, kStep);
        Lay(b, parents);
    }
    if (b.whole) Follow(object, b);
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
