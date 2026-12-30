// How the others in a match look as they move. The game made its characters' animations for guards: they run as soon as
// they go, and have none for a jump or for a shot fired on the move. A person seen by the other half of a split screen
// (object type 3) has its own small set, a computer player and another PC's player (type 2) the guards'.
//  - The first kWalksFor of a run, and of each new way one goes, show the walk, which then fades into the run; backwards
//    it stays the walk, and so it does while one fires: the run holds the gun low. Who stops, stands at once: the game plays a step to its end first. For type 2 the run's place in the game's
//    table of animations (0x169338) holds the walk's while its actions are updated; for type 3 the table its steps are
//    mixed from (0x18BB0) is changed for one that ends in the run, as the game's ends in the walk.
//  - The rest is posed on the finished bones (0xDD290): while one fires on the move its upper body takes the way it
//    stands with that gun, learned from the characters as they stand, and in the air the legs are drawn up.
//  - A round leaves from its shooter's eyes, higher than the head of the figure the others see. It still does, and hits
//    what it hit, but to them it is drawn from the gun, meeting its true way further on.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <utility>

#include "common/save_keep.h"
#include "game/bones.h"
#include "game/fpsfixes/step.h"
#include "game/lan_match.h"
#include "game/match_poses.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using namespace bones;
using kernel::W32;

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kInHand = 0x52, kOnGround = 0x50;  // in what kHolder has: a byte, a bit of flags
constexpr uint32_t kWeapons = 0x18CFA0, kWeaponSize = 0x10C, kHoldColumn = 0x84;
constexpr float kPi = 3.14159265f;

// a type 2's data
constexpr uint32_t kColumn = 0xBE, kSteps = 0x42C, kFading = 0x434, kAction = 0x466;
constexpr uint32_t kFlags = 0x46C, kAnimation = 0x478, kPlayRate = 0x48C;
constexpr uint32_t kOnStart = 0x440, kOnEnd = 0x444;  // called as the action goes
constexpr uint32_t kLayerRate = 0x94;
constexpr uint16_t kStand = 0x0A, kWalk = 0x08, kRun = 0x1E, kSprint = 0x1F;
// a type 3's
constexpr uint32_t kPitch = 0x838, kPostureWord = 0xD2;

constexpr uint32_t kAnimations = 0x169338, kColumns = 0x1B, kAnimationIds = 0x6000000;
constexpr uint32_t kWalkRow = 0x2D, kRunRow = 0xDC, kSprintRow = 0xE8;
uint32_t Entry(uint32_t row, uint32_t column) { return kAnimations + (row * kColumns + column) * 4; }

constexpr float kWalksFor = 1.0f;  // seconds from setting off, or from turning another way
constexpr float kGoes = 0.7f, kStops = 0.35f;  // m/s
constexpr uint32_t kToRun = 14, kToWalk = 7;   // frames of the fade
constexpr float kFiresFor = 1.0f;              // seconds after a shot that one still walks with the gun up

constexpr uint32_t kLegs[2][4] = {{49, 50, 51, 52}, {53, 54, 55, 56}};  // thigh, shin, foot, toes
constexpr uint32_t kHead = 5;

struct Mover {
    V at;
    float speed = 0;     // over the ground, smoothed (m/s)
    float up = 0, pull = 0;  // its speed upward, and how fast that changes
    float going = 0;     // seconds since it set off, 0 while it stands
    float still = 0;     // and since it stood
    float ahead = 0, aside = 0;  // the way it goes for where it faces, smoothed (m/s)
    float way = 0;       // and the one it has kept to since it set off, radians
    bool backwards = false;
    float air = 0, aims = 0;  // how much of the jump's and the aim's pose it has
    float in_air = 0;    // seconds
    bool off_ground = false, climbs = false;
    float fired = 9;     // seconds since its last shot
    float kick = 0;
    uint32_t frame = 0;
};
std::unordered_map<uint32_t, Mover> g_movers;  // by object

// how one stands with a weapon: each bone's axes along (aside, up, ahead) of where it faces
struct Stance {
    std::array<M, kBones> bones;
    bool known = false;
};
std::array<Stance, 0x80> g_stances;  // by weapon

struct Round {
    V from, by;  // where it was made, and from there to the muzzle
    uint32_t shooter = 0, frame = 0;
    bool placed = false, bullet = false;
};
std::unordered_map<uint32_t, Round> g_rounds;  // by object
save::Keep g_keep{g_movers, g_rounds};

bool InMatch() { return R32(kMultiplayer) != 0; }

uint32_t Data(uint32_t object) { return R32(object + kObjectData); }

bool Alive(uint32_t object) {
    const uint8_t type = G<uint8_t>(object + kObjectType);
    const uint32_t data = Data(object);
    if (!data || !R32(object + kHolder)) return false;
    if (type == kPlayer) return G<float>(data + kPlayerHealth) > 0;
    return type == kCharacter && G<float>(data + kHealth) > 0;
}

uint32_t Weapon(uint32_t object) { return G<uint8_t>(R32(object + kHolder) + kInHand); }

// where one is and how it goes, once a frame
Mover& Seen(uint32_t object) {
    constexpr float kSettle = 0.09f, kFar = 3;  // metres a frame: put somewhere else
    constexpr uint32_t kAway = 30, kForgotten = 3000;
    Mover& m = g_movers[object];
    const uint32_t frame = R32(game::kFrameCount);
    if (m.frame == frame) return m;
    const V at = G<V>(object + kPosition);
    const float seconds = std::clamp(G<float>(game::kFrameTime), 0.0f, 0.1f);
    const V went = at - m.at;
    if (!m.frame || frame < m.frame || frame - m.frame > kAway || Length(went) > kFar || seconds <= 0) {
        if (seconds > 0) m = {};
        m.at = at, m.frame = frame;
        return m;
    }
    const float share = 1 - std::exp(-seconds / kSettle);
    m.speed += (std::hypot(went.x, went.z) / seconds - m.speed) * share;
    const float up = m.up;
    m.up += (went.y / seconds - m.up) * share;
    m.pull += ((m.up - up) / seconds - m.pull) * share;
    const float yaw = G<float>(object + kYaw), c = std::cos(yaw), s = std::sin(yaw);
    m.ahead += ((went.x * s + went.z * c) / seconds - m.ahead) * share;
    m.aside += ((went.x * c - went.z * s) / seconds - m.aside) * share;
    if (m.speed > kGoes || (m.going > 0 && m.speed > kStops)) {
        constexpr float kOtherWay = 0.9f, kFollows = 1.5f, kTurnsBack = 1.9f, kStaysBack = 1.6f;  // radians, a second, radians
        const float now = std::atan2(m.aside, m.ahead), off = std::remainder(now - m.way, 2 * kPi);
        if (m.going <= 0 || std::abs(off) > kOtherWay) m.going = 0, m.way = now;
        else m.way = std::remainder(m.way + off * std::min(seconds * kFollows, 1.0f), 2 * kPi);
        m.backwards = std::abs(now) > (m.backwards ? kStaysBack : kTurnsBack);
        m.going += seconds, m.still = 0;
    }
    else m.going = 0, m.backwards = false, m.still += seconds;
    m.fired += seconds;
    m.kick *= std::exp(-seconds * 11);
    m.at = at, m.frame = frame;
    if (frame % kForgotten == 0) std::erase_if(g_movers, [&](const auto& e) { return frame - e.second.frame > kForgotten; });
    return m;
}

// how far up it looks, radians
float Up(uint32_t object) {
    constexpr uint32_t kTarget = 0x148;
    constexpr float kMost = 0.9f;
    const uint32_t data = Data(object);
    float up = 0;
    if (G<uint8_t>(object + kObjectType) == kPlayer) {
        up = G<float>(data + kPitch) * kPi / 2;
    } else if (game::LanPuppet(object)) {
        up = game::LanLean(object);
    } else if (const uint32_t target = R32(data + kTarget)) {
        const V way = G<V>(target + kPosition) - G<V>(object + kPosition);
        up = std::atan2(way.y, std::max(std::hypot(way.x, way.z), 0.5f));
    }
    return std::isfinite(up) ? std::clamp(up, -kMost, kMost) : 0;
}

struct Frame {
    V aside, up, ahead;
    V World(V v) const { return aside * v.x + up * v.y + ahead * v.z; }
    V Own(V v) const { return {Dot(v, aside), Dot(v, up), Dot(v, ahead)}; }
};

Frame Facing(uint32_t object, float pitch) {
    const float yaw = G<float>(object + kYaw);
    const V ahead{std::sin(yaw), 0, std::cos(yaw)}, aside{std::cos(yaw), 0, -std::sin(yaw)};
    return {aside, kUp * std::cos(pitch) - ahead * std::sin(pitch), ahead * std::cos(pitch) + kUp * std::sin(pitch)};
}

// one that stands, level and still, shows how its weapon is held
void Learn(uint32_t object, const Mover& m, uint32_t world) {
    constexpr float kSettled = 0.6f, kLevel = 0.12f;
    if (m.still < kSettled || m.off_ground || m.kick > 0.02f || m.air > 0.01f || std::abs(Up(object)) > kLevel) return;
    const uint32_t data = Data(object), weapon = Weapon(object);
    if (weapon >= g_stances.size()) return;
    if (G<uint8_t>(object + kObjectType) == kPlayer) {
        if (G<uint16_t>(object + kPostureWord)) return;
    } else if (G<uint16_t>(data + kAction) != kStand || R32(data + kFading) || game::LanCrouch(object) > 0.05f) {
        return;
    }
    Stance& s = g_stances[weapon];
    if (s.known && R32(game::kFrameCount) % 64) return;
    const Frame f = Facing(object, 0);
    for (uint32_t i = 0; i < kBones; i++) {
        const M b = Load(world + i * kMatrixSize);
        for (int r = 0; r < 3; r++) s.bones[i].r[r] = f.Own(b.r[r]);
        if (!Finite(b.r[0]) || !Finite(b.t)) return;
    }
    s.known = true;
}

const Stance* StanceOf(uint32_t weapon) {
    if (weapon < g_stances.size() && g_stances[weapon].known) return &g_stances[weapon];
    auto hold = [](uint32_t w) { return G<uint8_t>(kWeapons + w * kWeaponSize + kHoldColumn); };
    for (uint32_t w = 1; w < g_stances.size() && hold(weapon); w++)
        if (g_stances[w].known && hold(w) == hold(weapon)) return &g_stances[w];
    return nullptr;
}

// off the ground by a jump or a fall, not on a ladder, a rope or a flight of stairs
void Airborne(X86Context& ctx, uint32_t object, Mover& m, uint32_t world, float seconds) {
    constexpr float kRises = 1.0f, kFalls = -1.8f, kClear = 0.34f, kLands = 0.2f, kReach = 4;
    constexpr float kSteady = 3, kSteadyFor = 0.45f;  // m/s2: a jump's speed changes faster than that
    const bool may = m.off_ground || m.climbs || m.up > kRises || m.up < kFalls;
    bool off = false;
    if (may) {
        const float low = std::min(G<V>(world + kLegs[0][2] * kMatrixSize + 0x30).y, G<V>(world + kLegs[1][2] * kMatrixSize + 0x30).y);
        const Hit floor = Ray(ctx, object, G<V>(object + kPosition), G<V>(object + kPosition) - kUp * kReach);
        off = !floor.met || low - floor.at.y > (m.off_ground ? kLands : kClear);
    }
    if (G<uint8_t>(object + kObjectType) == kPlayer) {
        const uint16_t posture = G<uint16_t>(object + kPostureWord);
        off = off && (!posture || posture == 4) && !(G<uint8_t>(R32(object + kHolder) + kOnGround) & 8);
    }
    m.in_air = off ? m.in_air + seconds : 0;
    if (!off) m.climbs = false;
    if (off && m.in_air > kSteadyFor && std::abs(m.pull) < kSteady) m.climbs = true;
    m.off_ground = off && !m.climbs;
}

float Toward(float now, float to, float a_second, float seconds) { return now + (to - now) * (1 - std::exp(-a_second * seconds)); }

}  // namespace

namespace game {

bool ClimbsInMatch(uint32_t object) {
    const auto found = g_movers.find(object);
    return found != g_movers.end() && found->second.climbs;
}

bool PosedInMatch(uint32_t object) {
    const uint8_t type = object && InMatch() ? G<uint8_t>(object + kObjectType) : 0;
    return (type == kCharacter || type == kPlayer) && Alive(object);
}

void PoseInMatch(X86Context& ctx, uint32_t object, uint32_t instance, uint32_t parents) {
    if (!PosedInMatch(object)) return;
    constexpr float kGunUp = 14, kGunDown = 5, kIntoJump = 13, kOutOfJump = 11;
    constexpr float kKick = 0.07f, kNone = 0.004f;
    const uint32_t world = R32(instance + kWorld);
    Mover& m = Seen(object);
    const float seconds = FrameSeconds();
    Airborne(ctx, object, m, world, seconds);
    const uint32_t weapon = Weapon(object);
    const bool moving = m.going > 0 || m.off_ground || m.air > 0.1f;
    m.aims = Toward(m.aims, moving && m.fired < kFiresFor ? 1.0f : 0.0f, m.fired < kFiresFor && moving ? kGunUp : kGunDown, seconds);
    m.air = Toward(m.air, m.off_ground ? 1.0f : 0.0f, m.off_ground ? kIntoJump : kOutOfJump, seconds);
    Learn(object, m, world);
    if (m.aims + m.air + m.kick < kNone) return;

    const Stance* stance = StanceOf(weapon);
    const float upper_share = stance ? std::max(m.aims, m.air) : 0, lower_share = stance ? m.air : 0;
    uint32_t waist = kHead;
    for (uint32_t i = 0; i < kBones && Parent(parents, waist) != 0; i++) {
        waist = Parent(parents, waist);
        if (waist >= kBones) return;
    }
    const float up = Up(object);
    const Frame level = Facing(object, 0), aimed = Facing(object, up);
    // up: the front leg high and the other trailing; down: both reaching for the ground
    const float rising = std::clamp(m.up / 3, -1.0f, 1.0f) * 0.5f + 0.5f;
    const float thigh[2] = {std::lerp(0.25f, 0.55f, rising) * m.air, std::lerp(0.45f, 1.05f, rising) * m.air};
    const float knee[2] = {std::lerp(0.65f, 1.35f, rising) * m.air, std::lerp(0.55f, 1.25f, rising) * m.air};
    auto swing = [&](float by) {  // about the side axis, a leg going forward and up
        return TurnAbout(kUp * -1.0f, kUp * -std::cos(by) + level.ahead * std::sin(by), {});
    };
    const M kicked = TurnAbout(level.ahead, level.ahead * std::cos(m.kick * kKick) + kUp * std::sin(m.kick * kKick), {});

    M was[kBones], now[kBones];
    enum Part : uint8_t { kLower, kUpper };
    Part part[kBones];
    for (uint32_t i = 0; i < kBones; i++) {
        was[i] = now[i] = Load(world + i * kMatrixSize);
        const uint32_t parent = Parent(parents, i);
        part[i] = i == waist || (i && parent < i && part[parent] == kUpper) ? kUpper : kLower;
    }
    for (uint32_t i = 0; i < kBones; i++) {
        const uint32_t parent = Parent(parents, i);
        const float share = part[i] == kUpper ? upper_share : lower_share;
        M m2 = was[i];
        M away;
        if (share > 0 && Inverse(was[i], away)) {  // some figures have bones of no size
            const Frame& f = part[i] == kUpper && i != waist ? aimed : level;
            M to;
            for (int r = 0; r < 3; r++) to.r[r] = f.World(stance->bones[i].r[r]);
            to.t = {};
            m2 = Between(was[i], to, share);
        }
        m2.t = {};
        if (part[i] == kUpper) m2 = Then(m2, kicked);
        for (int leg = 0; leg < 2; leg++)
            for (uint32_t k = 0; k < 4; k++) {
                uint32_t b = i;  // what hangs from a leg goes with it
                for (int up_ = 0; b > kLegs[leg][k] && b < kBones && up_ < 8 && Parent(parents, b) != 0 && (b > kLegs[1][3] || b < kLegs[0][0]); up_++) b = Parent(parents, b);
                if (b == kLegs[leg][k]) m2 = Then(m2, swing(thigh[leg] - (k ? knee[leg] : 0) - (k > 1 ? 0.35f * m.air : 0)));
            }
        if (i && parent < i) {
            m2.t = Inverse(was[parent], away) ? Turned(Turned(was[i].t, away) + away.t, now[parent]) + now[parent].t
                                              : was[i].t - was[parent].t + now[parent].t;
        } else {
            m2.t = was[i].t;
        }
        if (!Finite(m2.t) || !Finite(m2.r[0]) || !Finite(m2.r[1]) || !Finite(m2.r[2])) continue;  // the game's own bone, none it draws
        now[i] = m2;
    }
    for (uint32_t i = 0; i < kBones; i++) Store(world + i * kMatrixSize, now[i]);
}

MatchSteps::MatchSteps(uint32_t pair) {
    const uint32_t object = pair && InMatch() ? R32(pair) : 0, data = object ? R32(pair + 4) : 0;
    if (!data || G<uint8_t>(object + kObjectType) != kCharacter || !Alive(object)) return;
    const uint32_t column = G<uint16_t>(data + kColumn);
    if (column >= kColumns) return;
    walk_ = G<uint16_t>(Entry(kWalkRow, column));
    run_ = G<uint16_t>(Entry(kRunRow, column));
    if (!walk_ || !run_) return;
    data_ = data;
    pair_ = pair;
    const Mover& m = Seen(object);
    stops_ = m.going <= 0;
    walks_ = m.going < kWalksFor || m.fired < kFiresFor || m.backwards || LanBackwards(object);
    if (!walks_) return;
    for (uint32_t row : {kRunRow, kSprintRow}) G<uint16_t>(Entry(row, column)) = uint16_t(walk_);
}

void MatchSteps::After(X86Context& ctx) {
    if (!data_) return;
    const uint32_t column = G<uint16_t>(data_ + kColumn);
    if (walks_)
        for (uint32_t row : {kRunRow, kSprintRow}) G<uint16_t>(Entry(row, column)) = uint16_t(run_);
    const uint16_t action = G<uint16_t>(data_ + kAction);
    if (stops_) {
        // It stands, and is asked to: not once the step it is in has been played to its end.
        constexpr uint32_t kAsked = 0x454, kTake = 0x35DC0;  // (action, part, 0, its object and data)
        if ((action != kWalk && action != kRun && action != kSprint) || G<uint16_t>(data_ + kAsked) != kStand || R32(data_ + kFading)) return;
        const X86Context keep = ctx;
        kernel::CallGuest(ctx, kTake, {kStand, 0, 0, pair_});
        ctx = keep;
        return;
    }
    if (action != kRun && action != kSprint) return;
    const uint32_t plays = R32(data_ + kAnimation) - kAnimationIds, wanted = walks_ ? walk_ : run_;
    if (plays != wanted && (plays == walk_ || plays == run_) && R32(data_ + kSteps) && !R32(data_ + kFading)) {
        constexpr uint32_t kPlay = 0x33F20;  // (animation, flags, from frame, data, frames of the fade, rate)
        const uint32_t start = R32(data_ + kOnStart), end = R32(data_ + kOnEnd);
        const X86Context keep = ctx;
        kernel::CallGuest(ctx, kPlay, {wanted + kAnimationIds, R32(data_ + kFlags), 0, data_, walks_ ? kToWalk : kToRun, R32(data_ + kPlayRate)});
        ctx = keep;
        W32(data_ + kOnStart, start);
        W32(data_ + kOnEnd, end);
    }
}

void MatchRound(uint32_t round, uint32_t shooter, uint32_t record, uint32_t origin) {
    if (!round || !shooter || !origin || !InMatch() || !PosedInMatch(shooter)) return;
    constexpr uint32_t kRoundMesh = 0x5C, kNone = 0xFFFFFFFF;
    const uint32_t weapon = (record - kWeapons) / kWeaponSize;
    if (weapon != Weapon(shooter)) return;  // a fixed gun's or a vehicle's
    if (g_rounds.size() > 256) std::erase_if(g_rounds, [](const auto& r) { return r.second.frame + 600 < R32(kFrameCount); });
    g_rounds[round] = {G<V>(origin), {}, shooter, R32(kFrameCount), false, R32(record + kRoundMesh) == kNone};
    if (!G<uint8_t>(record + kHoldColumn)) return;  // fists, the watch
    Mover& m = Seen(shooter);
    m.fired = 0;
    m.kick = 1;
}

bool LeavesStreak(uint32_t round) {
    if (g_rounds.empty() || !InMatch()) return false;
    const auto found = g_rounds.find(round);
    return found != g_rounds.end() && found->second.bullet && Data(round) && R32(Data(round) + 0x24) == found->second.shooter;
}

FromMuzzle::FromMuzzle(X86Context& ctx, uint32_t object, uint32_t view) {
    constexpr uint8_t kRound = 5;
    constexpr uint32_t kViews = 0x1F661C, kPlayers = 0x1F6654, kOwner = 0x24, kMatrix = 0x70;
    constexpr uint32_t kMuzzle = 0x13630, kNodePlace = 0x13070;
    constexpr float kMeets = 16, kMost = 1.8f;  // metres on its way till it is where it is; an arm's length
    if (!object || g_rounds.empty() || G<uint8_t>(object + kObjectType) != kRound || !InMatch()) return;
    const auto found = g_rounds.find(object);
    if (found == g_rounds.end() || !Data(object) || R32(Data(object) + kOwner) != found->second.shooter) return;
    Round& r = found->second;
    for (uint32_t i = 0; i < 4; i++)
        if (view == R32(kViews + i * 4) && R32(kPlayers + i * 4) == r.shooter) {
            skipped_ = r.bullet;
            return;
        }
    if (!std::exchange(r.placed, true) && PosedInMatch(r.shooter)) {
        static const uint32_t place = mem::AllocSystem(sizeof(V));
        const X86Context keep = ctx;
        const int node = int(kernel::CallGuest(ctx, kMuzzle, {r.shooter, 0, 0, 0}));
        if (node >= 0) kernel::CallGuest(ctx, kNodePlace, {r.shooter, uint32_t(node), 1, place, 0});
        ctx = keep;
        if (node >= 0) r.by = G<V>(place) - r.from;
        if (!Finite(r.by) || Length(r.by) > kMost) r.by = {};
    }
    const V way = G<V>(object + kPosition) - r.from;
    const float gone = Length(way), left = 1 - gone / kMeets;
    if (left <= 0) return;
    object_ = object;
    std::memcpy(was_, &G<float>(object + kPosition), 12);
    std::memcpy(was_ + 3, &G<float>(object + kMatrix), 64);
    G<V>(object + kPosition) = G<V>(object + kPosition) + r.by * left;
    G<V>(object + kMatrix + 0x30) = G<V>(object + kMatrix + 0x30) + r.by * left;
    // its streak lies along the way from the muzzle, and does not reach back past it
    if (gone < 0.01f) return;
    constexpr float kHalfStreak = 8, kShortest = 0.03f;
    const V ahead = way * (1 / gone);
    const float longer = std::clamp(gone / kHalfStreak, kShortest, 1.0f);
    for (uint32_t row = 0; row < 3; row++) {
        V& axis = G<V>(object + kMatrix + row * 0x10);
        const float along = Dot(axis, ahead);
        axis = axis + ahead * (along * (longer - 1)) - r.by * (along * longer / kMeets);
    }
}

FromMuzzle::~FromMuzzle() {
    constexpr uint32_t kMatrix = 0x70;
    if (!object_) return;
    std::memcpy(&G<float>(object_ + kPosition), was_, 12);
    std::memcpy(&G<float>(object_ + kMatrix), was_ + 3, 64);
}

}  // namespace game

// a type 3's steps this frame, cdecl (object, its mix of steps, speed, speed ahead, the most, speed aside, the most)
X86_EXTERN_FUNC(__imp__sub_00018BB0);
X86_FUNC(sub_00018BB0) {
    constexpr uint32_t kTable = 0x18, kPlace = 0x2E, kWaits = 0x30, kFastest = 2, kTableSize = 8;  // stands, slow, fastest, 0, aside
    const uint32_t object = R32(ctx.esp + 4), mix = R32(ctx.esp + 8);
    const float ahead = G<float>(ctx.esp + 0x10);
    if (object && mix && InMatch() && G<uint8_t>(object + kObjectType) == kPlayer && R32(mix + kTable)) {
        struct Ours {
            uint32_t games, at;
        };
        static Ours ours[8] = {};
        const uint32_t table = R32(mix + kTable);
        Ours* o = std::ranges::find_if(ours, [&](const Ours& e) { return e.games == table || (e.at && e.at == table); });
        if (o == std::end(ours)) o = std::ranges::find(ours, 0u, &Ours::games);
        if (o != std::end(ours)) {
            if (!o->games) *o = {table, mem::AllocSystem(kTableSize * 4)};
            const uint32_t fastest = R32(o->games + kFastest * 4) - kAnimationIds;
            uint32_t run = 0;
            for (uint32_t c = 0; c < kColumns && !run; c++)
                if (G<uint16_t>(Entry(kWalkRow, c)) == fastest) run = G<uint16_t>(Entry(kRunRow, c));
            const bool runs = run && ahead > 0 && Seen(object).going >= kWalksFor && Seen(object).fired >= kFiresFor && !Seen(object).backwards;
            if (runs) {
                for (uint32_t i = 0; i < kTableSize; i++) W32(o->at + i * 4, R32(o->games + i * 4));
                W32(o->at + kFastest * 4, run + kAnimationIds);
            }
            if (const uint32_t wanted = runs ? o->at : o->games; wanted != table) {
                W32(mix + kTable, wanted);
                G<uint8_t>(mix + kPlace) = G<uint8_t>(mix + kWaits) = 0;  // the new mix fades in
            }
        }
    }
    __imp__sub_00018BB0(ctx, base);
}
