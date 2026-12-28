// The converter gives a vent's grate the game's breakable of type 2, a window: one can shoot it out and crawl in. The
// game breaks any of those in 0x1FEE0 with the sound of glass, into small shards that fall through the floor. A grate (the
// converter names its mesh "grate" and a number) comes apart here in four pieces instead, which spark, drop, bounce once
// or twice, come to lie flat and fade; its sounds are the game's own, of metal on metal and of a grenade that bounces.
// The pieces are the game's shards (list at 0x1DC564, one triangle each): those of one piece turn about the same point
// with the same speed, so they stay together.
#include "common/save_keep.h"
#include "game/vent_break.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

#include "game/bones.h"
#include "game/lan_breaks.h"
#include "game/pc_props.h"
#include "game/level_start.h"
#include "game/fpsfixes/step.h"
#include "game/pc_guns.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using bones::V;
using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kMeshes = 0x2A0E68, kMeshName = 0x2C;
constexpr uint32_t kObjectMesh = 0xB4, kObjectFlags = 0xDA, kGone = 1;
constexpr uint32_t kAlloc = 0x70AE0, kTriangles = 0xDF6C0, kMakeMesh = 0xDF960, kAppend = 0x6E4D0;
constexpr uint32_t kShards = 0x1DC564, kShardSize = 0x84, kShardMemory = 0x3204;
constexpr uint32_t kPlaySound = 0xCB8C0, kHitEffects = 0x70430;
constexpr uint32_t kBounceSound = 0x51C, kCrateSound = 0x5F2;

// a shard, up to 0x44 the game's
constexpr uint32_t kMesh = 0x08, kMaterial = 0x0C, kLife = 0x10, kPlace = 0x18, kTurn = 0x24, kVelocity = 0x30, kSpin = 0x3C;
constexpr uint32_t kFloor = 0x48, kFlat = 0x4C, kBounces = 0x58, kLeads = 0x5C, kOurs = 0x80, kIsGrate = 0x54415247;

struct Corner {
    uint32_t material;
    V at;
    float rest[6];  // its place in the picture and its colour
};
static_assert(sizeof(Corner) == 40);
using Shape = std::vector<Corner>;

float& Axis(V& v, int i) { return i == 0 ? v.x : i == 1 ? v.y : v.z; }

float Random() {  // -1 to 1
    static uint32_t seed = 0x2545F491;
    seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5;
    return float(seed & 0xFFFF) / 32767.5f - 1;
}

// what of a shape is on one side of a plane
Shape Side(const Shape& shape, V normal, float at) {
    Shape out;
    for (size_t i = 0; i < shape.size(); i++) {
        const Corner &a = shape[i], &b = shape[(i + 1) % shape.size()];
        const float da = Dot(normal, a.at) - at, db = Dot(normal, b.at) - at;
        if (da >= 0) out.push_back(a);
        if ((da >= 0) == (db >= 0)) continue;
        const float t = da / (da - db);
        Corner c = a;
        c.at = Mix(a.at, b.at, t);
        for (size_t k = 0; k < std::size(c.rest); k++) c.rest[k] += (b.rest[k] - a.rest[k]) * t;
        out.push_back(c);
    }
    return out;
}

bool Named(uint32_t object, const char (&name)[6]) {
    const uint32_t instance = object ? R32(object + kObjectMesh) : 0, mesh = instance ? R32(kMeshes + R32(instance + 4) * 4) : 0;
    return mesh && std::memcmp(&G<char>(mesh + kMeshName), name, 5) == 0;
}
bool IsGrate(uint32_t object) { return Named(object, "grate"); }
bool IsBoard(uint32_t object) { return Named(object, "board"); }  // planks over an opening: apart like a grate, but wood

void Sparks(X86Context& ctx, uint32_t room, V at, V normal, bool wood) {
    constexpr uint32_t kSize = 0x80, kNormal = 0x10, kAt = 0x38, kOf = 0x44, kRoom = 0x48;
    constexpr uint32_t kDebrisAndSound = 0x20;
    constexpr uint8_t kWood = 4, kMetal = 6;
    static const uint32_t contact = mem::AllocSystem(kSize);
    for (uint32_t i = 0; i < kSize; i += 4) W32(contact + i, 0);
    G<V>(contact + kNormal) = normal;
    G<V>(contact + kAt) = at;
    G<uint8_t>(contact + kOf) = wood ? kWood : kMetal;
    W32(contact + kRoom, room);
    kernel::CallGuest(ctx, kHitEffects, {contact, 0, kDebrisAndSound, 0x3F800000});
}

// the openings of the grates broken since the level began
struct Opening {
    V lo, hi;  // in the level
    int thin;  // its axis through the wall
};
std::vector<Opening> g_openings;
uint32_t g_openings_of = 0;  // the level's start

struct Climb {
    float left = 0;  // seconds, 0 for none
    V from, to;
};
constexpr uint32_t kClimbers = 8;
std::array<Climb, kClimbers> g_climbs;
save::Keep g_keep{g_openings, g_openings_of, g_climbs};

void Break(X86Context& ctx, uint32_t object, uint32_t hit) {
    const uint32_t cut = kernel::CallGuest(ctx, kTriangles, {object});
    if (!cut) return;
    const uint32_t count = R32(cut), corners = R32(cut + 4), triangles = R32(cut + 8), places = R32(cut + 12);
    std::vector<Shape> shapes;
    std::vector<uint32_t> materials;
    V lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    for (uint32_t i = 0; i < count && triangles && places; i++) {
        Shape s;
        for (uint32_t k = 0; k < 3; k++) {
            const uint32_t which = G<uint16_t>(triangles + i * 12 + 4 + k * 2);
            if (which >= corners) break;
            s.push_back(G<Corner>(places + which * uint32_t(sizeof(Corner))));
            const V p = s.back().at;
            lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
            hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
        }
        if (s.size() == 3) shapes.push_back(s), materials.push_back(R32(triangles + i * 12));
    }
    if (shapes.empty()) return;

    // across its thinnest way: two cuts, a little askew, near its middle
    V size = hi - lo, normal{}, one{}, other{};
    int thin = 0;
    for (int i = 1; i < 3; i++)
        if (Axis(size, i) < Axis(size, thin)) thin = i;
    Axis(normal, thin) = 1;
    Axis(one, (thin + 1) % 3) = 1, Axis(one, (thin + 2) % 3) = 0.25f * Random();
    Axis(other, (thin + 2) % 3) = 1, Axis(other, (thin + 1) % 3) = 0.25f * Random();
    V middle = (lo + hi) * 0.5f;
    const V heart = middle + V{size.x * Random(), size.y * Random(), size.z * Random()} * 0.12f;

    const V where = G<V>(object + bones::kPosition);
    if (std::exchange(g_openings_of, game::LevelStarts()) != game::LevelStarts()) g_openings.clear();
    if (thin != 1) g_openings.push_back({where + lo, where + hi, thin});
    const uint32_t room = R32(object + bones::kRoom);
    V blow = hit ? G<V>(hit + 0x2C) : V{};
    blow = Finite(blow) && Length(blow) < 1000 ? Unit(blow) : V{};
    constexpr float kFrame = 1.0f / 60;  // the shards' speeds are the console's, a frame
    constexpr float kPushed = 1.6f * kFrame, kApart = 0.9f * kFrame, kLasts = 3.5f;
    for (int piece = 0; piece < 4; piece++) {
        const V n1 = one * (piece & 1 ? 1.0f : -1.0f), n2 = other * (piece & 2 ? 1.0f : -1.0f);
        std::vector<std::pair<Shape, uint32_t>> parts;
        V from{1e9f, 1e9f, 1e9f}, to{-1e9f, -1e9f, -1e9f};
        for (size_t i = 0; i < shapes.size(); i++) {
            Shape s = Side(Side(shapes[i], n1, Dot(n1, heart)), n2, Dot(n2, heart));
            if (s.size() < 3) continue;
            for (const Corner& c : s) {
                from = {std::min(from.x, c.at.x), std::min(from.y, c.at.y), std::min(from.z, c.at.z)};
                to = {std::max(to.x, c.at.x), std::max(to.y, c.at.y), std::max(to.z, c.at.z)};
            }
            parts.push_back({std::move(s), materials[i]});
        }
        if (parts.empty()) continue;
        const V centre = (from + to) * 0.5f, at = where + centre;
        const bones::Hit floor = bones::RayFrom(ctx, room, at, at - bones::kUp * 20, bones::kFloorPasses);
        const V speed = blow * (kPushed * (1 + 0.3f * Random())) + Unit(centre - middle) * kApart +
                        V{Random(), 1 + Random(), Random()} * (0.4f * kFrame);
        const V spin = V{Random(), Random(), Random()} * (5 * kFrame);
        // how it comes to lie: turned a quarter about a level way, so that its thin way is up
        V flat{0, 0.5f * Random(), 0};
        constexpr float kQuarter = 1.5707963f;
        if (thin == 0) flat = {0, 0, spin.z < 0 ? -kQuarter : kQuarter};
        if (thin == 2) flat = {spin.x < 0 ? -kQuarter : kQuarter, 0, 0};
        bool first = true;
        for (const auto& [s, material] : parts) {
            for (size_t k = 2; k < s.size(); k++) {
                static const uint32_t three = mem::AllocSystem(sizeof(Corner) * 3);
                const Corner* of[] = {&s[0], &s[k - 1], &s[k]};
                for (uint32_t c = 0; c < 3; c++) {
                    Corner moved = *of[c];
                    moved.at = moved.at - centre;
                    moved.material = material;
                    G<Corner>(three + c * uint32_t(sizeof(Corner))) = moved;
                }
                const uint32_t shard = kernel::CallGuest(ctx, kAlloc, {kShardSize, kShardMemory, 0});
                if (!shard) return;
                for (uint32_t i = 0; i < kShardSize; i += 4) W32(shard + i, 0);
                kernel::CallGuest(ctx, kAppend, {kShards, shard});
                W32(shard + kMesh, kernel::CallGuest(ctx, kMakeMesh, {three}));
                W32(shard + kMaterial, material);
                G<float>(shard + kLife) = kLasts;
                G<V>(shard + kPlace) = at;
                G<V>(shard + kVelocity) = speed;
                G<V>(shard + kSpin) = spin;
                G<V>(shard + kFlat) = flat;
                G<float>(shard + kFloor) = floor.met ? floor.at.y : at.y - 100;
                W32(shard + kLeads, first && !IsBoard(object));
                W32(shard + kOurs, kIsGrate);
                first = false;
            }
        }
        Sparks(ctx, room, at, normal * (Dot(normal, blow) > 0 ? -1.0f : 1.0f), IsBoard(object));
    }
}

}  // namespace

bool game::ClimbIntoVent(X86Context& ctx, uint32_t object, uint32_t player, bool crouching, float seconds) {
    constexpr uint32_t kActions = 0x1FE6E4, kActionBlock = 0x158, kForward = 2, kSpeed = 0x3C;
    constexpr float kPush = 0.4f, kTakes = 0.4f;          // seconds
    constexpr float kLowest = 0.12f, kHighest = 1.35f;    // metres, the sill over the feet
    constexpr float kNear = 0.95f, kIn = 0.75f;           // from the wall, and how far into the vent
    constexpr float kRadius = 0.47f, kOver = 0.04f;
    constexpr float kLost = 3;  // from where it goes: put elsewhere meanwhile
    if (player >= kClimbers) return false;
    Climb& c = g_climbs[player];
    V& at = G<V>(object + bones::kPosition);
    const uint32_t data = R32(object + bones::kObjectData);
    if (g_openings_of != LevelStarts() || !data) return c.left = 0, false;
    if (c.left > 0 && Length(at - c.to) < kLost) {
        c.left -= seconds;
        const float t = std::clamp(1 - c.left / kTakes, 0.0f, 1.0f);
        // up first, then in
        const float up = std::min(1.0f, t / 0.55f), in = std::clamp((t - 0.35f) / 0.65f, 0.0f, 1.0f);
        at = {c.from.x + (c.to.x - c.from.x) * in, c.from.y + (c.to.y - c.from.y) * up, c.from.z + (c.to.z - c.from.z) * in};
        G<V>(data + kSpeed) = {};
        return true;
    }
    c.left = 0;
    if (!crouching || G<float>(kActions + player * kActionBlock + kForward * 4) < kPush) return false;
    const float yaw = G<float>(object + bones::kYaw);
    V facing{std::sin(yaw), 0, std::cos(yaw)};
    for (Opening& o : g_openings) {
        const int across = o.thin == 0 ? 2 : 0;
        V middle = (o.lo + o.hi) * 0.5f;
        const float away = Axis(middle, o.thin) - Axis(at, o.thin), side = Axis(at, across);
        if (std::abs(away) > kNear || Axis(facing, o.thin) * away < 0.5f * std::abs(away)) continue;
        if (side < Axis(o.lo, across) - 0.1f || side > Axis(o.hi, across) + 0.1f) continue;
        const X86Context before = ctx;
        const bones::Hit floor = bones::Ray(ctx, object, at, at - bones::kUp * 3);
        ctx = before;
        if (!floor.met) continue;
        const float sill = o.lo.y - floor.at.y;
        if (sill < kLowest || sill > kHighest) continue;
        c.from = c.to = at;
        c.to.y = o.lo.y + (at.y - floor.at.y) + kOver;
        Axis(c.to, o.thin) = Axis(middle, o.thin) + (away > 0 ? kIn : -kIn);
        const float half = Axis(o.hi, across) - Axis(o.lo, across) > 2 * kRadius ? kRadius : 0;
        Axis(c.to, across) = half ? std::clamp(side, Axis(o.lo, across) + half, Axis(o.hi, across) - half) : Axis(middle, across);
        c.left = kTakes;
        return true;
    }
    return false;
}

bool game::GrateStep(X86Context& ctx, uint32_t shard) {
    if (R32(shard + kOurs) != kIsGrate) return false;
    constexpr float kGravity = 9.8f / 3600, kLies = 0.03f, kStill = 0.6f / 60;
    const float step = G<float>(kStepScale);
    V &at = G<V>(shard + kPlace), &speed = G<V>(shard + kVelocity), &turn = G<V>(shard + kTurn), &spin = G<V>(shard + kSpin);
    uint32_t& bounces = G<uint32_t>(shard + kBounces);
    const float floor = G<float>(shard + kFloor) + kLies;
    speed.y -= kGravity * step;
    at = at + speed * step;
    turn = turn + spin * step;
    if (at.y < floor) {
        at.y = floor;
        if (!bounces++ && R32(shard + kLeads)) {
            constexpr uint32_t kLoud = 0x42480000, kFar = 0x42C80000;  // 50.0f, 100.0f
            const X86Context before = ctx;
            kernel::CallGuest(ctx, kPlaySound, {kBounceSound, shard + kPlace, kLoud, kFar, 0, 0, 0, 0});
            ctx = before;
        }
        speed = {speed.x * 0.5f, -speed.y * 0.3f, speed.z * 0.5f};
        spin = {};
        if (speed.y < kStill || bounces > 3) speed = {};
    }
    if (bounces) turn = Mix(turn, G<V>(shard + kFlat), 1 - std::exp(-0.25f * step));
    G<float>(shard + kLife) -= G<float>(kFrameTime);
    return true;
}

// a breakable breaks: it in esi, what hit it in edi
X86_EXTERN_FUNC(__imp__sub_0001FEE0);
X86_FUNC(sub_0001FEE0) {
    const uint32_t object = ctx.esi, hit = ctx.edi;
    if (game::PcPropBreaks(ctx, object, hit)) return kernel::Return(ctx, 0, 0);
    game::ThingBreaks(ctx, object, 0);
    const bool board = IsBoard(object);
    if (!board && !IsGrate(object)) return __imp__sub_0001FEE0(ctx, base);
    G<uint8_t>(object + kObjectFlags) |= kGone;
    const X86Context before = ctx;
    if (board) kernel::CallGuest(ctx, kPlaySound, {kCrateSound, object + 0x60, 0x42C80000, 0xBF800000, 0xBF800000, 0, 0, 0});
    else game::PlayClang(ctx, object + 0x60);  // its middle, where the game has the glass break
    Break(ctx, object, hit);
    ctx = before;
    kernel::Return(ctx, 0, 0);
}
