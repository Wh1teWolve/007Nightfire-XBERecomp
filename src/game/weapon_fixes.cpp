// Weapons as the fork has them, apart from the game's records:
// - The MP5K's two modes both fired bursts of three. Its first, silenced mode fires as long as the trigger is held; the
//   second stays the burst.
// - A player's punch reaches the one nearest the aim within its reach, as the round the game makes for it is thin.
// - A player's knife strikes whoever a wide ball swept forward from the eyes meets, however near.
// - The knife's strike at someone a few steps ahead carries the player there first, as Halo's sword does.
// - The frag, stun and smoke grenades are thrown sooner, and a press only takes the pin out and the arm back: held, the arm stays back
//   until fire is let go, a press and release throws at once.
//   The frag's world model (on the ground, in flight, in others' hands) is drawn at two thirds of the game's size.
// - The SPAS-12's shot spreads 15% wider in both its modes.
// The throw itself, faster and flatter, is in tight_movement.cpp beside the other grenades'.
#include "common/save_keep.h"
#include "game/weapon_fixes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <random>
#include <utility>

#include "common/guest_call.h"
#include "common/match_slots.h"
#include "core/log.h"
#include "game/bones.h"
#include "game/fpsfixes/step.h"
#include "game/gun_look.h"
#include "game/knife.h"
#include "game/lan_match.h"
#include "game/pc_guns.h"
#include "game/gadget_body.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using namespace bones;
using kernel::W32;

constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C;
constexpr uint32_t kRecordBase = 0x02;    // word
constexpr uint32_t kRecordRounds = 0x28;  // word: rounds a press, 999 while held
constexpr uint32_t kRecordName = 0x38;
constexpr uint32_t kRecordRange = 0x1C;   // float
constexpr uint32_t kRecordSpread = 0x24;  // float
constexpr uint32_t kRecordWorldMesh = 0x80;
constexpr uint16_t kUntilReleased = 0x3E7;
uint32_t Record(uint32_t weapon) { return kRecords + weapon * kRecordSize; }

constexpr uint32_t kMp5k = 0x14;            // silenced; 0x15 is the other mode, the burst
constexpr uint32_t kMp5kName = 0x5000034;   // a record lent to a PC gun has another
constexpr uint16_t kUnarmed = 0x01;
constexpr uint32_t kFrag = 0x34;
constexpr uint32_t kSmoke = 0x36;  // the stun grenade between them: all three are held ready and thrown alike
constexpr uint32_t kSpas = 0x1C, kSpasName = 0x500003D;  // and 0x1D, its other mode
constexpr float kSpasSpread[] = {32 * 1.15f, 96 * 1.15f};  // the game's, 15% wider

constexpr uint32_t kPlayers = 0x1F6654;  // the four players' objects
constexpr uint32_t kObjects = 0x1DF34C, kNextObject = 0x14;
constexpr uint32_t kPlayerController = 0xBC;
constexpr uint32_t kWeaponInHand = 0x52;  // signed byte, in the +0xB8
constexpr uint32_t kControllerHand = 0x778, kHandState = 0xD0;  // the first-person figure, its state: 9 fires
constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kSide = 0x44;  // byte, in a character's data
constexpr uint8_t kFriend = 2, kBystander = 3;

bool IsMelee(uint16_t base) { return base == kUnarmed || (base == game::kKnifeRecord && game::KnifeInPlay()); }

bool IsPlayer(uint32_t object) {
    for (uint32_t i = 0; object && i < 4; i++)
        if (R32(kPlayers + i * 4) == object) return true;
    return false;
}

// ---- the punch

constexpr float kCone = 0.766f;    // the cosine of the most a punch turns towards someone, 40 degrees
constexpr float kBodyRadius = 0.3f;  // the round stops at a character's edge, not its middle
constexpr float kBelow = 0.45f, kAbove = 0.55f;  // the part of a character's upright line that may be aimed at

// a team game's side of one in the match, or -1
int SideOf(uint32_t object) {
    constexpr uint32_t kMode = 0x26003C, kTeamMode = 0x20000000;
    if (!object || !(R32(kMode) & kTeamMode)) return -1;
    for (uint32_t slot = 0; slot < match_slots::kAll; slot++)
        if (R32(match_slots::kObjects + slot * match_slots::kSize) == object)
            return int(R32(match_slots::kTeams + slot * match_slots::kSize));
    return -1;
}

bool Fair(uint32_t object, uint32_t shooter) {
    uint8_t type = G<uint8_t>(object + kObjectType);
    uint32_t data = R32(object + kObjectData);
    if (object == shooter || !data || (type != kCharacter && type != kPlayer)) return false;
    if (const int side = SideOf(shooter); side >= 0 && side == SideOf(object)) return false;  // one's own side
    if (G<float>(data + (type == kPlayer ? kPlayerHealth : kHealth)) <= 0) return false;
    if (type == kCharacter && !R32(kMultiplayer)) {
        uint8_t side = G<uint8_t>(data + kSide);
        if (side == kFriend || side == kBystander) return false;
    }
    return true;
}

// A ray from a character: one that passes a computer player meets nothing at all, so a computer player's starts from
// its room and passes nobody.
Hit RayOf(X86Context& ctx, uint32_t from, V a, V b, uint32_t passes) {
    return IsPlayer(from) ? bones::Ray(ctx, from, a, b, passes) : bones::RayFrom(ctx, R32(from + kRoom), a, b, passes);
}

// the one within reach nearest the aim, past no wall, and the way to it
struct Aimed {
    uint32_t object = 0;
    V way{};
    float far = 0;
};
Aimed Nearest(X86Context& ctx, uint32_t shooter, V from, V way, float reach, float cone) {
    Aimed best;
    float most = cone;
    const X86Context before = ctx;
    for (uint32_t object = R32(kObjects); object; object = R32(object + kNextObject)) {
        if (!Fair(object, shooter)) continue;
        // the point of its upright line nearest the aim
        V middle = G<V>(object + kPosition);
        float t = std::clamp(Dot(from + way * Dot(middle - from, way) - middle, kUp), -kBelow, kAbove);
        V at = middle + kUp * t;
        V off = at - from;
        float far = Length(off);
        float along = Dot(off, way) / far;
        bool met = RayOf(ctx, shooter, from, at, kLevelOnly).met;
        if (far > reach || far < 1e-3f) continue;
        if (along <= most || met) continue;
        most = along;
        best = {object, off * (1 / far), far};
    }
    ctx = before;
    return best;
}

// ---- the knife's strike: a ball this wide goes from the eyes along the view as far as the knife reaches, and who it meets
// first by their back, neck or legs, as they are posed, is struck there. The round the game makes is a line, and from the
// fist, which passed those right in front, crouching or leaning.

constexpr float kBall = 0.65f;          // metres, with the thickness of a body
constexpr float kStrikesFrom = 0.9f;    // a knife's reach is counted from the fist, this far from the eyes

// how near the lines a to b and c to d come: where on each, 0 to 1
struct Near {
    float apart = 1e9f, on_first = 0, on_second = 0;
};
Near Between(V a, V b, V c, V d) {
    const V u = b - a, v = d - c, w = a - c;
    const float uu = Dot(u, u), vv = std::max(Dot(v, v), 1e-6f), uv = Dot(u, v), uw = Dot(u, w), vw = Dot(v, w), det = uu * vv - uv * uv;
    float s = det > 1e-6f ? std::clamp((uv * vw - vv * uw) / det, 0.0f, 1.0f) : 0;
    const float t = std::clamp((uv * s + vw) / vv, 0.0f, 1.0f);
    s = std::clamp((uv * t - uw) / std::max(uu, 1e-6f), 0.0f, 1.0f);
    return {Length(w + u * s - v * t), s, t};
}

struct Met {
    uint32_t object = 0;
    V at{};
    float far = 0;
};
Met Sweep(X86Context& ctx, uint32_t shooter, V eyes, V along, float reach) {
    constexpr uint32_t kInstance = 0x58, kNeck = 5;
    constexpr float kSane = 2, kHead = 0.16f, kPrefersNearer = 0.15f;
    Met best;
    float least = 1e9f;
    const X86Context before = ctx;
    for (uint32_t object = R32(kObjects); object; object = R32(object + kNextObject)) {
        if (!Fair(object, shooter)) continue;
        const V place = G<V>(object + kPosition);
        if (Length(place - eyes) > reach + kSane) continue;
        std::array<std::pair<V, V>, 12> lines;
        size_t count = 0;
        uint32_t parents = 0;
        const uint32_t holder = R32(object + bones::kHolder), instance = holder ? holder + kInstance : 0;
        const uint32_t world = instance && bones::Human(instance, parents) ? R32(instance + bones::kWorld) : 0;
        const auto bone = [&](uint32_t i) { return bones::Load(world + i * bones::kMatrixSize).t; };
        if (world && Length(bone(0) - place) < kSane) {
            const V neck = bone(kNeck);
            lines[count++] = {neck, neck + Unit(neck - bone(bones::Parent(parents, kNeck))) * kHead};
            for (uint32_t i = kNeck; i && i < bones::kBones && count < 7; i = bones::Parent(parents, i)) lines[count++] = {bone(i), bone(bones::Parent(parents, i))};
            for (uint32_t i : {49u, 50u, 53u, 54u}) lines[count++] = {bone(i), bone(i + 1)};
        } else {
            lines[count++] = {place - kUp * kBelow, place + kUp * kAbove};
        }
        Met here;
        float nearest = 1e9f;
        for (size_t i = 0; i < count; i++) {
            const auto& [a, b] = lines[i];
            const Near n = Between(eyes, eyes + along * reach, a, b);
            const V at = a + (b - a) * n.on_second;
            if (n.apart > kBall || n.apart >= nearest || Dot(at - eyes, along) < 0 || !Finite(at)) continue;
            nearest = n.apart;
            here = {object, at, Length(at - eyes)};
        }
        const float worth = nearest + kPrefersNearer * here.far;
        if (!here.object || worth >= least || RayOf(ctx, shooter, eyes, here.at, kLevelOnly).met) continue;
        least = worth;
        best = here;
    }
    ctx = before;
    return best;
}

// ---- the knife's lunge: a strike at someone a few steps ahead carries the player to them first, the way of Halo's
// sword, and lands there; never through a wall, up or down a ledge or over an edge

constexpr float kLungeReach = 4.5f;   // metres from the eyes
constexpr float kLungeCone = 0.94f;   // the cosine of the most off the aim, 20 degrees
constexpr float kLungeSpeed = 15.0f;  // metres a second as it starts, a jolt that slows to
constexpr float kLungeSlowest = 0.5f; // this part of it by its end
constexpr float kLungeTime = 0.55f;   // seconds at most
// A computer player with the knife is no machine: it takes a moment to see its chance, lunges from nearer than a player
// may and only the way it faces, slower and at where the one it wants was as it set off, so a step aside dodges it, and
// catches its breath after.
constexpr float kBotNotices = 4.5f;      // metres: its moment starts with someone this near
constexpr float kBotReach = 3.2f;        // and it lunges from this far
constexpr float kBotFaces = 0.7f;        // the cosine of the most it turns away from where it faces, 45 degrees
constexpr float kBotSpeed = 11.0f;
constexpr float kBotMoment[] = {0.35f, 0.75f};  // seconds, at least and at most
constexpr float kBotBreath[] = {0.5f, 1.0f};
constexpr float kBotForgets = 0.5f;      // seconds with nobody near before the moment starts over
constexpr float kElbowRoom = 0.7f;    // how near another may be to the step before it stops the lunge
constexpr float kLungeRise = 1.0f;    // the most the one struck is above or below
constexpr float kLedge = 1.6f;        // how far below the middle a floor is, at most
constexpr float kKnee = 0.5f;         // a computer player's place is at its feet: this above them clears the floor
constexpr uint32_t kStepTime = 0x17C104;  // float, seconds this frame
constexpr uint32_t kPosture = 0xD2;       // s16, a player's: standing, crouching
constexpr int16_t kStanding = 0, kCrouching = 4;

struct Lunge {
    uint32_t object = 0, target = 0;
    float left = 0;
    std::array<uint32_t, 7> args{};  // the strike's round, as it was asked for
    V from{};                        // a computer player's: where its round started, from its middle
    V goal{};                        // and where its target's middle was then
};
std::array<Lunge, 16> g_lunges{};  // the players' and the computer players'
bool g_lunge_strike = false;       // the round a lunge ends in is being made

// Each one's knife rests after a strike, its slash and then game::kKnifeResting, and after a lunge's cut: no strike or
// lunge before. The game's own pause between strikes does most of it; this the rest, a lunge's and a computer player's.
struct Rested {
    uint32_t object = 0;
    float ready = 0, struck = -1;  // on game::KnifeClock
    uint32_t wants = 0;            // a computer player's: who it has seen near, when it may lunge at them, and when they
    float moment = 0, seen = -1;   // were last near
};
std::array<Rested, 16> g_rested{};

Rested* RestOf(uint32_t object, bool make) {
    Rested* free = nullptr;
    for (Rested& r : g_rested) {
        if (r.object == object) return &r;
        if (!free && (!r.object || r.ready < game::KnifeClock() - 60)) free = &r;
    }
    if (!make || !free) return nullptr;
    return &(*free = {.object = object});
}

bool Ready(uint32_t object) {
    const Rested* r = RestOf(object, false);
    return !r || game::KnifeClock() >= r->ready;
}

void Rest(uint32_t object, float seconds, bool struck) {
    if (Rested* r = RestOf(object, true)) {
        r->ready = game::KnifeClock() + seconds;
        if (struck) r->struck = game::KnifeClock();
    }
}

float Between(const float (&range)[2]) {
    static std::minstd_rand random{std::random_device{}()};
    return std::uniform_real_distribution<float>(range[0], range[1])(random);
}

// a computer player has had its moment with this one near; it starts with the first call
bool HadMoment(uint32_t object, uint32_t target) {
    Rested* r = RestOf(object, true);
    if (!r) return false;
    const float now = game::KnifeClock();
    if (r->wants != target || r->seen < 0 || now - r->seen > kBotForgets) r->wants = target, r->moment = now + Between(kBotMoment);
    r->seen = now;
    return now >= r->moment;
}

// the way a character's body faces, level
V Facing(uint32_t object) {
    constexpr uint32_t kAhead = 0x70 + 0x20;
    V way = G<V>(object + kAhead);
    way.y = 0;
    return Unit(way);
}

Lunge* LungeOf(uint32_t object) {
    for (Lunge& l : g_lunges)
        if (object && l.object == object) return &l;
    return nullptr;
}

Lunge* NewLunge(uint32_t object) {
    for (Lunge& l : g_lunges)
        if (!l.object || !l.target) return &(l = Lunge{.object = object});
    return nullptr;
}

// a character's middle, for the rays between two: a player's place, a computer player's this much above its own. A
// computer player's place is no lower than a player's (as high above the floor, standing or running), so this middle is
// about its head: a floor below it is up to kHips + kLedge down, and two characters' heights are compared by their
// places.
constexpr float kHips = 0.8f;
V Middle(uint32_t object) {
    const V at = G<V>(object + kPosition);
    return G<uint8_t>(object + kObjectType) == kPlayer ? at : at + kUp * kHips;
}

// how far below its middle a floor is looked for: kLedge below its place
float FloorDepth(uint32_t object) { return kLedge + (G<uint8_t>(object + kObjectType) == kPlayer ? 0 : kHips); }

// someone else than these two in the way of the next step
bool InTheWay(uint32_t object, uint32_t target, V next) {
    for (uint32_t other = R32(kObjects); other; other = R32(other + kNextObject)) {
        if (other == object || other == target || !Fair(other, object)) continue;
        V off = Middle(other) - next;
        if (std::fabs(off.y) > kLungeRise) continue;
        off.y = 0;
        if (Length(off) < kElbowRoom) return true;
    }
    return false;
}

bool OnFoot(uint32_t object) {
    int16_t posture = G<int16_t>(object + kPosture);
    return posture == kStanding || posture == kCrouching;
}

// the way there is clear and level enough: no wall, no drop
bool MayLunge(X86Context& ctx, uint32_t shooter, uint32_t target) {
    const V from = Middle(shooter), to = Middle(target);
    if (std::fabs(G<V>(target + kPosition).y - G<V>(shooter + kPosition).y) > kLungeRise) return false;
    if (G<uint8_t>(shooter + kObjectType) == kPlayer && !OnFoot(shooter)) return false;
    const X86Context before = ctx;
    bool clear = !RayOf(ctx, shooter, from, to, kLevelOnly).met;
    V flat = to - from;
    flat.y = 0;
    const float far = Length(flat);
    for (float part = 0.5f; clear && far > 1e-3f && part < 1.0f; part += 0.5f) {  // floors on the way
        const V at = from + flat * part;
        clear = RayOf(ctx, shooter, at, at - kUp * FloorDepth(shooter), kFloorPasses).met;
    }
    ctx = before;
    return clear;
}

// the lunge ends in its strike, at whoever is in reach then
void Strike(X86Context& ctx, uint32_t object, Lunge& l) {
    static const uint32_t start = mem::AllocSystem(16), heading = mem::AllocSystem(16);
    const Lunge was = l;
    std::array<uint32_t, 7> args = l.args;
    l = {};
    Rest(object, game::kKnifeCutTime + game::kKnifeResting + (IsPlayer(object) ? 0 : Between(kBotBreath)), false);
    float from[3], way[3];
    if (game::KnifeAim(object, from, way)) {
        G<V>(start) = {from[0], from[1], from[2]};
        G<V>(heading) = {way[0], way[1], way[2]};
    } else {  // a computer player's, from where its round would have started, at the one it lunged at if still ahead
        const V at = G<V>(object + kPosition) + was.from;
        const V set = Unit(was.goal - at), there = Unit(Middle(was.target) - at);
        G<V>(start) = at;
        G<V>(heading) = Dot(set, there) > kBotFaces || Length(was.goal - at) < kElbowRoom ? there : set;
        if (!Finite(G<V>(heading))) return;
    }
    args[4] = start;
    args[5] = heading;
    constexpr uint32_t kMakeRound = 0x211F0;
    const X86Context before = ctx;
    g_lunge_strike = true;
    kernel::CallGuest(ctx, kMakeRound, {args[0], args[1], args[2], args[3], args[4], args[5], args[6]});
    g_lunge_strike = false;
    ctx = before;
}

// ---- the frag grenade

// the animation of a player's throw, and its own speed
struct Prime {
    uint32_t animation = 0;
    int16_t state = 0;
    float speed = 0;
};
Prime g_prime[4];

uint32_t g_frag_mesh = 0;  // its slot of the mesh table; kTableSize when the level hasn't it
uint32_t g_thrown_meshes[2] = {};  // the stun and smoke grenades', drawn smaller as the frag is
save::Keep g_keep_thrown{g_frag_mesh, g_thrown_meshes};
constexpr uint32_t kTableSize = 0x800;  // of the mesh table
constexpr uint32_t kFindResource = 0x6B610;  // (id), what it is loaded as or 0
// the frag's model is 0.251 long, drawn 0.165 (a real one's 0.11 read too small beside the game's guns); the stun and
// smoke grenades by as much
constexpr float kThrownScale = 0.165f / 0.251f;

}  // namespace

void game::TuneWeapons() {
    uint32_t r = Record(kMp5k);
    if (R32(r + kRecordName) == kMp5kName && G<uint16_t>(r + kRecordBase) == kMp5k)
        G<uint16_t>(r + kRecordRounds) = kUntilReleased;
    for (uint32_t mode : {0u, 1u}) {
        uint32_t spas = Record(kSpas + mode);
        if (R32(spas + kRecordName) == kSpasName && G<uint16_t>(spas + kRecordBase) == kSpas)
            G<float>(spas + kRecordSpread) = kSpasSpread[mode];
    }
}

bool game::AimMelee(X86Context& ctx) {
    uint32_t shooter = R32(ctx.esp + 8), record = R32(ctx.esp + 0x10);
    uint32_t origin = R32(ctx.esp + 0x14), direction = R32(ctx.esp + 0x18);
    if (!record || !origin || !direction || !IsMelee(G<uint16_t>(record + kRecordBase))) return false;
    const bool knife = G<uint16_t>(record + kRecordBase) == game::kKnifeRecord;
    const float reach = G<float>(record + kRecordRange) + kBodyRadius;
    float knife_from[3], knife_way[3];
    if (knife && !g_lunge_strike && !Ready(shooter)) return true;  // resting: no round
    if (knife && !IsPlayer(shooter) && !game::LanPuppet(shooter)) {  // a computer player: KnifeBot's lunges, or one in reach
        if (g_lunge_strike) return false;
        const V from = G<V>(origin), way = Unit(G<V>(direction));
        if (LungeOf(shooter) || !Finite(from) || !Finite(way)) return true;
        const Aimed a = Nearest(ctx, shooter, from, way, reach, kCone);
        if (!a.object || !HadMoment(shooter, a.object)) return true;
        Rest(shooter, game::kKnifeSlashTime + game::kKnifeResting + Between(kBotBreath), true);
        return false;
    }
    if (knife && !g_lunge_strike) Rest(shooter, game::kKnifeSlashTime + game::kKnifeResting, true);
    if (!IsPlayer(shooter)) return false;
    if (game::KnifeAim(shooter, knife_from, knife_way)) {  // the fist is posed elsewhere: from the eyes, along the view
        static const uint32_t start = mem::AllocSystem(16), heading = mem::AllocSystem(16);
        // a punch's round starts at the fist, about a step ahead, and goes no further than a reach: the same for the
        // knife, short of a wall between
        const V eyes{knife_from[0], knife_from[1], knife_from[2]}, along{knife_way[0], knife_way[1], knife_way[2]};
        const Met met = Sweep(ctx, shooter, eyes, along, kStrikesFrom + G<float>(record + kRecordRange));
        // one a few steps ahead: the strike waits for the lunge there
        if (!g_lunge_strike && !LungeOf(shooter) && !(met.object && met.far <= reach)) {
            const Aimed a = Nearest(ctx, shooter, eyes, along, kLungeReach + kBodyRadius, kLungeCone);
            Lunge* l = a.object && a.far > reach && MayLunge(ctx, shooter, a.object) ? NewLunge(shooter) : nullptr;
            if (l) {
                Rest(shooter, kLungeTime + 1, true);  // till its strike
                l->target = a.object;
                l->left = kLungeTime;
                for (uint32_t k = 0; k < l->args.size(); k++) l->args[k] = R32(ctx.esp + 4 + k * 4);
                return true;
            }
        }
        if (met.object) {  // the line starts just short of them, where the ball met them
            constexpr float kShort = 0.6f;
            const V way = Unit(met.at - eyes);
            if (Finite(way) && met.far > 1e-3f) {
                G<V>(start) = eyes + way * std::max(met.far - kShort, 0.0f);
                G<V>(heading) = way;
                W32(ctx.esp + 0x14, start);
                W32(ctx.esp + 0x18, heading);
                return false;
            }
        }
        const V fist = eyes + along * kStrikesFrom;
        const X86Context saved = ctx;
        const bool blocked = RayOf(ctx, shooter, eyes, fist, kLevelOnly).met;
        ctx = saved;
        G<V>(start) = blocked ? eyes : fist;
        G<V>(heading) = along;
        W32(ctx.esp + 0x14, origin = start);
        W32(ctx.esp + 0x18, direction = heading);
    }
    V from = G<V>(origin), way = Unit(G<V>(direction));
    if (!Finite(from) || !Finite(way)) return false;
    const Aimed a = Nearest(ctx, shooter, from, way, reach, kCone);
    if (!a.object) return false;
    static const uint32_t turned = mem::AllocSystem(16);
    G<V>(turned) = a.way;
    W32(ctx.esp + 0x18, turned);
    return false;
}

// the game moves a player, or a computer player, its own way: the lunge moves it on after that, a step a frame, a jolt
// that slows
void game::KnifeLunged(X86Context& ctx, uint32_t object) {
    Lunge* found = LungeOf(object);
    if (!found) return;
    Lunge& l = *found;
    if (!Fair(object, 0)) return void(l = {});  // the one lunging is dead (or gone): no lunge, no strike
    const float step = G<float>(kStepTime);
    const bool player = IsPlayer(object);
    const float speed = (player ? kLungeSpeed : kBotSpeed) * std::max(kLungeSlowest, l.left / kLungeTime);
    l.left -= step;
    const float reach = G<float>(Record(game::kKnifeRecord) + kRecordRange) + kBodyRadius;
    const V at = G<V>(object + kPosition), mid = Middle(object);
    V to = (player ? Middle(l.target) : l.goal) - mid, off = Middle(l.target) - mid;
    to.y = off.y = 0;
    // to where it goes, or the one it is after if that is nearer: one who comes to meet it is struck on the way
    const float far = std::min(Length(to), player || Dot(to, off) > 0 ? Length(off) : Length(to)) - kBodyRadius;
    if (!Fair(l.target, object) || (player && !OnFoot(object)) || far <= reach * 0.8f || l.left <= 0)
        return Strike(ctx, object, l);
    const V way = Unit(to);
    const V next = at + way * std::min(speed * step, far - reach * 0.6f);
    // no wall before the next step, nobody else in it, a floor under it; or the lunge ends where it is: all from its
    // middle
    const V rise = mid - at, middle_next = next + rise;
    const X86Context before = ctx;
    const bool wall = RayOf(ctx, object, mid, middle_next + way * kBodyRadius, kLevelOnly).met;
    const bool crowd = !wall && InTheWay(object, l.target, middle_next);
    const bool floor = !wall && !crowd && RayOf(ctx, object, middle_next, middle_next - kUp * FloorDepth(object), kFloorPasses).met;
    const uint32_t room = floor ? RoomAt(ctx, middle_next) : 0;
    ctx = before;
    if (!floor) return Strike(ctx, object, l);
    G<V>(object + kPosition) = next;
    if (room) W32(object + kRoom, room);
}

// Computer players never strike with the knife of their own: they would not come close enough. One carrying it lunges at
// whoever is fair game a few steps ahead, after a moment (HadMoment), no more often than a strike takes.
void game::KnifeBot(X86Context& ctx, uint32_t object) {
    constexpr uint32_t kHand = 0xB8, kHandWeapon = 0x52;  // the object's weapon in hand, and its number
    constexpr float kChest = 0.5f;                        // its strike starts this far above its middle
    if (!game::KnifeInPlay()) return;  // 0x46 is a mission's PC gun then, not the knife
    if (!object || IsPlayer(object) || game::LanPuppet(object) || LungeOf(object) || !Fair(object, 0)) return;
    const uint32_t hand = R32(object + kHand);
    if (!hand || G<uint8_t>(hand + kHandWeapon) != game::kKnifeRecord || !Ready(object)) return;
    const V feet = G<V>(object + kPosition), from = feet + kUp * kChest;
    const X86Context before = ctx;
    const bool standing = RayOf(ctx, object, Middle(object), feet - kUp * kLedge, kFloorPasses).met;  // not in the air: a running one's place may be well above the floor
    ctx = before;
    if (!standing) return;
    // the nearest it may lunge at, of the other side in a team game
    Aimed a;
    float nearest = kBotNotices + kBodyRadius;
    for (uint32_t other = R32(kObjects); other; other = R32(other + kNextObject)) {
        if (!Fair(other, object)) continue;
        const float far = Length(Middle(other) - from);
        if (far >= nearest || far < 1e-3f) continue;
        const X86Context saved = ctx;
        const bool may = MayLunge(ctx, object, other);
        ctx = saved;
        if (!may) continue;
        nearest = far;
        a = {other, Unit(Middle(other) - from), far};
    }
    if (!a.object || !HadMoment(object, a.object) || a.far > kBotReach + kBodyRadius) return;
    V level = a.way;
    level.y = 0;
    if (Dot(Facing(object), Unit(level)) < kBotFaces) return;
    Lunge* l = NewLunge(object);
    if (!l) return;
    Rest(object, kLungeTime + 1, true);  // till its strike
    l->target = a.object;
    l->left = kLungeTime;
    l->from = kUp * kChest;
    l->goal = Middle(a.object);
    // as a player's strike asks, with the knife's record: the round is then the knife's, and kills as the player's does
    l->args = {0, object, object, Record(game::kKnifeRecord), 0, 0, 0xFFFF};
}

bool game::KnifeLunge(uint32_t object) { return LungeOf(object) != nullptr; }

float game::KnifeStruckAt(uint32_t object) {
    const Rested* r = RestOf(object, false);
    return r ? r->struck : -1;
}

void game::RestKnife(uint32_t object, float seconds) {
    if (Rested* r = object ? RestOf(object, true) : nullptr) r->ready = std::max(r->ready, game::KnifeClock() + seconds);
}

namespace {
bool Thrown(int8_t weapon) { return weapon >= int8_t(kFrag) && weapon <= int8_t(kSmoke); }
}  // namespace

void game::PrimeFrags(float* actions, uint32_t block_bytes) {
    constexpr uint32_t kFire = 9;
    constexpr uint32_t kFigureBody = 0xB8, kAnimation = 0x7C;  // the figure's animation
    constexpr uint32_t kAnimationId = 0x70, kAnimationFrame = 0x8C, kAnimationSpeed = 0x94, kAnimationFrames = 0xAC;
    constexpr int16_t kWindUp = 11, kThrow = 12;  // the hand's states: the pin out and the arm back, the throw
    constexpr float kFaster = 1.5f;
    constexpr float kHeldAt = 2;  // frames before the wind-up's end
    for (uint32_t player = 0; player < 4; player++) {
        Prime& p = g_prime[player];
        float& fire = actions[player * block_bytes / 4 + kFire];
        uint32_t object = R32(kPlayers + player * 4), hand = object ? R32(object + kHolder) : 0;
        uint32_t controller = object ? R32(object + kPlayerController) : 0;
        uint32_t figure = controller ? R32(controller + kControllerHand) : 0;
        uint32_t body = figure ? R32(figure + kFigureBody) : 0, animation = body ? R32(body + kAnimation) : 0;
        int16_t state = figure ? G<int16_t>(figure + kHandState) : 0;
        if (!hand || !animation || !Thrown(G<int8_t>(hand + kWeaponInHand)) || (state != kWindUp && state != kThrow)) {
            p = {};
            continue;
        }
        uint32_t id = R32(animation + kAnimationId);
        float& speed = G<float>(animation + kAnimationSpeed);
        if (id != p.animation || state != p.state) p = {id, state, speed};
        bool held = fire > 0.5f;
        float frames = float(G<uint16_t>(animation + kAnimationFrames));
        bool at_end = G<float>(animation + kAnimationFrame) >= frames - kHeldAt;
        speed = state == kWindUp && held && at_end ? 0.0f : p.speed * kFaster;
    }
}

bool game::LyingFrag(uint32_t mesh) {
    constexpr uint32_t kVertexCount = 0x08, kVertices = 2298;
    const uint32_t record = MeshRecord(mesh);
    return record && R32(record + kVertexCount) == kVertices && MeshNamed(record, "oPickup_Grenade");
}

uint32_t game::FragMatrix(X86Context& ctx, uint32_t item, uint32_t matrix) {
    uint32_t mesh = item && matrix ? R32(item + 4) : 0;
    if (!mesh || mesh >= kTableSize || game::DrawingOwnGun()) return matrix;  // the one in a player's view stays
    if (!g_frag_mesh) {  // the frag's, stun's and smoke's world models, each found by itself: a level may have any of them
        for (uint32_t i = 0; i < 3; i++) {
            const X86Context before = ctx;
            uint32_t id = R32(Record(kFrag + i) + kRecordWorldMesh);
            uint32_t found = id ? kernel::CallGuest(ctx, kFindResource, {id}) : 0;
            ctx = before;
            (i ? g_thrown_meshes[i - 1] : g_frag_mesh) = found ? R32(found + 4) : kTableSize;
        }
    }
    const bool retro = RetroGrenades() && LyingFrag(mesh);  // it lies there as large as the one thrown
    if (!retro && mesh != g_frag_mesh && mesh != g_thrown_meshes[0] && mesh != g_thrown_meshes[1]) return matrix;
    constexpr uint32_t kMatrixBytes = 0x3C, kRing = 64;  // the last word of 0x40 is past a matrix's end
    static const uint32_t ring = mem::AllocSystem(0x40 * kRing);
    static uint32_t next = 0;
    uint32_t out = ring + (next++ % kRing) * 0x40;
    for (uint32_t at = 0; at < kMatrixBytes; at += 4) {
        float v = G<float>(matrix + at);
        G<float>(out + at) = at < 0x30 && at % 16 < 12 ? v * kThrownScale : v;
    }
    return out;
}

void game::ForgetFragMesh() { g_frag_mesh = 0; }

void game::ForgetKnifeFights() {
    g_lunges = {};
    g_rested = {};
}
