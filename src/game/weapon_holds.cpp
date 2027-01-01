#include "game/weapon_holds.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "game/bones.h"
#include "game/fpsfixes/step.h"
#include "game/gun_look.h"
#include "game/match_poses.h"
#include "game/exploding_arrows.h"
#include "game/pc_guns.h"
#include "game/weapon_models.h"
#include "kernel/memory.h"

namespace {

using bones::M;
using bones::V;
using kernel::R32;

// Everything here is in the space of the right palm, where a gun lies the same way in every pose: its muzzle down the
// first axis, its left down the second, its top up the third. V of a hold is {left, up, ahead}, metres.
constexpr V kAhead{-1, 0, 0}, kLeft{0, -1, 0}, kAbove{0, 0, 1};
V Way(V v) { return kLeft * v.x + kAbove * v.y + kAhead * v.z; }

// of the 73 bones: an arm's, then its hand with a thumb and two fingers of two parts; the next are of the coat
constexpr uint32_t kUpper = 19, kFore = 20, kHand = 21, kFirst = 22, kOthers = 24, kThumb = 26, kLast = 27;
constexpr uint32_t kRightUpper = 31, kRightFore = 32, kRightPalm = 35, kRightThumb = 36, kRightFirst = 38, kRightOthers = 40, kRightLast = 41;

// the left hand's places in the game's own poses: under a rifle's barrel, and round the MP5K's upright grip
constexpr M kUnder{{{-0.338f, 0.856f, 0.392f}, {-0.108f, 0.379f, -0.919f}, {-0.935f, -0.353f, -0.036f}}, {-0.462f, -0.088f, 0.035f}};
constexpr M kUpright{{{-0.836f, 0.537f, 0.110f}, {-0.530f, -0.843f, 0.089f}, {0.141f, 0.016f, 0.990f}}, {-0.146f, -0.058f, -0.023f}};
// its fingers there, in the hand's space
constexpr M kUprightFingers[] = {
    {{{0.992f, -0.129f, 0}, {0.129f, 0.992f, 0.003f}, {0, -0.003f, 1}}, {0.096f, 0.025f, 0.018f}},
    {{{0.392f, -0.920f, -0.002f}, {0.920f, 0.392f, 0.001f}, {0, -0.003f, 1}}, {0.140f, 0.016f, 0.017f}},
    {{{0.674f, -0.732f, 0.096f}, {0.738f, 0.674f, -0.040f}, {-0.036f, 0.098f, 0.995f}}, {0.098f, 0.025f, -0.021f}},
    {{{0.332f, -0.938f, 0.104f}, {0.943f, 0.334f, 0.001f}, {-0.036f, 0.098f, 0.995f}}, {0.127f, -0.008f, -0.019f}},
    {{{0.972f, -0.120f, 0.202f}, {0.118f, 0.993f, 0.022f}, {-0.203f, 0.003f, 0.979f}}, {0.062f, -0.023f, 0.036f}},
    {{{0.901f, -0.060f, -0.430f}, {0.128f, 0.983f, 0.130f}, {0.415f, -0.172f, 0.893f}}, {0.096f, -0.037f, 0.047f}}};
// the thumb's two parts along a barrel, in the hand's space
constexpr V kThumbAlong[] = {{0.75f, -0.3f, 0.59f}, {0.88f, -0.12f, 0.45f}};
// and round an upright grip, closing over the fingertips
constexpr V kThumbRound[] = {{0.97f, -0.12f, 0.2f}, {0.9f, -0.06f, -0.43f}};
constexpr V kLauncherHand{-0.247f, 0.019f, -0.152f};

enum class Left {
    Own,      // where the pose has it
    With,     // as the pose has it to the weapon, which was moved
    Under,    // under the barrel, a rifle's hold
    Upright,  // round a grip that stands down
    Pistol,   // round a second pistol
};
enum class Look { Any, Console, RetroWars };

struct Axes {
    V left, up;
};

struct Hold {
    int first, last;  // records; or a PC or RetroWars gun by its number, from kGun up
    Look look;
    V moved;          // the weapon in the right hand
    float nose_up;    // degrees, about the right hand
    Left left;
    V left_at;        // from that hold's own place
    float bent[2] = {};  // how far the two parts of the right hand's fingers turn towards the palm, degrees: none for as posed
    // where the weapon's own left and up go, for one held another way round
    Axes turned;
    float wrap[2] = {};  // how far the two parts of the left hand's fingers bend round what is in it, degrees
    V raised{};       // the right hand moved, with all it holds
    Axes hand;        // and where its own left and up go
    float size = 1;
    float left_turn = 0;  // the left hand about the upright grip in it, or under a barrel about what is up, to point ahead, degrees
};
constexpr int kGun = 0x100;
constexpr int Gun(int gun) { return kGun + gun; }

Hold g_holds[] = {
    // RetroWars's
    {Gun(4), Gun(4), Look::Any, {0.022f, 0.012f, -0.028f}, 0, Left::Under, {-0.01f, -0.041f, -0.166f}, {}, {}, {50, 92}, {}, {}, 0.92f, 30},  // AK-47
    {Gun(5), Gun(5), Look::Any, {0.022f, 0.015f, -0.02f}, 0, Left::Under, {-0.01f, -0.016f, -0.148f}, {}, {}, {50, 92}, {}, {}, 0.91f, 30},  // M4A1
    {Gun(6), Gun(6), Look::Any, {0.022f, 0.012f, -0.022f}, 0, Left::Under, {-0.01f, -0.031f, -0.17f}, {}, {}, {50, 92}, {}, {}, 0.9f, 30},  // G36C
    {Gun(7), Gun(7), Look::Any, {0.022f, 0.012f, -0.262f}, 0, Left::Under, {-0.01f, -0.034f, -0.15f}, {}, {}, {50, 92}, {}, {}, 1, 30},  // MP5
    {Gun(8), Gun(8), Look::Any, {0, 0.02f, -0.25f}, 0, Left::Upright, {0.005f, -0.004f, 0.039f}, {}, {}, {60, 140}, {0, 0, 0.08f}, {}, 0.78f},  // MP7
    {Gun(9), Gun(9), Look::Any, {0.026f, 0.012f, -0.225f}, 0, Left::Upright, {0.036f, -0.016f, 0.004f}, {}, {}, {60, 140}, {0, 0, 0.12f}, {}, 0.6f},  // TMP9
    {Gun(10), Gun(10), Look::Any, {0.022f, 0.05f, 0.03f}, 0, Left::Under, {-0.01f, -0.066f, -0.065f}, {}, {}, {50, 92}, {-0.02f, 0.03f, -0.05f}, {}, 0.88f, 30},  // Winchester 1300
    {Gun(12), Gun(12), Look::Any, {0.028f, 0.012f, -0.028f}, 0, Left::Under, {0.01f, -0.056f, -0.112f}, {}, {}, {50, 92}, {}, {}, 0.92f, 30},  // M249
    {Gun(13), Gun(13), Look::Any, {0.022f, 0.012f, -0.022f}, 0, Left::Upright, {0.025f, -0.011f, 0.07f}, {}, {}, {60, 140}, {}, {}, 0.91f},  // AUG
    // L85A1: both arms further out, for its butt to be at the shoulder and not through it
    {Gun(14), Gun(14), Look::Any, {0.015f, 0.018f, -0.002f}, 0, Left::Under, {-0.035f, -0.033f, -0.262f}, {}, {}, {50, 92}, {0, -0.045f, 0.078f},
     {}, 0.91f, 30},
    {Gun(15), Gun(15), Look::Any, {0.015f, 0.008f, -0.022f}, 0, Left::Under, {-0.016f, -0.063f, -0.225f}, {}, {}, {50, 92}, {}, {}, 0.91f, 30},  // TAR-21
    {Gun(16), Gun(16), Look::Any, {0.022f, 0.012f, -0.022f}, 0, Left::Under, {-0.01f, 0.001f, -0.1f}, {}, {}, {50, 92}, {}, {}, 0.8f, 30},  // Dragunov
    {Gun(19), Gun(19), Look::Any, {0.03f, 0.055f, -0.04f}, 0, Left::Under, {-0.002f, -0.016f, -0.139f}, {}, {}, {50, 92}, {}, {}, 1, 30},  // XM8
    {Gun(17), Gun(17), Look::Any, {}, 0, Left::Under, {-0.03f, -0.045f, -0.055f}, {}, {}, {50, 92}, {0, 0, -0.05f}, {}, 0.78f, 30},  // AW50F
    // RPG-7: the left hand round its rear grip, so the right arm goes out to the side, past that hand
    {Gun(18), Gun(18), Look::Any, {0.017f, -0.018f, 0.078f}, 0, Left::Upright, {0.057f, 0.011f, -0.236f}, {65, 155},
     {{0.962f, 0.028f, 0.273f}, {0.042f, 0.968f, -0.248f}}, {}, {-0.029f, 0.081f, 0.249f},
     {{0.962f, -0.018f, -0.274f}, {0.028f, 0.999f, 0.032f}}, 1, 30},
    {Gun(3), Gun(3), Look::RetroWars, {0.022f, 0.012f, -0.022f}, 0, Left::Under, {-0.01f, -0.039f, -0.21f}, {}, {}, {50, 92}, {}, {}, 1, 30},  // FAMAS
    {0x34, 0x36, Look::RetroWars, {0.04f, 0, -0.045f}, 0, Left::Own, {}, {40, 105}},        // the three grenades
    // the PC version's
    {Gun(3), Gun(3), Look::Console, {0.022f, 0.012f, -0.242f}, 0, Left::Under, {-0.01f, -0.039f, -0.29f}, {}, {}, {50, 92}, {}, {}, 1, 30},  // FAMAS
    // the console's, and ours in their place
    {0x0D, 0x0D, Look::Any, {}, 0, Left::Pistol, {}},                                       // two Glocks
    {0x16, 0x19, Look::Any, {0.02f, 0.065f, -0.012f}, 0, Left::Under, {-0.012f, -0.009f, -0.091f}, {}, {}, {50, 92}, {}, {}, 0.76f, 30},  // SG 552
    {0x1A, 0x1B, Look::Any, {0.022f, 0.012f, -0.018f}, 0, Left::Under, {-0.01f, -0.034f, -0.137f}, {}, {}, {50, 92}, {}, {}, 1, 30},  // AIMS-20
    {0x1C, 0x1D, Look::Any, {0.025f, 0.015f, -0.035f}, 0, Left::Under, {-0.007f, -0.051f, -0.03f}, {}, {}, {50, 92}, {0, 0, -0.08f}, {}, 0.93f, 30},  // SPAS-12
    {0x1E, 0x23, Look::Any, {}, 0, Left::Under, {-0.03f, -0.045f, -0.13f}, {}, {}, {50, 92}, {}, {}, 0.85f, 30},  // sniper rifles
    {0x24, 0x29, Look::Any, {}, 0, Left::Under, {-0.03f, -0.05f, -0.125f}, {}, {}, {50, 92}, {}, {}, 0.7f, 30},
    {0x11, 0x11, Look::Any, {0.034f, 0.015f, -0.028f}, 0, Left::Under, {0, -0.033f, -0.186f}, {}, {}, {62, 108}, {}, {}, 1, -4},  // Delta Repeater
    {0x32, 0x33, Look::Any, {0.035f, 0.02f, -0.035f}, 0, Left::Under, {-0.02f, -0.055f, -0.07f}, {}, {}, {50, 92}, {0, -0.02f, -0.12f}, {}, 0.82f, 30},  // Phoenix Samurai
    {0x2A, 0x2B, Look::Any, {0.05f, 0.045f, 0.04f}, 0, Left::Upright, {0.04f, 0.01f, 0.264f}, {}, {}, {60, 140}, {0, -0.02f, -0.07f}, {}, 0.7f},  // Milkor MGL
    {0x2C, 0x31, Look::Any, {0, -0.04f, 0}, 12.6f, Left::With, {}},  // the rocket launchers
    {0x34, 0x36, Look::Console, {0.04f, 0, -0.045f}, 0, Left::Own, {}, {40, 105}},          // the three grenades
    {0x37, 0x37, Look::Any, {0.1f, 0, -0.03f}, 0, Left::Own, {}, {20, 45}},                 // remote mine
    {0x3A, 0x3A, Look::Any, {0.093f, -0.017f, 0.146f}, 0, Left::Own, {}, {20, 40}, {{-0.394f, -0.888f, 0.235f}, {-0.702f, 0.126f, -0.701f}}},  // laser tripbomb
    {0x3B, 0x3B, Look::Any, {0.064f, 0.006f, 0.176f}, 0, Left::Own, {}, {20, 40}, {{-0.394f, -0.888f, 0.235f}, {-0.702f, 0.126f, -0.701f}}},  // timed charge
    {0x50, 0x51, Look::Any, {0, 0, -0.09f}, 0, Left::Own, {}, {}, {}, {}, {}, 0.8f},  // the grapple
    {0x52, 0x52, Look::Any, {0.054f, -0.017f, 0.096f}, 0, Left::Own, {}, {60, 130}, {{-0.394f, -0.888f, 0.235f}, {0.593f, -0.441f, -0.673f}}},  // Phoenix Ronin, in its case
};

int WeaponOf(uint32_t object) {
    constexpr uint32_t kInHand = 0x52;
    if (!object) return 0;
    const uint8_t type = kernel::G<uint8_t>(object + bones::kObjectType);
    const uint32_t holder = type == bones::kPlayer || type == bones::kCharacter ? R32(object + bones::kHolder) : 0;
    return holder ? kernel::G<int8_t>(holder + kInHand) : 0;
}

const Hold* HoldOf(uint32_t object) {
    const int weapon = WeaponOf(object);
    if (weapon <= 0) return nullptr;
    const int gun = game::PcGunAt(uint32_t(weapon)), key = gun >= 0 ? kGun + gun : int(game::LikeBow(uint32_t(weapon)));
    for (const Hold& h : g_holds) {
        if (key < h.first || key > h.last) continue;
        if (h.look != Look::Any && (h.look == Look::RetroWars) != game::HasRetroLook(uint32_t(weapon))) continue;
        return &h;
    }
    return nullptr;
}

M Turn(const Axes& a) {
    const V y = Way(a.left) * -1.0f, z = Way(a.up);
    return {{bones::Cross(y, z), y, z}, {}};
}

// the weapon's move, in the palm's space
M Moved(const Hold& h) {
    const float a = h.nose_up * 0.01745329f, c = std::cos(a), s = std::sin(a);
    // about the second axis: ahead goes up
    M m{{{c, 0, -s}, {0, 1, 0}, {s, 0, c}}, Way(h.moved)};
    if (bones::Length(h.turned.up) > 0) {
        m = Turn(h.turned);
        m.t = Way(h.moved);
    }
    if (h.size != 1) {
        const V grip = Way({0, 0, 0.09f});  // stays in the hand
        m = bones::Then(m, {{{h.size, 0, 0}, {0, h.size, 0}, {0, 0, h.size}}, grip * (1 - h.size)});
    }
    return m;
}

bool IsMoved(const Hold& h) { return h.nose_up || h.size != 1 || bones::Length(h.turned.up) > 0 || bones::Length(h.moved) > 0; }

struct Held {
    const Hold* hold = nullptr;
    M palm, second;  // the right palm, and where the second pistol goes
    bool two = false;
    float free = 0;  // how much the left arm is left as posed, of one with two pistols
    uint32_t frame = 0;
};
std::unordered_map<uint32_t, Held> g_held;  // by character, as last posed

// one who dies or is on a ladder has that arm as the game poses it, within a moment
float ArmFree(uint32_t object, const Held& last, uint32_t frame) {
    constexpr uint32_t kBotHealth = 0x90;
    constexpr float kWithin = 0.25f;  // s
    const uint32_t data = R32(object + bones::kObjectData);
    const bool player = kernel::G<uint8_t>(object + bones::kObjectType) == bones::kPlayer;
    const bool dead = !data || kernel::G<float>(data + (player ? bones::kPlayerHealth : kBotHealth)) <= 0;
    const float passed = last.frame ? float(std::min(frame - last.frame, 30u)) * kernel::G<float>(game::kFrameTime) / kWithin : 0;
    return std::clamp(last.free + (dead || game::ClimbsInMatch(object) ? passed : -passed), 0.0f, 1.0f);
}

// a hand's own axes: along its fingers, across them to the first, and out of the back or the palm
M Square(V ahead, V across, V at) {
    ahead = bones::Unit(ahead);
    across = bones::Unit(across - ahead * bones::Dot(across, ahead));
    return {{ahead, across, bones::Cross(ahead, across)}, at};
}

// the fingers of the right hand closed round what it has: each part turned from along the hand towards the palm
void Bend(uint32_t world, const float (&bent)[2], bool trigger) {
    auto bone = [&](uint32_t i) { return world + i * bones::kMatrixSize; };
    const M palm = bones::Load(bone(kRightPalm));
    const V ahead = bones::Unit(palm.r[0] * -1.0f), in = bones::Unit(palm.r[1] * -1.0f);
    auto way = [&](float degrees) { return ahead * std::cos(degrees * 0.01745329f) + in * std::sin(degrees * 0.01745329f); };
    for (uint32_t root : {kRightFirst, kRightOthers}) {
        if (trigger && root == kRightFirst) continue;  // it stays on the trigger
        M a = bones::Load(bone(root)), b = bones::Load(bone(root + 1));
        const M turn = bones::TurnAbout(bones::Unit(b.t - a.t), way(bent[0]), a.t);
        a = bones::Then(a, turn), b = bones::Then(b, turn);
        b = bones::Then(b, bones::TurnAbout(bones::Unit(b.r[0] * -1.0f), way(bent[1]), b.t));
        if (!bones::Finite(a.r[0]) || !bones::Finite(b.r[0]) || !bones::Finite(b.t)) return;
        bones::Store(bone(root), a), bones::Store(bone(root + 1), b);
    }
}

}  // namespace

namespace {

struct Arm {
    uint32_t upper, fore, hand, last;
};
constexpr Arm kLeftArm{kUpper, kFore, kHand, kLast}, kRightArm{kRightUpper, kRightFore, kRightPalm, kRightLast};

// how far a turn goes round an axis, radians; the rest of it bends
float TurnRound(const M& turn, V axis) {
    const V v{turn.r[1].z - turn.r[2].y, turn.r[2].x - turn.r[0].z, turn.r[0].y - turn.r[1].x};
    return 2 * std::atan2(bones::Dot(v, axis), 1 + turn.r[0].x + turn.r[1].y + turn.r[2].z);
}
M TurnedRound(const M& bone, V axis, float angle) {
    const V other = std::abs(axis.y) < 0.9f ? V{0, 1, 0} : V{1, 0, 0};
    const V from = bones::Unit(bones::Cross(axis, other)), side = bones::Cross(axis, from);
    return bones::Then(bone, bones::TurnAbout(from, bones::Unit(from * std::cos(angle) + side * std::sin(angle)), bone.t));
}

// settled: how far the forearm rolls to where its skin meets the hand's smoothly. The game's own two-handed poses leave
// the left one a quarter turn short of it, and the wrist wrung.
bool MoveHand(uint32_t world, const Arm& arm, const M& moved, float settled = 0) {
    auto bone = [&](uint32_t i) { return world + i * bones::kMatrixSize; };
    M upper = bones::Load(bone(arm.upper)), fore = bones::Load(bone(arm.fore));
    const V shoulder = upper.t, elbow = fore.t, wrist = bones::Load(bone(arm.hand)).t;
    const V to = bones::Turned(wrist, moved) + moved.t, way = to - shoulder;
    const float a = bones::Length(elbow - shoulder), b = bones::Length(wrist - elbow), reach = bones::Length(way);
    if (!(a > 0.01f && b > 0.01f && reach > std::abs(a - b) && reach < a + b)) return false;
    // the elbow stays on the side it is on, which is down for one nearly straight
    const V line = bones::Unit(way);
    V side = (elbow - shoulder) - line * bones::Dot(elbow - shoulder, line) - bones::kUp * 0.05f;
    side = bones::Unit(side - line * bones::Dot(side, line));
    const float along = (a * a - b * b + reach * reach) / (2 * reach);
    const V bent = shoulder + line * along + side * std::sqrt((std::max)(a * a - along * along, 0.0f));
    upper = bones::Then(upper, bones::TurnAbout(bones::Unit(elbow - shoulder), bones::Unit(bent - shoulder), shoulder));
    const M swung = bones::TurnAbout(bones::Unit(wrist - elbow), bones::Unit(to - bent), elbow);
    fore = bones::Then(fore, swung);
    fore.t = bent;
    // what the hand turns round the forearm goes up the arm, or its skin is wrung thin at the wrist
    M back;
    if (bones::Inverse(swung, back)) {
        constexpr float kOfFore = 0.65f, kOfUpper = 0.3f;
        const float round = TurnRound(bones::Then(back, moved), bones::Unit(to - bent));
        float roll = round * kOfFore;
        if (M out; settled > 0 && bones::Inverse(fore, out)) {
            constexpr float kSmooth = -1.05f, kTurn = 6.2831853f;  // radians, the hand's round the forearm as seen from it
            const float off = TurnRound(bones::Then(bones::Then(bones::Load(bone(arm.hand)), moved), out), {1, 0, 0}) - kSmooth;
            roll = std::lerp(roll, off - kTurn * std::round(off / kTurn), settled);
        }
        fore = TurnedRound(fore, bones::Unit(to - bent), roll);
        upper = TurnedRound(upper, bones::Unit(bent - shoulder), round * kOfUpper);
    }
    if (!bones::Finite(upper.r[0]) || !bones::Finite(fore.r[0]) || !bones::Finite(bent)) return false;
    bones::Store(bone(arm.upper), upper), bones::Store(bone(arm.fore), fore);
    for (uint32_t i = arm.hand; i <= arm.last; i++) bones::Store(bone(i), bones::Then(bones::Load(bone(i)), moved));
    return true;
}

// how much nearer a hand has to be along a barrel for the left arm to reach it: some have shorter arms
float TooFar(uint32_t world, V to, V ahead) {
    auto at = [&](uint32_t i) { return bones::Load(world + i * bones::kMatrixSize).t; };
    const V shoulder = at(kUpper), elbow = at(kFore);
    const float most = (bones::Length(elbow - shoulder) + bones::Length(at(kHand) - elbow)) * 0.97f;
    constexpr float kStep = 0.01f, kMost = 0.3f;
    float back = 0;
    while (back < kMost && bones::Length(to - ahead * back - shoulder) > most) back += kStep;
    return back < kMost ? back : 0;
}

// The left hand's fingers closed round what lies in it: each part bent towards the palm by its own angle, in the hand's
// own space, so that they never turn sideways. The thumb lies along a barrel, on the near side,
// or closes round an upright grip.
void Close(uint32_t world, const M& hand, const float (&bent)[2], bool along, float part) {
    auto put = [&](uint32_t i, const M& in_hand) {
        const uint32_t at = world + i * bones::kMatrixSize;
        const M wanted = bones::Then(in_hand, hand);
        if (bones::Finite(wanted.r[0]) && bones::Finite(wanted.t)) bones::Store(at, bones::Between(bones::Load(at), wanted, part));
    };
    auto bend = [](float degrees, V at) {
        const float a = degrees * 0.01745329f, c = std::cos(a), s = std::sin(a);
        return M{{{c, -s, 0}, {s, c, 0}, {0, 0, 1}}, at};
    };
    for (uint32_t root : {kFirst, kOthers}) {
        const V from = kUprightFingers[root - kFirst].t;
        const float length = bones::Length(kUprightFingers[root - kFirst + 1].t - from);
        const M first = bend(bent[0], from);
        put(root, first), put(root + 1, bend(bent[1], from + first.r[0] * length));
    }
    M thumb = kUprightFingers[kThumb - kFirst], tip = kUprightFingers[kThumb - kFirst + 1];
    const V(&ways)[2] = along ? kThumbAlong : kThumbRound;
    const V from = thumb.t, end = tip.t;
    thumb = bones::Then(thumb, bones::TurnAbout(bones::Unit(thumb.r[0]), bones::Unit(ways[0]), from));
    tip = thumb;
    tip.t = from + thumb.r[0] * bones::Length(end - from);
    tip = bones::Then(tip, bones::TurnAbout(bones::Unit(tip.r[0]), bones::Unit(ways[1]), tip.t));
    put(kThumb, thumb), put(kThumb + 1, tip);
}

}  // namespace

bool game::MoveLeftHand(uint32_t instance, const M& moved, float part) {
    return MoveHand(R32(instance + bones::kWorld), kLeftArm, moved, part);
}

bool game::HasHold(uint32_t object) {
    if (HoldOf(object)) return true;
    g_held.erase(object);
    return false;
}

void game::ForgetHold(uint32_t object) { g_held.erase(object); }

void game::HoldWeapon(uint32_t object, uint32_t instance) {
    const uint32_t world = R32(instance + bones::kWorld);
    const Hold* const h = HoldOf(object);
    if (!world || !h) return;
    auto bone = [&](uint32_t i) { return world + i * bones::kMatrixSize; };
    M palm = bones::Load(bone(kRightPalm)), back, from_hand;
    const M hand = bones::Load(bone(kHand));
    if (!bones::Inverse(palm, back) || !bones::Inverse(hand, from_hand)) return;
    if (g_held.size() > 64) g_held.clear();
    Held& held = g_held[object];
    const uint32_t frame = R32(game::kFrameCount);
    const float arm_free = h->left == Left::Pistol ? ArmFree(object, held, frame) : 0;
    held = {h, palm};
    held.free = arm_free, held.frame = frame;
    if (h->bent[1]) Bend(world, h->bent, h->left != Left::Own);
    if (h->left == Left::Own) return;

    // The left hand goes to the weapon while it is about where the game's pose has it, and is left alone the more it
    // is busy elsewhere: with a magazine, or on a ladder.
    M now = bones::Then(hand, back);
    constexpr float kNear = 0.14f, kFar = 0.32f;
    const V launcher_away = now.t - kLauncherHand;
    float away = bones::Length(now.t - (h->left == Left::With ? kLauncherHand : kUnder.t));
    if (h->left == Left::Upright && bones::Length(h->hand.up) > 0) away = bones::Length(launcher_away);  // the RPG-7's pose is a launcher's
    float part = h->left == Left::Pistol ? 1 - arm_free : 1 - std::clamp((away - kNear) / (kFar - kNear), 0.0f, 1.0f);
    if (!(part > 0) && h->left != Left::Pistol) return;  // also bones that are not numbers
    part = part * part * (3 - 2 * part);

    // the right hand first, and all that was told by it again
    M by{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, bones::Turned(Way(h->raised) * part, {{palm.r[0], palm.r[1], palm.r[2]}, {}})};
    if (h->left == Left::Pistol) {
        // both pistols upright: the game's pose leans them half over, as it does one
        const V ahead = bones::Unit(palm.r[0] * -1.0f), up = bones::kUp - ahead * bones::Dot(bones::kUp, ahead);
        constexpr float kLevel = 0.5f;  // an arm that hangs is left alone
        if (bones::Length(up) > kLevel) by = bones::Between(bones::kSame, bones::TurnAbout(bones::Unit(palm.r[2]), bones::Unit(up), palm.t), part);
    }
    if (bones::Length(h->hand.up) > 0) {
        const M to_hand = bones::Then(bones::Then(back, bones::Between({{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, {}}, Turn(h->hand), part)), palm);
        by = {{to_hand.r[0], to_hand.r[1], to_hand.r[2]}, to_hand.t + by.t};
    }
    if ((h->left == Left::Pistol || bones::Length(h->raised) > 0) && MoveHand(world, kRightArm, by)) {
        palm = bones::Load(bone(kRightPalm));
        if (!bones::Inverse(palm, back)) return;
        now = bones::Then(hand, back);
        held.palm = palm;
    }

    M to = now;
    if (h->left == Left::With) to = bones::Then(now, Moved(*h));
    if (h->left == Left::Under || h->left == Left::Upright) {
        to = h->left == Left::Under ? kUnder : kUpright;
        if (h->left_turn) {
            const V grip = to.t + to.r[0] * 0.1f - to.r[1] * 0.02f;  // the middle of the closed hand
            const float a = h->left_turn * 0.01745329f;
            const V from = h->left == Left::Under ? kLeft * -1.0f : kAhead, side = h->left == Left::Under ? kAhead : kLeft * -1.0f;
            to = bones::Then(to, bones::TurnAbout(from, bones::Unit(from * std::cos(a) + side * std::sin(a)), grip));
        }
        to.t = to.t + Way(h->left_at);
        if (h->left == Left::Under) to.t = to.t + kAhead * -TooFar(world, bones::Then(to, palm).t, bones::Turned(kAhead, palm));
    }
    if (h->left == Left::Pistol) {
        // as the right hand has its own, seen in a mirror between the two
        constexpr float kBetween = 0.27f;
        auto in_palm = [&](uint32_t i) { return bones::Then(bones::Load(bone(i)), back).t; };
        const V first = in_palm(kRightFirst), others = in_palm(kRightOthers);
        const V l_hand = now.t, beside = kLeft * kBetween, l_first = in_palm(kFirst), l_others = in_palm(kOthers);
        M own = Square((l_first + l_others) * 0.5f - l_hand, l_first - l_others, l_hand), from_own;
        auto mirrored = [](V v) { return V{v.x, -v.y, v.z}; };
        const M wanted = Square(mirrored((first + others) * 0.5f), mirrored(first - others), beside);
        if (!bones::Inverse(own, from_own)) return;
        to = bones::Then(now, bones::Then(from_own, wanted));
    }
    if (!MoveLeftHand(instance, bones::Then(from_hand, bones::Then(bones::Between(now, to, part), palm)), part)) return;
    const M placed = bones::Load(bone(kHand));
    if (h->wrap[1]) Close(world, placed, h->wrap, h->left == Left::Under, part);
    if (h->left == Left::Upright && !h->wrap[1])
        for (uint32_t i = kFirst; i <= kLast; i++) {
            const M is = bones::Load(bone(i)), wanted = bones::Then(kUprightFingers[i - kFirst], placed);
            bones::Store(bone(i), bones::Between(is, wanted, part));
        }
    if (h->left == Left::Pistol) {
        // the pistol lies in that hand as in the right one, wherever the hand is
        M from_to;
        if (!bones::Inverse(to, from_to)) return;
        held.second = bones::Then(bones::Then({{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, to.t}, from_to), placed);
        // the right hand's fingers, mirrored: a part's own first axis points the other way in this hand
        const uint32_t pairs[][2] = {{kFirst, kRightFirst}, {kOthers, kRightOthers}, {kThumb, kRightThumb}};
        for (const auto& [l, r] : pairs)
            for (uint32_t i = 0; i < 2; i++) {
                const M right = bones::Then(bones::Load(bone(r + i)), back);
                M is = bones::Load(bone(l + i));
                auto mirrored = [&](V v) { return bones::Turned({v.x, -v.y, v.z}, held.second); };
                const V at = mirrored(right.t) + placed.t;
                const M turn = bones::TurnAbout(bones::Unit(is.r[0]), bones::Unit(mirrored(right.r[0] * -1.0f)), is.t);
                is = bones::Then(is, turn);
                is.t = at;
                if (bones::Finite(is.r[0]) && bones::Finite(at)) bones::Store(bone(l + i), is);
            }
        held.two = true;
    }
}

namespace {

// whoever is being drawn has a weapon by its right hand; null for anything else, a weapon on the ground too
const Held* HeldAt(uint32_t item, uint32_t matrix, M& in_palm) {
    if (!item || !matrix || game::DrawingOwnGun()) return nullptr;
    const auto held = g_held.find(game::DrawnObject());
    M back;
    if (held == g_held.end() || !bones::Inverse(held->second.palm, back)) return nullptr;
    constexpr float kInReach = 0.7f;
    in_palm = bones::Then(bones::Load(matrix), back);
    return bones::Length(in_palm.t) < kInReach ? &held->second : nullptr;
}

uint32_t Kept(const M& m) {
    constexpr uint32_t kRing = 64;
    static const uint32_t ring = mem::AllocSystem(0x40 * kRing);
    static uint32_t next = 0;
    const uint32_t out = ring + (next++ % kRing) * 0x40;
    bones::Store(out, m);
    return out;
}

}  // namespace

uint32_t game::HeldMatrix(uint32_t item, uint32_t matrix) {
    M m;
    const Held* const held = HeldAt(item, matrix, m);
    if (!held || !IsMoved(*held->hold)) return matrix;
    return Kept(bones::Then(bones::Then(m, Moved(*held->hold)), held->palm));
}

void game::MoveMuzzle(uint32_t object, uint32_t point, uint32_t position, uint32_t matrix) {
    constexpr uint32_t kLastOfOwnGun = 4;  // the points of a gun in first person
    if (point <= kLastOfOwnGun || !position || g_held.empty()) return;
    const auto held = g_held.find(object);
    M back;
    if (held == g_held.end() || !IsMoved(*held->second.hold) || !bones::Inverse(held->second.palm, back)) return;
    // ahead of the right hand, above it and not on the left hand's side
    constexpr float kFrom = 0.2f, kTo = 1.5f, kLeftHand = 0.05f, kLow = 0.02f, kHigh = 0.25f;
    const V at = bones::Turned(kernel::G<V>(position), back) + back.t;
    const float ahead = bones::Dot(at, kAhead), left = bones::Dot(at, kLeft), up = bones::Dot(at, kAbove);
    if (!(ahead > kFrom && ahead < kTo && left < kLeftHand && left > -kHigh && up > kLow && up < kHigh)) return;
    const V to = bones::Turned(bones::Turned(at, Moved(*held->second.hold)) + Moved(*held->second.hold).t, held->second.palm) + held->second.palm.t;
    kernel::G<V>(position) = to;
    constexpr uint32_t kPlace = 0x30;
    if (matrix) kernel::G<V>(matrix + kPlace) = to;
}

uint32_t game::SecondPistol(uint32_t item, uint32_t matrix) {
    M m;
    const Held* const held = HeldAt(item, matrix, m);
    if (!held || !held->two) return 0;
    m.t.y = -m.t.y;
    return Kept(bones::Then(m, held->second));
}
