// Ragdolls. A character who dies plays its death animation, then goes limp where that left it and settles with its
// weight on what is there: over steps and railings, against walls. Only its bones are laid: its object, its own fall and
// what the AI does with it go on underneath. From 007 Nightfire Remastered (MIT, third_party/nightfire_remastered).
//
// The bones' matrices are kept and 17 joints become points. The points fall in steps of a sixtieth, keep their
// distances, the torso as one piece, and meet the level along the game's ray. Arms and legs stay within what a shoulder,
// hip, knee and ankle allow, their swinging dies out, and a body holds the pose it has against small pushes. A bone's
// matrix is then its kept one, moved as its joint moved: the torso turned with its points, a limb's bone aimed at its
// next joint, and hands, face and clothes carried with what they hang from. A body that lies still sleeps, until a
// bullet goes into it, an explosion throws it or someone walks into it. A body turns as a whole no faster than a fall
// or a blast turns one, and hardly at all about the upright while its torso lies on something: what the steps' fixes
// added to its turning, which spun bodies round on the floor, goes again.
//
// A pose the animation leaves can break the limits, or be held against a wall, and then the steps put it right for good.
// That is no strength of the body's own: it lifts, rolls or speeds up nothing, or the body flails about. So what the
// joints do to each other is taken off again as far as it moves or turns the whole body, no joint gets faster by it, and
// a shoulder or hip that starts beyond its reach has that for its reach.
//
// The animation knows no walls or steps and can end inside them. So each joint is looked for from the one it hangs from,
// the pelvis from the object's middle, which the game keeps in the open: what the level is in front of is brought back
// out, a little a step.
#include <chrono>
#include <iterator>
#include <unordered_map>
#include <vector>

#include "common/options.h"
#include "common/save_keep.h"
#include "core/log.h"
#include "game/bones.h"
#include "game/fpsfixes/step.h"
#include "game/level_start.h"
#include "kernel/memory.h"
#include "kernel/ram.h"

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
// what each hangs from; the pelvis from where it was last in the open
constexpr Joint kFrom[kJoints] = {kJoints, kPelvis, kChest, kChest, kShoulderL, kElbowL, kChest, kShoulderR, kElbowR,
                                  kPelvis, kHipL, kKneeL, kAnkleL, kPelvis, kHipR, kKneeR, kAnkleR};
constexpr float kRadius[kJoints] = {0.12f, 0.12f, 0.1f,  0.07f, 0.05f, 0.05f, 0.07f, 0.05f, 0.05f,
                                    0.08f, 0.06f, 0.05f, 0.04f, 0.08f, 0.06f, 0.05f, 0.04f};
constexpr Joint kTorso[] = {kPelvis, kChest, kShoulderL, kShoulderR, kHipL, kHipR};
constexpr Joint kHeld[] = {kElbowL, kHandL, kElbowR, kHandR, kKneeL, kAnkleL, kKneeR, kAnkleR};

constexpr float kStep = 1.0f / 60;
constexpr float kGravity = 11.0f;   // units a second squared
constexpr float kKept = 0.985f;     // a step's motion kept into the next
constexpr float kSliding = 0.35f;   // and of a point's on the ground
constexpr float kSticks = 0.004f;   // a step's sliding less than this stops
constexpr float kMostFalling = 7.0f;  // units a second
constexpr int kPasses = 10;
constexpr float kPushReach = 0.08f;
constexpr float kPushAll = 0.32f;  // the share of a push the whole body takes
constexpr float kOwnReach = 2.5f;     // a joint further from the pelvis is one the model doesn't pose
constexpr float kStill = 0.0015f;     // a step's motion
constexpr int kStillSteps = 24;
constexpr int kAnchorSteps = 30;  // or the pelvis and head hardly moved in this long
constexpr int kMostSteps = 480;
constexpr int kMostAtOnce = 3;
constexpr uint32_t kUnseenFrames = 10;  // not drawn this long, it falls on unseen
constexpr int kMostUnseen = 100;
constexpr float kFloorSlope = 0.3f;

// what a joint met is kept for a few steps while it hardly moves, as the game's rays are slow
constexpr int kKeptSteps = 8;
constexpr float kKeptMove = 0.012f;
constexpr float kFast = 0.02f;         // a step's motion that has its own ray, for what is thin
constexpr float kLeaves = 0.03f;       // off a wall by this much, it is left
constexpr float kAlongWall = 0.15f;    // or along it
constexpr float kOutAStep = 0.03f;     // the most of the way out of a wall in a step
constexpr float kLimbRadius = 0.04f;   // between joints
constexpr float kEdgeLeast = 0.03f;    // a limb is over an edge when it goes in and out this far apart
constexpr float kMostEdge = 0.35f;
// milliseconds a frame for all bodies, and once for one that moved out of sight
constexpr double kMostMs = 2.0;
constexpr double kMostMsUnseen = 8.0;

// the death animation is over once the joints stay this slow for this long
constexpr float kPlayedSpeed = 0.25f;
constexpr float kPlayedStill = 0.12f;
constexpr float kPlayedLeast = 0.5f;  // seconds, as a fall can start slowly
constexpr float kPlayedMost = 6.0f;

// a bullet into a body on the ground: what of its way is level, and a hop, as the floor would take the rest
constexpr float kHop = 0.15f;
constexpr float kBodyPush = 7.0f;  // a second, where it went in
constexpr float kShotMost = 1.2f;    // times it: the speed shots give a body in all, or a burst would send it off
constexpr float kNextRound = 0.25f;  // the least share of it a round soon after another gets,
constexpr float kRecovers = 0.17f;   // and the seconds until one gets all of it again
constexpr float kNextPellet = 0.12f;  // the share of it each further one in a frame gets: a shotgun's

// an explosion: what it throws a lying body at where it went off, a second, less further out
constexpr float kBlastOut = 2.1f;
constexpr float kBlastUp = 1.45f;
constexpr float kBlastReach = 1.2f;   // times its radius
constexpr float kBlastSpin = 0.35f;   // how much more the near side of a body gets
constexpr float kBlastRise = 0.3f;    // off the floor it lies on

// the object goes with its body, as it says whether the body is drawn, once this far off
constexpr float kObjectStrays = 0.15f;

// someone walking into one: upright, round, about the object's middle
constexpr float kWalkerRadius = 0.28f;
constexpr float kWalkerFeet = 1.25f;  // below it, as it is 1 to 1.2 off the floor and limbs lie flat on that
constexpr float kWalkerTop = 0.6f;
constexpr float kWalks = 0.4f;        // units a second: slower ones are stood on
constexpr float kMostWalks = 12.0f;   // faster was put there
constexpr float kShoved = 0.5f;      // of the way out of them, a step
constexpr float kTorsoShoved = 0.5f;  // and of a torso's, which is heavy
constexpr float kMostShoved = 0.045f;

// how a torso's weight shares a limb's pull
constexpr float kTorsoGives = 0.2f;
constexpr float kNeckHolds = 0.5f;

// of how a limb moves apart from what it hangs from, lost a step
constexpr float kJointDrag = 0.05f;

// of a knee or foot that points backwards, put right a step
constexpr float kRoundShare = 0.2f;
constexpr float kRoundMost = 0.02f;

// the pose a body holds: what of the way back to it a step takes, and how fast it gives in to the new one
constexpr float kHolds = 0.04f;
constexpr float kYields = 0.01f;

// what the solving moves a joint further than it was going, a step
constexpr float kPutRight = 0.02f;

// how fast a body turns as a whole, radians a second: in the air, and with its torso on something; and what of its turn
// about the upright is lost a step lying
constexpr float kMostTurn = 6.0f;
constexpr float kMostTurnLying = 2.0f;
constexpr float kLyingSpinLost = 0.15f;
constexpr float kLying = 0.02f;  // a torso joint this far off a floor lies on it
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

// a surface a joint is kept out of
struct Plane {
    bool met = false;
    V at;
    V normal = kUp;
};

// an edge a limb lies over: the place that far down the limb is kept above it
struct Edge {
    bool met = false;
    float down = 0;
    V at;
    V normal = kUp;
};

struct Met {
    Plane wall;  // in front of it, seen from what it hangs from
    Plane floor;
    Edge edge;
    V asked;       // where it and what it hangs from were then
    V asked_from;
    int age = kKeptSteps;
};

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
    float reach[std::size(kReaches)];  // degrees: kReaches', or the animation's own, which knows no such limits
    V clear;                     // where the pelvis was last in the open
    Met met[kJoints];
    V anchor[2];
    float owed = 0;  // seconds not stepped yet
    int still = 0;
    int steps = 0;
    bool asleep = false;
    bool whole = true;  // it has a torso to fall with
    bool measured = false;  // radius is
};

struct Blast {
    V at;
    float reach = 0;
};

// by object
std::unordered_map<uint32_t, Body> g_bodies;
std::unordered_map<uint32_t, uint32_t> g_alive;  // the frame it was last drawn alive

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
struct Stood {
    uint32_t object;
    V at;
};
std::vector<Stood> g_stood;
std::vector<Walker> g_walkers;
uint32_t g_level = 0;  // the level start these belong to
save::Keep g_keep{g_bodies, g_alive, g_dying, g_stood, g_walkers, g_level};

// a push where it went in, and some of it on the whole body; way in units a second. One that goes that way already gets
// what is missing to the most
void Push(Body& b, V at, V way, float most) {
    V along = Unit(way);
    for (int i = 0; i < kJoints; i++) {
        V off = b.at[i] - at;
        float share = kPushAll + (1 - kPushAll) * std::exp(-Dot(off, off) / kPushReach);
        float has = Dot(b.at[i] - b.last[i], along) / kStep;
        float gets = std::clamp(most * share - has, 0.0f, Length(way) * share);
        b.last[i] = b.last[i] - along * (gets * kStep);
    }
}

// how much of its push a shot gives a body: a burst moves it about as far at any rate of fire
float ShotShare(const Body& b) {
    return b.asleep ? 1 : std::clamp(float(b.steps) * kStep / kRecovers, kNextRound, 1.0f);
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
    std::copy(std::begin(b.start), std::end(b.start), b.before);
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
    for (size_t i = 0; i < std::size(kReaches); i++) {
        const Reach& r = kReaches[i];
        V middle = Unit(b.axes.side * r.side + b.axes.up * r.up + b.axes.front * r.front);
        float along = std::clamp(Dot(Unit(b.at[r.to] - b.at[r.from]), middle), -1.0f, 1.0f);
        b.reach[i] = std::max(r.degrees, std::acos(along) * 180 / 3.14159265f);
    }
    std::copy(std::begin(kRadius), std::end(kRadius), b.radius);
    for (Joint limb : kHeld) {
        for (Joint torso : kTorso) b.held.push_back(Length(b.at[limb] - b.at[torso]));
    }
    b.clear = G<V>(object + kPosition);
}

// what is solid to a body: not people, who would carry it on their heads as they walk into it
Hit Solid(X86Context& ctx, uint32_t object, V from, V to) {
    Hit hit = Ray(ctx, object, from, to);
    uint8_t type = hit.on ? G<uint8_t>(hit.on + kObjectType) : 0;
    return type == kCharacter || type == kPlayer ? Ray(ctx, object, from, to, kLevelOnly) : hit;
}

Plane Faces(const Hit& hit, V from) {
    return {hit.met, hit.at, Dot(hit.normal, from - hit.at) < 0 ? hit.normal * -1 : hit.normal};
}

float Over(V at, const Plane& p, float radius) { return Dot(at - p.at, p.normal) - radius; }

// where a limb goes in one face and out of another, as over a step's edge. False when its end is inside
bool OverEdge(X86Context& ctx, uint32_t object, V from, V to, const Plane& in, Edge& edge) {
    Hit hit = Solid(ctx, object, to, from);
    float apart = Length(hit.at - in.at);
    if (!hit.met || apart < kEdgeLeast || apart > kMostEdge) return false;
    Plane out = Faces(hit, to);
    if (Dot(in.normal, out.normal) < -0.5f) return false;  // a thin wall: the end is behind it
    V way = Unit(to - from);
    float into = std::asin(std::clamp(std::abs(Dot(way, in.normal)), 0.0f, 1.0f));
    float back = std::asin(std::clamp(std::abs(Dot(way, out.normal)), 0.0f, 1.0f));
    float deep = apart * std::sin(into) * std::sin(back) / std::max(std::sin(into + back), 0.1f);
    edge.met = true;
    edge.normal = Unit(in.normal + out.normal);
    V middle = Mix(in.at, hit.at, 0.5f);
    edge.down = std::clamp(Length(middle - from) / std::max(Length(to - from), 1e-4f), 0.0f, 1.0f);
    edge.at = middle + edge.normal * (deep + kLimbRadius);
    return true;
}

// what a joint meets on the way from a place in the open, and the floor under it; returns where it is in the open
V Ask(X86Context& ctx, uint32_t object, const Body& b, int joint, V from, Met& met) {
    V at = b.at[joint];
    float radius = b.radius[joint];
    Plane wall = met.wall;
    met = {.asked = at, .asked_from = from, .age = 0};
    V way = Unit(at - from);
    V open = at;
    Plane ahead = Faces(Solid(ctx, object, from, at + way * radius), from);
    if (ahead.met && Length(ahead.at - from) < Length(at - from) && joint != kPelvis &&
        OverEdge(ctx, object, from, at, ahead, met.edge)) {
        ahead.met = false;
    }
    V moved = at - b.before[joint];
    if (!ahead.met && !met.edge.met && Length(moved) > kFast) {
        ahead = Faces(Solid(ctx, object, b.before[joint], at + Unit(moved) * radius), b.before[joint]);
    }
    if (ahead.met) {
        met.wall = ahead;
        if (Over(at, ahead, 0) < 0) open = ahead.at + ahead.normal * 0.01f;
    } else if (wall.met) {  // beside it still
        float off = Over(at, wall, radius);
        V along = at - wall.at - wall.normal * Dot(at - wall.at, wall.normal);
        if (off > -radius && off < kLeaves && Length(along) < kAlongWall) met.wall = wall;
    }
    Hit floor = Solid(ctx, object, open + kUp * 0.01f, open - kUp * (radius + 0.05f));
    if (floor.met && floor.normal.y > kFloorSlope) met.floor = Faces(floor, open + kUp);
    return open;
}

// each joint from the one it hangs from, as far as that is in the open
void Meet(X86Context& ctx, uint32_t object, Body& b) {
    V open[kJoints];
    for (int i = 0; i < kJoints; i++) {
        if (!b.posed[i]) {
            open[i] = i ? open[kFrom[i]] : b.clear;
            continue;
        }
        V from = i == kPelvis ? b.clear : open[kFrom[i]];
        Met& met = b.met[i];
        V stays = i == kPelvis ? met.asked_from : from;  // it moves with the pelvis itself
        bool moved = Length(b.at[i] - met.asked) > kKeptMove || Length(stays - met.asked_from) > kKeptMove;
        if (moved || ++met.age > kKeptSteps) {
            open[i] = Ask(ctx, object, b, i, from, met);
        } else {
            bool inside = met.wall.met && Over(b.at[i], met.wall, 0) < 0;
            open[i] = inside ? met.wall.at + met.wall.normal * 0.01f : b.at[i];
        }
    }
    b.clear = open[kPelvis];
}

// what is deep inside comes out a little a step: the planes as far as each joint goes now
void Ease(const Body& b, Met (&now)[kJoints]) {
    for (int i = 0; i < kJoints; i++) {
        now[i] = b.met[i];
        float most = std::max(kOutAStep, Length(b.at[i] - b.before[i]));
        for (Plane* p : {&now[i].wall, &now[i].floor}) {
            if (float over = p->met ? Over(b.at[i], *p, b.radius[i]) : 0; over < -most) {
                p->at = p->at + p->normal * (over + most);
            }
        }
        Edge& e = now[i].edge;
        if (!e.met) continue;
        float over = Dot(Mix(b.at[kFrom[i]], b.at[i], e.down) - e.at, e.normal);
        if (over < -kOutAStep) e.at = e.at + e.normal * (over + kOutAStep);
    }
}

void KeepOut(Body& b, const Met (&met)[kJoints]) {
    for (int i = 0; i < kJoints; i++) {
        if (const Edge& e = met[i].edge; e.met) {
            V& from = b.at[kFrom[i]];
            float over = Dot(Mix(from, b.at[i], e.down) - e.at, e.normal);
            float up = 1 - e.down;
            if (over < 0) {
                V out = e.normal * (-over / (up * up + e.down * e.down));
                from = from + out * up;
                b.at[i] = b.at[i] + out * e.down;
            }
        }
        for (const Plane* p : {&met[i].wall, &met[i].floor}) {
            if (!p->met) continue;
            if (float over = Over(b.at[i], *p, b.radius[i]); over < 0) b.at[i] = b.at[i] - p->normal * over;
        }
    }
}

// the game's poses sink a little into the floor: a joint that starts so stays so, and isn't lifted off it
void Measure(Body& b) {
    constexpr float kLeast = 0.01f;
    for (int i = 0; i < kJoints; i++) {
        const Plane& floor = b.met[i].floor;
        if (floor.met) b.radius[i] = std::clamp(b.radius[i] + Over(b.at[i], floor, b.radius[i]), kLeast, b.radius[i]);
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
    for (size_t i = 0; i < std::size(kReaches); i++) {
        const Reach& r = kReaches[i];
        if (!b.posed[r.from] || !b.posed[r.to]) continue;
        V middle = Unit(axes.side * r.side + axes.up * r.up + axes.front * r.front);
        V limb = b.at[r.to] - b.at[r.from];
        V way = Unit(limb);
        float most = b.reach[i] * 3.14159265f / 180;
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
    size_t next = 0;
    for (Joint limb : kHeld) {
        for (Joint torso : kTorso) {
            float& held = b.held[next++];
            if (!b.posed[limb]) continue;
            V apart = b.at[limb] - b.at[torso];
            float length = Length(apart);
            if (length < 1e-4f) continue;
            V pull = apart * ((held - length) / length * kHolds);
            b.at[limb] = b.at[limb] + pull * (1 - kTorsoGives);
            b.at[torso] = b.at[torso] - pull * kTorsoGives;
            held += (length - held) * kYields;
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

// how the joints' ways move and turn the body as a whole
struct Whole {
    bool sound = false;
    V middle;
    V move;
    V turn;  // radians
    V At(V at) const { return move + Cross(turn, at - middle); }
};

float WeightOf(const Body& b, int i) { return !b.posed[i] ? 0 : OfTorso(Joint(i)) ? 3.0f : i == kHead ? 2.0f : 1.0f; }

Whole AsWhole(const Body& b, const V (&from)[kJoints], const V (&to)[kJoints]) {
    Whole w;
    float all = 0;
    for (int i = 0; i < kJoints; i++) {
        float weight = WeightOf(b, i);
        w.middle = w.middle + to[i] * weight;
        w.move = w.move + (to[i] - from[i]) * weight;
        all += weight;
    }
    if (all <= 0) return w;
    w.middle = w.middle * (1 / all);
    w.move = w.move * (1 / all);
    // its turning: the momentum of the joints about the middle, over how hard the body is to turn
    V momentum{};
    float in[3][3] = {};
    for (int i = 0; i < kJoints; i++) {
        float weight = WeightOf(b, i);
        if (!weight) continue;
        V r = to[i] - w.middle;
        momentum = momentum + Cross(r, to[i] - from[i] - w.move) * weight;
        float rr = Dot(r, r), v[3] = {r.x, r.y, r.z};
        for (int a = 0; a < 3; a++)
            for (int c = 0; c < 3; c++) in[a][c] += weight * ((a == c ? rr : 0) - v[a] * v[c]);
    }
    M hard{{{in[0][0], in[0][1], in[0][2]}, {in[1][0], in[1][1], in[1][2]}, {in[2][0], in[2][1], in[2][2]}}, {}};
    M easy;
    if (!Inverse(hard, easy)) return w;
    w.turn = Turned(momentum, easy);
    w.sound = Finite(w.turn) && Finite(w.move);
    return w;
}

// What a body's joints do to each other moves and turns it no way as a whole: without this it would lift and roll
// itself, as a limb is put right without the torso being pushed back as hard
void NoWayByItself(Body& b, const V (&from)[kJoints]) {
    Whole w = AsWhole(b, from, b.at);
    if (!w.sound) return;
    for (int i = 0; i < kJoints; i++) {
        if (b.posed[i]) b.at[i] = b.at[i] - w.At(b.at[i]);
    }
}

// the body's turning as a whole kept within kMostTurn, and that about the upright dying away while it lies
void Unspin(Body& b, bool lying) {
    Whole w = AsWhole(b, b.last, b.at);
    if (!w.sound) return;
    V kept = w.turn;
    if (lying) kept.y *= 1 - kLyingSpinLost;
    float most = (lying ? kMostTurnLying : kMostTurn) * kStep;
    if (float now = Length(kept); now > most) kept = kept * (most / now);
    V lost = w.turn - kept;
    if (Length(lost) < 1e-6f) return;
    for (int i = 0; i < kJoints; i++) {
        if (b.posed[i]) b.last[i] = b.last[i] + Cross(lost, b.at[i] - w.middle);
    }
}

// Putting joints right is no push either: a limb whose bounds are at odds with each other or with a wall would be thrown
// about by them for good. A joint goes no faster than it, or the body as a whole, was going.
void Calm(Body& b, const V (&going)[kJoints]) {
    V all{};
    float count = 0;
    for (int i = 0; i < kJoints; i++) {
        if (b.posed[i]) all = all + going[i], count++;
    }
    float whole = count ? Length(all) / count : 0;
    for (int i = 0; i < kJoints; i++) {
        float most = std::max(Length(going[i]), whole);
        V jump = b.at[i] - b.before[i];
        if (Length(jump) > most + kPutRight) b.at[i] = b.before[i] + Unit(jump) * (most + kPutRight);
        V moved = b.at[i] - b.last[i];
        if (Length(moved) > most) b.last[i] = b.at[i] - Unit(moved) * most;
    }
}

bool Lies(const Body& b, const Met (&met)[kJoints]) {
    for (Joint i : kTorso) {
        if (met[i].floor.met && Over(b.at[i], met[i].floor, b.radius[i]) <= kLying) return true;
    }
    return false;
}

void Solve(Body& b, const Met (&met)[kJoints]) {
    const std::vector<Link>& links = Links();
    V was[kJoints];
    for (int pass = 0; pass < kPasses; pass++) {
        std::copy(std::begin(b.at), std::end(b.at), was);
        if (!pass) BendForward(b);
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
        NoWayByItself(b, was);
        KeepOut(b, met);
    }
}

// on a surface: no bounce off it, and little sliding
void Drag(V& at, V& last, V normal) {
    V moved = at - last;
    V along = moved - normal * Dot(moved, normal);
    at = at - (Length(along) < kSticks ? along : along * (1 - kSliding));
    if (float off = Dot(at - last, normal); off > 0) last = last + normal * off;
}

void DragAll(Body& b, const Met (&met)[kJoints]) {
    for (int i = 0; i < kJoints; i++) {
        for (const Plane* p : {&met[i].wall, &met[i].floor}) {
            if (p->met && Over(b.at[i], *p, b.radius[i]) <= 0.01f) Drag(b.at[i], b.last[i], p->normal);
        }
        const Edge& e = met[i].edge;
        if (!e.met || Dot(Mix(b.at[kFrom[i]], b.at[i], e.down) - e.at, e.normal) > 0.01f) continue;
        Drag(b.at[i], b.last[i], e.normal);
        Drag(b.at[kFrom[i]], b.last[kFrom[i]], e.normal);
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
    V was[kJoints];
    std::copy(std::begin(b.at), std::end(b.at), was);
    Hold(b);
    NoWayByItself(b, was);
    Shoved(b);
    V going[kJoints];
    for (int i = 0; i < kJoints; i++) going[i] = b.at[i] - b.before[i];
    Meet(ctx, object, b);
    if (!b.measured) Measure(b);
    Met met[kJoints];
    Ease(b, met);
    Solve(b, met);
    Calm(b, going);
    DragAll(b, met);
    Unspin(b, Lies(b, met));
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
    if (game::LevelStarts() != g_level) {  // a restart too
        g_bodies.clear();
        g_alive.clear();
        g_dying.clear();
        g_stood.clear();
        g_walkers.clear();
    }
    g_level = game::LevelStarts();
    constexpr uint32_t kForgotten = 600;
    if (frame % kForgotten) return;
    std::erase_if(g_alive, [&](const auto& a) { return frame - a.second > kForgotten; });
}

bool Alive(uint32_t object) {
    // the game's memory, as an object remembered for some frames can be gone
    auto there = [](uint32_t at) { return at - mem::kContiguousBase < mem::kRam - mem::kPage; };
    uint32_t data = R32(object + kObjectData);
    uint8_t type = G<uint8_t>(object + kObjectType);
    if (!there(data) || (type != kCharacter && type != kPlayer)) return false;
    return G<float>(data + (type == kPlayer ? kPlayerHealth : kHealth)) > 0;
}

// the living are looked for among all objects only now and then: there are thousands
void FindWalkers(uint32_t frame) {
    constexpr uint32_t kLook = 15;
    static uint32_t found = 0;
    static uint32_t looked = 0;
    if (frame == found) return;
    float seconds = frame == found + 1 ? FrameSeconds() : 0;
    found = frame;
    g_walkers.clear();
    for (Stood& s : g_stood) {
        if (!Alive(s.object)) continue;
        V at = G<V>(s.object + kPosition);
        float speed = seconds > 0 ? Length(at - s.at) / seconds : 0;
        s.at = at;
        if (speed > kWalks && speed < kMostWalks) g_walkers.push_back({s.object, at});
    }
    if (!g_stood.empty() && frame - looked < kLook) return;
    looked = frame;
    g_stood.clear();
    for (uint32_t object = R32(kObjects); object; object = R32(object + kNextObject)) {
        if (Alive(object)) g_stood.push_back({object, G<V>(object + kPosition)});
    }
}

bool DiedUnseen(uint32_t object, uint32_t frame) {
    auto it = g_alive.find(object);
    return it == g_alive.end() || frame - it->second > kUnseenFrames;
}

// true once the death animation has played
bool Played(uint32_t object, uint32_t holder, uint32_t world, uint32_t frame) {
    auto [it, fresh] = g_dying.try_emplace(object);
    Dying& d = it->second;
    // one that died unseen lies there already
    if (d.holder != holder) d = {.holder = holder, .seconds = DiedUnseen(object, frame) ? kPlayedLeast : 0};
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

double Now() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

// on by a frame's time, as far as the frame has time for it
void MoveOn(X86Context& ctx, uint32_t object, Body& b, uint32_t frame) {
    static uint32_t timed = 0;
    static double spent = 0;  // this frame, by all
    if (timed != frame) timed = frame, spent = 0;
    uint32_t frames = frame - b.frame;
    bool unseen = frames > kUnseenFrames;
    b.frame = frame;
    b.owed += FrameSeconds() * (unseen ? float(frames) : 1.0f);
    double from = Now();
    double most = unseen ? kMostMsUnseen : kMostMs - spent;
    for (int i = 0; i < (unseen ? kMostUnseen : kMostAtOnce) && b.owed >= kStep && !b.asleep; i++) {
        if (Now() - from > most) break;
        b.owed -= kStep;
        Step(ctx, object, b);
    }
    spent += Now() - from;
    b.owed = std::min(b.owed, kStep);
}

}  // namespace

void game::ShoveBody(uint32_t object, const float at[3], const float way[3], float strength) {
    auto it = g_bodies.find(object);
    if (it == g_bodies.end() || !it->second.whole) return;
    Body& b = it->second;
    V level{way[0], 0, way[2]};
    uint32_t frame = R32(kFrameCount);
    float share = b.shot == frame ? kNextPellet : ShotShare(b);
    Wake(b);
    b.shot = frame;
    Push(b, {at[0], at[1], at[2]}, (level + kUp * kHop) * (kBodyPush * strength * share), kBodyPush * strength * kShotMost);
}

void game::BlastBodies(X86Context& ctx, const float at[3], float radius) {
    if (!Opt().ragdolls) return;
    Blast blast{.at = V{at[0], at[1], at[2]} + kUp * kBlastRise, .reach = radius * kBlastReach};
    if (!Finite(blast.at)) return;
    for (auto& [object, b] : g_bodies) {
        V pelvis = b.at[kPelvis];
        float share = b.whole ? BlastShare(blast, pelvis) : 0;
        if (share <= 0 || Ray(ctx, object, blast.at, pelvis + kUp * kBlastRise, kLevelOnly).met) continue;
        Wake(b);
        Throw(b, blast, std::sqrt(share));
    }
}

void game::ForgetRagdoll(uint32_t object) {
    g_bodies.erase(object);
    g_alive.erase(object);
    g_dying.erase(object);
}

void game::BodyPlace(uint32_t object, float at[3]) {
    auto it = g_bodies.find(object);
    if (it == g_bodies.end()) return;
    V pelvis = it->second.at[kPelvis];
    at[0] = pelvis.x, at[1] = pelvis.y, at[2] = pelvis.z;
}

bool game::BodyMoves(uint32_t object) {
    auto it = g_bodies.find(object);
    if (it == g_bodies.end() || !Opt().ragdolls) return false;
    const Body& b = it->second;
    const uint32_t frame = R32(kFrameCount);
    if (!b.whole || b.frame == frame) return false;
    FindWalkers(frame);
    return !b.asleep || WalkedInto(b);
}

bool game::BodyFalls(X86Context& ctx, uint32_t object, uint32_t instance, uint32_t parents) {
    if (!Opt().ragdolls) {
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
        g_alive[object] = frame;
        return false;
    }
    FindWalkers(frame);
    if (!g_bodies.contains(object) && !Played(object, holder, world, frame)) return false;
    auto [it, fresh] = g_bodies.try_emplace(object);
    Body& b = it->second;
    if (fresh || b.holder != holder) Start(b, object, holder, world, frame);
    if (b.asleep && b.whole && WalkedInto(b)) Wake(b);
    if (!b.asleep && frame != b.frame) {
        MoveOn(ctx, object, b, frame);
        Lay(b, parents);
    }
    if (b.whole) Follow(object, b);
    for (uint32_t i = 0; i < kBones; i++) Store(world + i * kMatrixSize, b.laid[i]);
    return true;
}
