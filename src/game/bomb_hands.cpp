#include "game/bomb_hands.h"
#include "game/play_clock.h"

#include <algorithm>
#include <chrono>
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
// round the bomb's lower stick near its end: the palm under it, the fingers up its back and the thumb over its front
constexpr Grip kEnd{0.0798f, -0.0997f, 0.0481f, -75.4f, 3.7f, -4.8f, 56.0f, 1.9f, 25.9f, 3.8f, 53.3f, 22.9f, 10.3f, 17.8f,
                    51.6f, 5.4f, -1.2f, 6.4f, 51.0f, 6.2f, 8.0f, 12.5f, -53.5f, 73.8f, -45.1f, 3.8f, 59.2f};
// the bomb on the left hand alone: the palm under it, off its end, the thumb up its near side
constexpr Grip kCradle{0.0797f, -0.1200f, 0.0211f, -51.7f, -6.5f, -16.4f, 21.8f, 0.1f, 19.3f, 0.6f, 35.6f, -13.1f, 26.4f, -24.5f,
                      37.0f, -7.2f, 18.9f, 10.8f, 36.2f, 11.9f, 3.7f, 20.4f, 8.2f, 77.2f, 3.7f, 54.6f, -14.6f};
constexpr Grip kOpen{-0.1080f, -0.0649f, -0.0003f, -11.3f, 11.2f, -6.4f, 27.8f, -1.0f, 42.7f, 47.5f, 24.4f, 5.3f, 42.9f, 46.0f,
                     11.7f, 6.6f, 36.3f, 40.2f, 22.3f, 4.1f, 47.2f, 37.8f, -27.0f, 27.9f, -8.8f, 15.4f, -16.5f};
constexpr Grip kShut{-0.1088f, -0.0714f, 0.0351f, -32.7f, 1.5f, -13.4f, 20.0f, -3.0f, 55.9f, 51.2f, 17.0f, -0.7f, 53.0f, 58.6f,
                     13.7f, 6.0f, 45.7f, 67.3f, 13.8f, 13.6f, 48.2f, 40.5f, -3.8f, -6.4f, -22.9f, -12.1f, 46.4f};
constexpr Grip kPoint{0, 0, 0, 0, 0, 0, 70, 0, 85, 50, 72, 0, 85, 50, 75, 2, 80, 45, 14, -2, 22, 14, -22, 46, -40, 34, 42};
// round the Decryptor from behind, the thumb over its keys; and a clip between the thumb and the first finger
constexpr Grip kKeep{0.0739f, -0.0668f, -0.0223f, 4.8f, -7.4f, 69.7f, -2.3f, 9.7f, 69.8f, 38.5f, 19.0f, 4.1f, 50.7f, 35.2f,
                     7.5f, 1.7f, 45.1f, 49.7f, -12.4f, 4.5f, 53.9f, 30.3f, -16.1f, 34.8f, -60.5f, 17.3f, 68.0f};
constexpr Grip kPinch{-0.1005f, 0.0015f, 0.0144f, 121.9f, 20.0f, -78.6f, 40.9f, 10.6f, 77.5f, 33.7f, 29.0f, -0.8f, 85.2f, 31.9f,
                      32.2f, -7.7f, 76.6f, 33.7f, 46.2f, 24.8f, 97.9f, 40.5f, 6.0f, 14.2f, -24.1f, 58.2f, 22.3f};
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
void Place(BombHands& out, const Hand& hand, bool left, V drift = {}, float straight = 0.85f) {
    V elbow = bones::Mix({left ? 0.26f : -0.26f, -0.36f, 0.02f}, hand[0].t - bones::Unit(hand[0].r[2]) * kFore, straight) + drift;
    // with the hands out at the height of the eyes the arm straight behind them ends right before these, which then look
    // through its open sleeve: it comes from below
    constexpr float kBelow = 0.15f;  // of what is ahead, how far under it the elbow stays
    elbow.y = (std::min)(elbow.y, -kBelow - 0.4f * (std::max)(elbow.z, 0.0f));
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

// What is held is never quite still: breath, and the small moves of the arms that hold it
Stand Alive(Stand s, float t, float share) {
    s.at = s.at + V{std::sin(t * 1.9f + 0.4f) * 0.0030f + std::sin(t * 4.7f) * 0.0007f, std::sin(t * 2.4f) * 0.0034f + std::sin(t * 5.3f + 1) * 0.0008f,
                    std::sin(t * 1.5f + 2) * 0.0030f} * share;
    s.tilt += (std::sin(t * 2.1f + 1.3f) * 1.3f + std::sin(t * 5.9f) * 0.3f) * share;
    s.turned += (std::sin(t * 1.7f + 0.8f) * 1.6f + std::sin(t * 4.3f + 2) * 0.4f) * share;
    return s;
}
// fingers shift a little on what they hold, each in its own time
Grip Living(Grip g, float t, float from, float share = 1) {
    for (size_t f = 0; f < kThumb; f++) {
        const float at = from + float(f) * 1.9f;
        g[6 + f * 4] += (std::sin(t * (1.3f + 0.31f * float(f)) + at) * 2.0f + std::sin(t * 3.7f + at * 2) * 0.6f) * share;
        g[8 + f * 4] += std::sin(t * (1.7f + 0.23f * float(f)) + at + 1) * 2.2f * share;
    }
    g[6 + kThumb * 4 + 3] += std::sin(t * 1.6f + from) * 2.4f * share;
    return g;
}
// the elbows are looser than the hands
V Elbow(float t, float from) { return V{std::sin(t * 1.35f + from) * 0.010f, std::sin(t * 1.85f + from * 2) * 0.011f, std::sin(t * 1.15f + from) * 0.007f}; }
// a knock at a time and how it dies away, -1 to 1
float Rings(float since, float beats, float dies) { return since < 0 ? 0 : std::sin(since * beats) * std::exp(-since * dies); }
// as Ease, going a little too far first
float Over(float x) {
    x = std::clamp(x, 0.0f, 1.0f) - 1;
    constexpr float kFar = 1.1f;
    return 1 + x * x * ((kFar + 1) * x + kFar);
}

// ---- the plant ----
struct Key {
    float x, y, at;  // on the bomb's face, and when it is pressed, seconds
};
constexpr Key kKeys[] = {{-0.0142f, -0.0131f, 0.86f}, {-0.0142f, 0.0023f, 1.11f}, {0.0138f, -0.0285f, 1.38f},
                         {0.0138f, -0.0131f, 1.63f}, {-0.0002f, -0.0285f, 1.88f}, {0.0331f, -0.0285f, 2.20f}};
constexpr float kKeyTop = 0.088f;

BombHands Plant(float t, const M* held) {
    constexpr V kBelow{0, -0.55f, 0.34f}, kHeld{0, -0.105f, 0.385f}, kGround{0, -0.62f, 0.52f};
    BombHands out{};
    out.arms[0] = bones::kSame;
    const float up = held ? 1 : Over(t / 0.60f), down = Ease((t - 2.66f) / 0.54f);
    Stand s{bones::Mix(kBelow, kHeld, up), std::lerp(30.0f, 50.0f, up)};
    if (down > 0) s = {bones::Mix(kHeld, kGround, down * down), std::lerp(50.0f, 8.0f, down)};
    float lift = 1, given = 0, aims = 0;
    for (const Key& k : kKeys) {
        lift = std::min(lift, Ease(std::fabs(t - k.at) / 0.11f));
        aims += std::exp(-(t - k.at + 0.17f) * (t - k.at + 0.17f) * 260);  // drawn back before each
        given += std::max(0.0f, 1 - std::fabs(t - k.at) / 0.07f);
    }
    s.at = s.at + V{0, -0.0030f, 0.0022f} * given;  // a press moves it a little, the more on the side of the key
    s.tilt -= 1.1f * given;
    for (const Key& k : kKeys) {
        const float ring = Rings(t - k.at, 24, 9);
        s.at.y -= 0.0022f * ring, s.tilt -= 0.9f * ring, s.turned += k.x * 45 * ring;
    }
    s = Alive(s, t, (held ? 1 : up) * (1 - down));
    out.bomb = Standing(s);
    if (held) out.bomb = bones::Between(*held, out.bomb, Ease(t / 0.40f));

    size_t i = 0;
    while (i + 1 < std::size(kKeys) && t >= kKeys[i + 1].at) i++;
    const Key &a = kKeys[i], &b = kKeys[std::min(i + 1, std::size(kKeys) - 1)];
    const float on = b.at > a.at ? Ease((t - a.at - 0.06f) / (b.at - a.at - 0.12f)) : 0;
    const V tip{std::lerp(a.x, b.x, on), std::lerp(a.y, b.y, on), kKeyTop + 0.013f * lift + 0.006f * std::sin(on * 3.14159f) + 0.004f * aims};
    constexpr V kWay{-0.2997f, 0.6594f, -0.6894f}, kPalm{-0.6317f, -0.6787f, -0.3746f};  // the finger's, and the palm's
    M points{{kPalm, bones::Cross(kWay, kPalm), kWay}, {}};
    // the hand rolls into the way to the next key and dips with each press, about the tip of its finger
    const float going = std::sin(on * 3.14159f), across = std::clamp((b.x - a.x) * 40, -1.0f, 1.0f);
    points = Of(points, Of(Turn({0, 0, 1}, (across * 5.0f + 2) * going + std::sin(t * 2.2f) * 1.2f), Turn({1, 0, 0}, 5.5f * given - 3.5f * aims + 2.5f * going)));
    points.t = tip - bones::Turned(kFingerTip, points);

    // one that was in the hands already: the finger goes to the keys at once
    const float free = Ease(held ? (t - 0.06f) / 0.42f : (t - 0.52f) / 0.28f) * (1 - Ease((t - 2.28f) / 0.34f));
    M wrist = bones::Between(Wrist(kEnd), points, free);
    wrist.t = wrist.t + V{0.03f, -0.02f, 0.05f} * (free * (1 - free) * 4);
    // the other fingers curl a little with each press and loosen after it
    Grip pointing = Living(Between(kEnd, kPoint, free), t, 0.7f);
    for (size_t f : {size_t(0), size_t(1), size_t(2)}) pointing[6 + f * 4] += free * (5 * given - 3 + 2.5f * std::sin(t * 3.1f + float(f)));
    Hand right = Made(pointing, wrist);
    for (M& m : right) m = bones::Then(m, out.bomb);
    // the arm comes after the hand
    const V trails = V{(a.x - b.x) * 0.9f, 0.010f, 0} * (going * free) + V{0, 0.012f, -0.008f} * (given * free);
    Place(out, right, false, Elbow(t, 0.3f) + trails);
    Place(out, Holding(Living(kEnd, t, 2.1f, 0.8f), out.bomb, true), true, Elbow(t, 2.2f));
    return out;
}

// ---- in hand, and thrown ----
constexpr Stand kCarried{{0, -0.150f, 0.365f}, 38}, kUnder{{0, -0.55f, 0.30f}, 20};

// both hands under its ends, the elbows in, as one carries a box
float Now() { return float(std::fmod(std::chrono::duration<double>(game::PlayNow().time_since_epoch()).count(), 1000.0)); }

// The right hand swings it up from the side, turned, a little too high; the left comes after it and takes its end, and
// it gives under that hand and settles.
BombHands Hold(float part) {
    constexpr Stand kBeside{{-0.150f, -0.54f, 0.25f}, 2, -34};
    constexpr float kUp = 0.42f, kJoins = 0.17f, kJoined = 0.44f;  // seconds
    BombHands out{};
    out.arms[0] = bones::kSame;
    const float s = part * game::kHoldTakes, swing = std::clamp(s / kUp, 0.0f, 1.0f);
    const float joins = Ease((s - kJoins) / (kJoined - kJoins)), given = Rings(s - kJoined + 0.05f, 21, 10) * (1 - Ease((part - 0.85f) / 0.15f));
    const float t = Now();
    Stand held = Alive(kCarried, t * 0.8f, 1);
    held.at = held.at + V{0.0025f, -0.0085f, 0.0030f} * given;
    held.tilt += 2.6f * given, held.turned += 2.0f * given;
    out.bomb = bones::Between(Standing(kBeside), Standing(held), Over(swing));
    out.bomb.t = out.bomb.t + V{-0.030f, 0.012f, -0.030f} * (std::sin(swing * 3.14159f));  // round, not straight up
    M left = out.bomb;
    left.t = left.t + V{0.085f, -0.200f, -0.060f} * (1 - joins);
    const V trails = V{-0.020f, -0.045f, 0} * (1 - Ease(swing));  // the elbow comes after the hand
    Place(out, Holding(Living(kEnd, t, 0.7f, 0.7f), out.bomb), false, Elbow(t, 0.3f) + trails);
    Place(out, Holding(Living(Between(kOpen, kEnd, 0.45f + 0.55f * joins), t, 2.1f, 0.7f), left, true), true, Elbow(t, 2.2f));
    return out;
}

// raised, drawn in to the chest, pushed away and let go; the hands go on after it a little, open, and sink
BombHands Throw(float t) {
    constexpr Stand kChest{{0, -0.135f, 0.285f}, 52}, kAway{{0, -0.055f, 0.560f}, 24}, kAfter{{0, -0.075f, 0.600f}, 14}, kSunk{{0, -0.62f, 0.34f}, 20};
    constexpr float kDrawn = 0.17f, kFollows = 0.10f;
    BombHands out{};
    out.arms[0] = bones::kSame;
    auto between = [](const Stand& a, const Stand& b, float k) { return bones::Between(Standing(a), Standing(b), k); };
    const float raised = game::kThrowRaises, let_go = game::kThrowLetsGo, drawn = raised + kDrawn, follows = let_go + kFollows;
    const float now = Now(), calm = 1 - Ease((t - raised) / (kDrawn * 0.7f));  // from how it was held (Hold)
    M hands;
    float open = 0;
    if (t < raised) hands = between(kUnder, kCarried, Ease(t / raised));
    else if (t < drawn) hands = between(Alive(kCarried, now * 0.8f, 1), kChest, Ease((t - raised) / kDrawn));
    else if (t < let_go) {
        const float k = (t - drawn) / (let_go - drawn);
        hands = between(kChest, kAway, k * k * (1.6f - 0.6f * k));  // faster and faster
    } else {
        hands = t < follows ? between(kAway, kAfter, Ease((t - let_go) / kFollows)) : between(kAfter, kSunk, Ease((t - follows) / (game::kThrowTakes - follows)));
        open = Ease((t - let_go + 0.03f) / 0.12f);
    }
    out.bomb = hands;
    out.gone = t >= let_go;
    const Grip grip = Between(kEnd, kOpen, open * 0.55f);
    M left = hands, right = hands;
    left.t = left.t + V{0.045f, 0.01f, 0} * open, right.t = right.t + V{-0.045f, 0.01f, 0} * open;
    Place(out, Holding(Living(grip, now, 0.7f, 0.7f * calm), right), false, Elbow(now, 0.3f) * calm);
    Place(out, Holding(Living(grip, now, 2.1f, 0.7f * calm), left, true), true, Elbow(now, 2.2f) * calm);
    return out;
}

// ---- brought up, and pocketed ----
// The bomb to defuse is gone from the ground as the left hand brings it up from below, as one in hand comes up; once it is
// defused it is brought in to the body. Seconds.
struct Times {
    float up, pockets, gone;
};
constexpr float kComes = 0.18f;  // the weapon has gone down by then
constexpr Times kByHand{0.78f, 9.25f, 9.90f};
constexpr Times kByKit{0.62f, 4.50f, 4.96f};

M Brought(float t, const Times& w, const Stand& held) {
    constexpr Stand kBelow{{0.10f, -0.56f, 0.28f}, 16, 24};
    const float up = std::clamp((t - kComes) / (w.up - kComes), 0.0f, 1.0f);
    M m = bones::Between(Standing(kBelow), Standing(held), Over(up));
    m.t = m.t + V{0.020f, 0.010f, -0.025f} * std::sin(up * 3.14159f);  // round, not straight up
    if (const float in = Ease((t - w.pockets) / (w.gone - w.pockets)); in > 0) {
        // a little up and nearer first, then down along the chest to the left side, on its edge
        constexpr Stand kPocket{{0.10f, -0.62f, 0.10f}, 78, 38};
        m = bones::Between(m, Standing(kPocket), in);
        m.t = m.t + V{0, 0.09f, -0.05f} * std::sin(in * 3.14159f);
    }
    return m;
}

// ---- the defusing ----
struct Wire {
    V at;      // where it is cut, in the bomb's axes
    float cut;  // when
};
constexpr Wire kWires[] = {{{0.102f, -0.0375f, 0.0635f}, game::kWireCutAt[0]}, {{0.102f, -0.0205f, 0.0685f}, game::kWireCutAt[1]}, {{0.102f, 0.004f, 0.0545f}, game::kWireCutAt[2]}};
constexpr float kOpens = 24;  // degrees between the halves

// the pliers along a way, turned about it so that the arm comes from below on the right
M Pointed(V way) {
    way = bones::Unit(way);
    const V arm = bones::Unit(V{-0.30f, -0.62f, -0.62f});
    const V up = bones::Unit((arm - way * bones::Dot(arm, way)) * -1.0f);
    return {{way, up, bones::Cross(way, up)}, {}};
}

// the bomb in the left hand as the right one works on it: it gives to the jaws, tightens before a cut and jumps with it
Stand Worked(Stand s, float t) {
    s = Alive(s, t, 1);
    for (const Wire& w : kWires) {
        const float since = t - w.cut, squeeze = Ease((since + 0.30f) / 0.28f) * (since < 0 ? 1.0f : std::exp(-since * 22));
        const float ring = Rings(since, 27, 8);
        s.at = s.at + V{0.0035f, -0.0018f, 0} * squeeze + V{-0.0045f, 0.0050f, 0.0020f} * ring;
        s.turned -= 1.8f * squeeze - 2.6f * ring;
        s.tilt += 1.2f * ring;
        // turned toward the next wire between the cuts
        s.turned += 2.2f * std::exp(-(since - 0.75f) * (since - 0.75f) * 14);
    }
    return s;
}

BombHands Defuse(float t) {
    constexpr Stand kHeld{{0.022f, -0.080f, 0.390f}, 57, 5};
    BombHands out{};
    out.arms[0] = bones::kSame;
    out.bomb = Brought(t, kByHand, Worked(kHeld, t));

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
        for (const Point& p : {Point{-1.35f, back, 1}, {-0.90f, on, 1}, {-0.65f, on, 0.42f}, {-0.06f, on, 0.30f}, {0, on, 0}, {0.16f, cut, 0}, {0.45f, back, 1}})
            way[count++] = {w.cut + p.at, p.m, p.open};
        if (t >= w.cut) kick += std::max(0.0f, 1 - (t - w.cut) / 0.18f);
    }
    way[count++] = {9.75f, away, 0.4f};
    way[count++] = {99, away, 0.4f};
    auto along = [&](float when, float& open) {
        size_t i = 0;
        while (i + 2 < count && when >= way[i + 1].at) i++;
        const float k = Ease((when - way[i].at) / (way[i + 1].at - way[i].at));
        open = std::lerp(way[i].open, way[i + 1].open, k);
        M m = bones::Between(way[i].m, way[i + 1].m, k);
        // round, not straight, where it goes far
        const float far = std::min(bones::Length(way[i + 1].m.t - way[i].m.t), 0.3f);
        m.t = m.t + V{-0.10f, 0.22f, -0.12f} * (far * k * (1 - k) * 4);
        return m;
    };
    // no stop between one leg of its way and the next
    constexpr float kSoft = 0.075f;
    float open = 1, unused = 0;
    M pliers = along(t, open);
    pliers = bones::Between(pliers, bones::Between(along(t - kSoft, unused), along(t + kSoft, unused), 0.5f), 0.6f);
    const V trails = (along(t - 0.13f, unused).t - pliers.t) * 0.55f;  // the elbow after the hand
    pliers = Of(pliers, Of(Turn({1, 0, 0}, std::sin(t * 2.3f) * 2.4f), Turn({0, 1, 0}, std::sin(t * 1.7f + 1) * 1.3f)));
    pliers.t = pliers.t + V{-0.003f, 0.004f, -0.002f} * kick + V{std::sin(t * 3.7f) * 0.0011f, std::sin(t * 4.9f + 1) * 0.0013f, 0};
    for (const Wire& w : kWires) {  // the effort shakes them until it gives
        const float strain = std::clamp((t - w.cut + 0.60f) / 0.4f, 0.0f, 1.0f) * (t < w.cut ? 1.0f : 0.0f);
        pliers.t = pliers.t + V{std::sin(t * 71), std::cos(t * 83), 0} * (0.0007f * strain);
    }
    out.pliers = {Of(pliers, Turn({0, 0, 1}, open * kOpens / 2)), Of(pliers, Turn({0, 0, 1}, open * kOpens / -2))};
    Place(out, Holding(Living(Between(kShut, kOpen, open), t, 0.7f, 0.5f), pliers), false, Elbow(t, 0.3f) + trails);

    Place(out, Holding(Living(kCradle, t, 2.1f), out.bomb, true), true, Elbow(t, 2.2f));
    return out;
}

// ---- the defusing with a kit ----
// The left hand brings the bomb up. The right one has both the clips, puts one after the other on a wire, and comes back
// with the Decryptor they lead to, which finds the figures one by one.
constexpr Stand kKitHeld{{0.070f, -0.052f, 0.400f}, 61, 2}, kKitBody{{-0.105f, -0.085f, 0.285f}, 70, -4};
constexpr M kClipOn{{{0.6217f, -0.5014f, 0.6017f}, {0.3603f, 0.8652f, 0.3487f}, {-0.6954f, 0, 0.7186f}}, {}};  // before the eyes
constexpr V kClipped[] = {{0.098f, -0.0375f, 0.0635f}, {0.106f, 0.004f, 0.0545f}};  // the wires, in the bomb's axes
constexpr float kClipJaws = 0.008f;
using game::kClipAt, game::kFoundAt;
constexpr float kKitBack = 4.55f, kKitLower = 0.30f;

BombHands DefuseWithKit(float t) {
    constexpr Stand kBodyBelow{{-0.13f, -0.42f, 0.27f}, 25, -14};
    BombHands out{};
    out.arms[0] = bones::kSame;
    auto between = [](const Stand& a, const Stand& b, float k) { return bones::Between(Standing(a), Standing(b), k); };
    float press = 0;
    for (float at : kFoundAt) press += std::max(0.0f, 1 - std::fabs(t - at) / 0.07f);
    Stand held = Alive(kKitHeld, t, 1);
    for (float at : kClipAt) {  // it gives as a clip goes on and swings back
        const float push = Ease((t - at + 0.10f) / 0.10f) * (t < at ? 1.0f : std::exp((at - t) * 14)), ring = Rings(t - at, 25, 9);
        held.at = held.at + V{0.0030f, -0.0024f, 0.0020f} * push - V{0.0016f, -0.0022f, 0} * ring;
        held.turned -= 1.5f * push - 1.4f * ring;
        held.tilt += 0.9f * ring;
    }
    out.bomb = Brought(t, kByKit, held);

    // the clip between the fingers on its way
    struct Point {
        float at;
        M m;
        float open;
    };
    const M on[2] = {game::KitClipOn(0, out.bomb), game::KitClipOn(1, out.bomb)};
    auto back = [](M m, float by) {
        m.t = m.t - m.r[0] * by + V{-0.004f, 0.010f, -0.004f};
        return m;
    };
    M away = kClipOn;
    away.t = {-0.20f, -0.50f, 0.26f};
    const float a = kClipAt[0], b = kClipAt[1];
    const Point way[] = {{0, away, 0}, {0.72f, away, 0}, {a - 0.20f, back(on[0], 0.034f), 0}, {a, on[0], 0}, {a + 0.06f, on[0], 1}, {a + 0.24f, back(on[0], 0.030f), 1},
                         {b - 0.17f, back(on[1], 0.034f), 0}, {b, on[1], 0}, {b + 0.06f, on[1], 1}, {b + 0.20f, back(on[1], 0.030f), 1}, {b + 0.40f, away, 0.5f}, {99, away, 0}};
    auto along = [&](float when, float& open) {
        size_t i = 0;
        while (i + 2 < std::size(way) && when >= way[i + 1].at) i++;
        const float k = Ease((when - way[i].at) / (way[i + 1].at - way[i].at));
        open = std::lerp(way[i].open, way[i + 1].open, k);
        M m = bones::Between(way[i].m, way[i + 1].m, k);
        const float far = std::min(bones::Length(way[i + 1].m.t - way[i].m.t), 0.3f);
        m.t = m.t + V{-0.08f, 0.16f, -0.10f} * (far * k * (1 - k) * 4);
        return m;
    };
    constexpr float kSoft = 0.05f;
    float open = 0, unused = 0;
    const M exact = along(t, open);
    M pinched = bones::Between(exact, bones::Between(along(t - kSoft, unused), along(t + kSoft, unused), 0.5f), 0.45f);
    // the one that waits lies between the next two fingers, and slides forward when the first has gone
    constexpr V kWaits{-0.0037f, -0.0188f, 0.0277f};
    M second = pinched;
    second.t = At(pinched, kWaits * (1 - Ease((t - a - 0.10f) / 0.16f)));
    game::BombHands::Kit& kit = out.kit.emplace();
    // onto the wire, whatever the hand's way has rounded off
    kit.clips[0] = t >= a ? on[0] : bones::Between(pinched, on[0], Ease((t - a + 0.08f) / 0.08f));
    kit.clips[1] = t >= b ? on[1] : bones::Between(second, on[1], Ease((t - b + 0.08f) / 0.08f));

    constexpr float kChanges = kClipAt[1] + 0.40f, kUp = 0.34f;
    Stand body = Alive(kKitBody, t + 5, 1);
    body.at = body.at + V{0, -0.0012f, 0.0010f} * press;
    body.tilt += 0.7f * press;
    kit.body = between(kBodyBelow, body, Over((t - kChanges + 0.10f) / kUp) * (1 - Ease((t - kKitBack) / kKitLower)));
    if (t < kChanges) {
        Grip g = Living(kPinch, t, 0.7f, 0.4f);
        g[18] -= 13 * open, g[25] -= 14 * open;
        const V trails = (along(t - 0.11f, unused).t - pinched.t) * 0.45f;
        Place(out, Holding(g, pinched), false, Elbow(t, 0.3f) + trails, 0.30f);  // the wrist bent, the elbow low
    } else {
        Grip g = Living(kKeep, t, 0.7f, 0.5f);
        g[25] += 9 * press - 5, g[26] += 8 * press - 4;
        g[24] += 5 * std::sin(t * 6.5f) * (1 - press);  // from key to key
        Place(out, Holding(g, kit.body), false, Elbow(t, 0.3f));
    }
    Place(out, Holding(Living(kCradle, t, 2.1f), out.bomb, true), true, Elbow(t, 2.2f));
    return out;
}

}  // namespace

bones::M game::KitClipOn(size_t which, const bones::M& bomb) {
    static const std::array<M, 2> own = [] {
        M held = Standing(kKitHeld), back, m;
        held.t = {};
        bones::Inverse(held, back);
        m = bones::Then(kClipOn, back);
        std::array<M, 2> both{m, m};
        for (size_t i = 0; i < 2; i++) both[i].t = kClipped[i] - m.r[0] * kClipJaws;
        return both;
    }();
    return bones::Then(own[which], bomb);
}

std::array<bones::V, game::kLeadPoints> game::BombLead(size_t which, const bones::M& clip, const bones::M& body) {
    const V from = At(clip, {-0.022f, 0, 0}), to = At(body, {which ? 0.007f : -0.007f, 0.080f, -0.0015f});
    const float h = std::min(0.10f, bones::Length(to - from) * 0.45f + 0.012f);
    const V one = from - bones::Unit(clip.r[0]) * h, two = to + bones::Unit(body.r[1]) * h;
    std::array<V, kLeadPoints> out;
    for (size_t i = 0; i < kLeadPoints; i++) {
        const float u = float(i) / float(kLeadPoints - 1), v = 1 - u;
        out[i] = from * (v * v * v) + one * (3 * u * v * v) + two * (3 * u * u * v) + to * (u * u * u);
    }
    return out;
}

int game::BombFiguresFound(float part) {
    return int(std::ranges::count_if(kFoundAt, [&](float at) { return part * kKitTakes >= at; }));
}

game::BombHands game::PoseBombHands(BombAct act, float part, bool kit, const bones::M* held) {
    part = std::clamp(part, 0.0f, 1.0f);
    if (act == BombAct::Hold) return Hold(part);
    if (act == BombAct::Throw) return Throw(part * kThrowTakes);
    if (act == BombAct::Defuse && kit) return DefuseWithKit(part * kKitTakes);
    return act == BombAct::Plant ? Plant(part * kPlantTakes, held) : Defuse(part * kDefuseTakes);
}

int game::BombWiresCut(float part) {
    return int(std::ranges::count_if(kWires, [&](const Wire& w) { return part * kDefuseTakes >= w.cut; }));
}

int game::BombKeysPressed(float part) {
    return int(std::ranges::count_if(kKeys, [&](const Key& k) { return part * kPlantTakes >= k.at; }));
}

bool game::BombKeyBeeps(float part) {
    constexpr float kLit = 0.13f;
    const float t = part * kPlantTakes;
    return std::ranges::any_of(kKeys, [&](const Key& k) { return t >= k.at && t < k.at + kLit; });
}
