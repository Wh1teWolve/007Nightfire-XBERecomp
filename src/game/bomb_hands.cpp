#include "game/bomb_hands.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace {

using bones::M;
using bones::V;
using game::BombHands;

constexpr float kDegree = 0.01745329f;
constexpr float kHand = 0.45f;  // the size of the console's hands before the eyes
constexpr float kFore = 0.638f * kHand, kUpper = 0.49f * kHand;

M Turn(V axis, float degrees) {
    axis = bones::Unit(axis);
    const float c = std::cos(degrees * kDegree), s = std::sin(degrees * kDegree), k = 1 - c;
    auto turned = [&](V v) { return v * c + bones::Cross(axis, v) * s + axis * (bones::Dot(axis, v) * k); };
    return {{turned({1, 0, 0}), turned({0, 1, 0}), turned({0, 0, 1})}, {}};
}
M Of(const M& outer, const M& inner) { return bones::Then(inner, outer); }
V At(const M& m, V p) { return bones::Turned(p, m) + m.t; }
float Ease(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3 - 2 * x);
}

// A grip: where the wrist is and how the hand is turned from its first way, then a finger's bend, its spread and its two
// further bends, for the middle, ring, small and first fingers; the thumb's root about three axes, and its two bends.
using Grip = std::array<float, 27>;
constexpr Grip kEnd{0.1314f, -0.1270f, 0.0104f, -43.5f, -7.6f, -15.1f, 38.6f, -1.2f, 23.0f, 4.3f, 37.9f, -18.9f, 15.2f, -2.0f,
                    23.4f, -9.9f, 20.3f, 11.1f, 39.3f, 13.7f, 26.3f, 9.8f, -7.7f, 40.5f, 7.3f, 43.0f, 14.3f};
constexpr Grip kOpen{-0.1080f, -0.0649f, -0.0003f, -11.3f, 11.2f, -6.4f, 27.8f, -1.0f, 42.7f, 47.5f, 24.4f, 5.3f, 42.9f, 46.0f,
                     11.7f, 6.6f, 36.3f, 40.2f, 22.3f, 4.1f, 47.2f, 37.8f, -27.0f, 27.9f, -8.8f, 15.4f, -16.5f};
constexpr Grip kShut{-0.1088f, -0.0714f, 0.0351f, -32.7f, 1.5f, -13.4f, 20.0f, -3.0f, 55.9f, 51.2f, 17.0f, -0.7f, 53.0f, 58.6f,
                     13.7f, 6.0f, 45.7f, 67.3f, 13.8f, 13.6f, 48.2f, 40.5f, -3.8f, -6.4f, -22.9f, -12.1f, 46.4f};
constexpr Grip kPoint{0, 0, 0, 0, 0, 0, 70, 0, 85, 50, 72, 0, 85, 50, 75, 2, 80, 45, 14, -2, 22, 14, -22, 46, -40, 34, 42};
constexpr M kAcross{{{0, 0, 1}, {1, 0, 0}, {0, 1, 0}}, {}};  // the hand's axes in the bomb's and the pliers', to begin with
constexpr V kFingerTip{0.02497f, 0.03255f, 0.14572f};         // of the first finger as it points, in the hand's

// the joints of a right hand's fingers, each from the one before, in the console's metres
constexpr V kJoints[5][3] = {{{-0.017f, 0.019f, 0.191f}, {0.004f, -0.002f, 0.062f}, {0, 0, 0.057f}},
                             {{-0.010f, -0.025f, 0.186f}, {0.007f, -0.010f, 0.059f}, {-0.002f, -0.006f, 0.043f}},
                             {{-0.001f, -0.070f, 0.169f}, {-0.002f, -0.012f, 0.046f}, {-0.002f, -0.010f, 0.036f}},
                             {{-0.015f, 0.067f, 0.193f}, {0.004f, 0.011f, 0.052f}, {-0.002f, 0.007f, 0.046f}},
                             {{0, 0.066f, 0.070f}, {0.013f, 0.039f, 0.044f}, {0.022f, 0.023f, 0.048f}}};
constexpr float kSpread[4] = {0, -7.94f, -15.52f, 8.65f};
constexpr size_t kThumb = 4;

using Hand = std::array<M, 16>;  // the hand, then three bones a finger

M Wrist(const Grip& g) {
    M hand = Of(Turn({1, 0, 0}, g[3]), Of(Turn({0, 1, 0}, g[4]), Of(Turn({0, 0, 1}, g[5]), kAcross)));
    hand.t = {g[0], g[1], g[2]};
    return hand;
}

Hand Made(const Grip& g, const M& hand) {
    Hand out;
    out[0] = hand;
    for (size_t f = 0; f < 5; f++) {
        const float* q = &g[6 + f * 4];
        V p = kJoints[f][0];
        M r = Of(Turn({1, 0, 0}, q[0]), Of(Turn({0, 1, 0}, q[1]), Turn({0, 0, 1}, q[2])));  // the thumb's
        for (size_t s = 0; s < 3; s++) {
            if (f == kThumb) {
                if (s) r = Of(r, Turn(bones::Cross(kJoints[f][1], kJoints[f][2]), q[2 + s]));
            } else {
                const float bend = q[0] + (s ? q[2] : 0) + (s > 1 ? q[3] : 0);
                r = Of(Turn({0, 1, 0}, bend), Turn({1, 0, 0}, s ? kSpread[f] : q[1]));
            }
            M bone = Of(hand, r);
            bone.t = At(hand, p * kHand);
            out[1 + f * 3 + s] = bone;
            if (s < 2) p = p + bones::Turned(kJoints[f][s + 1], r);
        }
    }
    return out;
}

// the left hand's is the right's in a mirror
M Mirrored(const M& m) {
    return {{{m.r[0].x, -m.r[0].y, -m.r[0].z}, {-m.r[1].x, m.r[1].y, m.r[1].z}, {-m.r[2].x, m.r[2].y, m.r[2].z}}, {-m.t.x, m.t.y, m.t.z}};
}

Hand Holding(const Grip& g, const M& thing, bool left = false) {
    Hand h = Made(g, Wrist(g));
    for (M& m : h) m = bones::Then(left ? Mirrored(m) : m, thing);
    return h;
}

Grip Between(const Grip& a, const Grip& b, float k) {
    Grip g;
    for (size_t i = 0; i < g.size(); i++) g[i] = std::lerp(a[i], b[i], k);
    return g;
}

// the forearm on from the wrist, partly straight behind the hand and partly to where the elbow is, and the upper arm on
// from there, out of the view
void Place(BombHands& out, const Hand& hand, bool left) {
    constexpr float kStraight = 0.85f;
    const V elbow = bones::Mix({left ? 0.26f : -0.26f, -0.36f, 0.02f}, hand[0].t - bones::Unit(hand[0].r[2]) * kFore, kStraight);
    const size_t at = left ? 1 : 19;
    const V wrist = hand[0].t, way = bones::Unit(elbow - wrist), bend = wrist + way * kFore;
    const V back = bones::Unit({left ? 0.35f : -0.35f, 0.05f, -1});
    auto along = [](const M& from, V to) {
        M m = from;
        m.t = {};
        return bones::Then(m, bones::TurnAbout(from.r[2], to, {}));
    };
    M fore = along(hand[0], way * -1.0f), upper = along(fore, back * -1.0f);
    fore.t = bend, upper.t = bend + back * kUpper;
    out.arms[at] = upper, out.arms[at + 1] = fore;
    for (size_t i = 0; i < hand.size(); i++) out.arms[at + 2 + i] = hand[i];
    for (size_t i = at; i < at + 18; i++)
        for (V& r : out.arms[i].r) r = r * kHand;
}

// the bomb somewhere: its face tilted from level to the eyes, and turned in its own plane, degrees
struct Stand {
    V at;
    float tilt, turned = 0;
};
M Standing(const Stand& s) {
    const float c = std::cos(s.tilt * kDegree), n = std::sin(s.tilt * kDegree);
    M m = Of({{{-1, 0, 0}, {0, n, c}, {0, c, -n}}, {}}, Turn({0, 0, 1}, s.turned));
    m.t = s.at;
    return m;
}

// ---- the plant ----
struct Key {
    float x, y, at;  // on the bomb's face, and when it is pressed, seconds
};
constexpr Key kKeys[] = {{-0.0142f, -0.0131f, 0.86f}, {-0.0142f, 0.0023f, 1.12f}, {0.0138f, -0.0285f, 1.42f}, {0.0138f, -0.0131f, 1.68f}, {0.0331f, -0.0285f, 2.08f}};
constexpr float kKeyTop = 0.088f;

BombHands Plant(float t) {
    constexpr V kBelow{0, -0.55f, 0.34f}, kHeld{0, -0.105f, 0.385f}, kGround{0, -0.62f, 0.52f};
    BombHands out{};
    out.arms[0] = bones::kSame;
    const float up = Ease(t / 0.60f), down = Ease((t - 2.55f) / 0.62f);
    Stand s{bones::Mix(kBelow, kHeld, up), std::lerp(30.0f, 50.0f, up)};
    if (down > 0) s = {bones::Mix(kHeld, kGround, down * down), std::lerp(50.0f, 8.0f, down)};
    float lift = 1, given = 0;
    for (const Key& k : kKeys) {
        lift = std::min(lift, std::fabs(t - k.at) / 0.09f);
        given += std::max(0.0f, 1 - std::fabs(t - k.at) / 0.07f);
    }
    s.at = s.at + V{0, -0.0022f, 0.0016f} * given;  // a press moves it a little
    out.bomb = Standing(s);

    size_t i = 0;
    while (i + 1 < std::size(kKeys) && t >= kKeys[i + 1].at) i++;
    const Key &a = kKeys[i], &b = kKeys[std::min(i + 1, std::size(kKeys) - 1)];
    const float on = b.at > a.at ? Ease((t - a.at - 0.06f) / (b.at - a.at - 0.12f)) : 0;
    const V tip{std::lerp(a.x, b.x, on), std::lerp(a.y, b.y, on), kKeyTop + 0.013f * lift};
    constexpr V kWay{-0.2997f, 0.6594f, -0.6894f}, kPalm{-0.6317f, -0.6787f, -0.3746f};  // the finger's, and the palm's
    M points{{kPalm, bones::Cross(kWay, kPalm), kWay}, {}};
    points.t = tip - bones::Turned(kFingerTip, points);

    const float free = Ease((t - 0.52f) / 0.28f) * (1 - Ease((t - 2.16f) / 0.34f));
    M wrist = bones::Between(Wrist(kEnd), points, free);
    wrist.t = wrist.t + V{0.03f, -0.02f, 0.05f} * (free * (1 - free) * 4);
    Hand right = Made(Between(kEnd, kPoint, free), wrist);
    for (M& m : right) m = bones::Then(m, out.bomb);
    Place(out, right, false);
    Place(out, Holding(kEnd, out.bomb, true), true);
    return out;
}

// ---- the defusing ----
struct Wire {
    V at;      // where it is cut, in the bomb's axes
    float cut;  // when
};
constexpr Wire kWires[] = {{{0.102f, -0.0375f, 0.0635f}, 2.35f}, {{0.102f, -0.0205f, 0.0685f}, 4.05f}, {{0.102f, 0.004f, 0.0545f}, 5.75f}};
constexpr float kOpens = 24;  // degrees between the halves
constexpr float kBackFrom = 6.25f;  // the bomb to its place again

// the pliers along a way, turned about it so that the arm comes from below on the right
M Pointed(V way) {
    way = bones::Unit(way);
    const V arm = bones::Unit(V{-0.30f, -0.62f, -0.62f});
    const V up = bones::Unit((arm - way * bones::Dot(arm, way)) * -1.0f);
    return {{way, up, bones::Cross(way, up)}, {}};
}

BombHands Defuse(float t, const M& ground) {
    constexpr Stand kHeld{{0.018f, -0.088f, 0.385f}, 50, 11};
    BombHands out{};
    out.arms[0] = bones::kSame;
    // the left arm reaches down out of the view and brings the bomb up in its hand, and takes it down again the same way
    constexpr Stand kBelow{{0.045f, -0.60f, 0.36f}, 20, 10}, kReaching{{-0.060f, -0.130f, 0.50f}, 45, 10};
    constexpr float kReached = 0.26f, kPulled = 0.50f, kPull = 0.20f, kRise = 0.71f, kRisen = 1.24f, kLower = 0.36f, kLaid = 0.24f;
    auto between = [](const Stand& a, const Stand& b, float k) { return bones::Between(Standing(a), Standing(b), k); };
    M hand;  // where the bomb is or would be in it
    if (t < kReached) hand = between(kBelow, kReaching, Ease(t / kReached));
    else if (t < kPulled) hand = between(kReaching, kBelow, Ease((t - kReached) / (kPulled - kReached)));
    else hand = between(kBelow, kHeld, Ease((t - kRise) / (kRisen - kRise)) * (1 - Ease((t - kBackFrom) / kLower)));
    const float laid = Ease((t - kBackFrom - kLower) / kLaid);
    out.bomb = t < kRise ? bones::Between(ground, Standing(kBelow), Ease((t - kPulled) / kPull)) : laid > 0 ? bones::Between(Standing(kBelow), ground, laid) : hand;

    struct Point {
        float at;
        M m;
        float open;
    };
    std::array<Point, 4 + 7 * std::size(kWires)> way;
    size_t count = 0;
    M away = Pointed({0.55f, 0.35f, 0.75f});
    away.t = {-0.22f, -0.55f, 0.30f};
    way[count++] = {0, away, 1};
    way[count++] = {0.55f, away, 1};
    float kick = 0;
    for (const Wire& w : kWires) {
        constexpr float kJaws = 0.034f;  // the wire, from the pivot
        M on = Pointed({0.80f, -0.22f, 0.56f});
        on.t = At(out.bomb, w.at) - on.r[0] * kJaws;
        M back = on, cut = on;
        back.t = back.t - on.r[0] * 0.045f + V{-0.004f, 0.006f, 0};
        cut.t = cut.t - on.r[0] * 0.004f;
        for (const Point& p : {Point{-0.95f, back, 1}, {-0.50f, on, 1}, {-0.30f, on, 0.42f}, {-0.06f, on, 0.30f}, {0, on, 0}, {0.16f, cut, 0}, {0.45f, back, 1}})
            way[count++] = {w.cut + p.at, p.m, p.open};
        if (t >= w.cut) kick += std::max(0.0f, 1 - (t - w.cut) / 0.18f);
    }
    way[count++] = {6.75f, away, 0.4f};
    way[count++] = {99, away, 0.4f};
    size_t i = 0;
    while (i + 2 < count && t >= way[i + 1].at) i++;
    const float k = Ease((t - way[i].at) / (way[i + 1].at - way[i].at)), open = std::lerp(way[i].open, way[i + 1].open, k);
    M pliers = bones::Between(way[i].m, way[i + 1].m, k);
    pliers.t = pliers.t + V{-0.003f, 0.004f, -0.002f} * kick;
    out.pliers = {Of(pliers, Turn({0, 0, 1}, open * kOpens / 2)), Of(pliers, Turn({0, 0, 1}, open * kOpens / -2))};
    Place(out, Holding(Between(kShut, kOpen, open), pliers), false);

    Place(out, Holding(kEnd, hand, true), true);
    return out;
}

}  // namespace

game::BombHands game::PoseBombHands(BombAct act, float part, const bones::M& ground) {
    part = std::clamp(part, 0.0f, 1.0f);
    return act == BombAct::Plant ? Plant(part * kPlantTakes) : Defuse(part * kDefuseTakes, ground);
}

int game::BombWiresCut(float part) {
    return int(std::ranges::count_if(kWires, [&](const Wire& w) { return part * kDefuseTakes >= w.cut; }));
}

int game::BombKeysPressed(float part) {
    return int(std::ranges::count_if(kKeys, [&](const Key& k) { return part * kPlantTakes >= k.at; }));
}
