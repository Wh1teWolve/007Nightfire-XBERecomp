// IMPROVED EXPLOSIONS for both kinds of mission. The amounts, motion and look of the fire, smoke, sparks and chips are
// 007 Nightfire Remastered's GPU particles (MIT, third_party/nightfire_remastered), which its renderer moved and drew for
// one view; here they move once a frame by the game's clock (still while it is paused), and every view draws them in its
// own camera, so split screen views each have theirs and LAN copies, which make each other's rockets and grenades,
// theirs. Where Remastered bounced sparks and chips off the scene's depth, here they bounce off the ground, ceiling and
// walls the mission's rays found round each explosion (Room), the ground's slopes and steps as its heights have them. The ring of dust, the scorch marks and the shake are ours,
// as are water's splashes: a column of it thrown up, the crown round its foot, drops, mist and the rings that spread
// over it.
#include "common/explosion_fx.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

struct V {
    float x = 0, y = 0, z = 0;
};
V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V operator*(V a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float Length(V a) { return std::sqrt(Dot(a, a)); }
V Unit(V a) {
    float l = Length(a);
    return l > 1e-9f ? a * (1 / l) : V{0, 1, 0};
}
bool Finite(V a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }

constexpr size_t kMost = 2048;  // alive at once, the oldest make way
constexpr uint32_t kMostDrawn = gpu::kPrintRects / gpu::kParticleRects;
constexpr int kWays = 8;

// drawn as their number (particles_hlsl.h): 7 and 8 are snow's, a chip and dust of it
enum Kind : uint8_t { kSpark, kSmokePuff, kFire, kChip, kDust, kDrop, kRipple, kColumn = 9, kCrown, kMist, kFlare = 13 };
constexpr int kSnowKinds = 4;  // drawn: a chip or dust of snow, its kind and this (particles_hlsl.h)

struct Particle {
    V pos, vel;               // metres, metres a second
    float age = 0, life = 0;  // seconds; born when age reaches 0
    float size = 0;
    float rgb[3] = {};
    float seed = 0;
    float turn = 0, spin = 0;  // radians on the screen, and a second: each its own way round, chips fast till they land
    Kind kind = kSpark;
    bool bounced = false, resting = false;
    bool snow = false;  // lit as the snow it was thrown off
    int burst = -1;
    float water = -1e9f;  // a drop's: the water it falls back into
};

struct Burst {
    V at;
    fx::Room room;
};

// a mark on the floor: dark for kMarkFull seconds, gone kMarkFades after
struct Mark {
    V at;
    V normal{0, 1, 0};  // the floor's, world
    float radius = 0;
    float made = 0;
    float seed = 0;
};
constexpr float kMarkFull = 40, kMarkFades = 30;
constexpr size_t kMostMarks = 24, kMarksDrawn = 7;  // 7: as many as Params and the shader's more[] hold (12 + 7 * 2 rows)

// a shake: an explosion's place, radius and when
struct Jolted {
    V at;
    float radius = 0;
    float when = -1e9f;
};
constexpr float kShakeSeconds = 0.5f;
constexpr float kShakeMost = 0.006f;  // radians at the middle of a big one: a third of a degree

std::vector<Particle> g_parts;
size_t g_next = 0;

// a smoke grenade's cloud (SmokeCloud), drawn as one volume (particles_hlsl.h's kind 12)
struct Cloud {
    V foot;  // the can, where the puffs come from
    float made = 0, last = 0, puff_seconds = 0, seed = 0;
    int steps = 16;
    V aim;            // where the foot is going: the puffs' places, the foot moving to it smoothly
    float moved = 0;  // the clock when it last moved
};
constexpr size_t kMostClouds = 8;
constexpr float kCloudRadius = 6.1f;   // grown, its ball's, metres: a heap some 7.5 m across and 4.5 m high on the floor,
                                       // at least as much of the view as the game's own cloud
constexpr float kCloudGrows = 4.0f;    // seconds to its full width from the first puff (its height rises for 12)
constexpr float kCloudGather = 3.0f;   // a puff this near the last one's can is the same cloud, metres
constexpr float kCloudJoins = 4.0f;    // and this soon after it, seconds
constexpr float kCloudSinks = 0.3f;     // its foot this far below the can's puffs, which lie on the floor (the scene's depth
                                        // cuts off what is under it)
constexpr int kCloudKind = 12;
std::vector<Cloud> g_clouds;
constexpr int kExplosionBursts = 32, kSprayBursts = 32;  // each their own, so quick shots don't take an explosion's
std::array<Burst, kExplosionBursts + kSprayBursts> g_bursts;
int g_next_burst = 0, g_next_spray = 0;
std::vector<Mark> g_marks;
std::array<Jolted, 8> g_jolts;
size_t g_next_jolt = 0;
float g_clock = 0;  // seconds of play
constexpr float kBlastLightRise = 0.12f;

uint32_t Hash(uint32_t n) {
    n ^= n >> 16;
    n *= 0x7feb352du;
    n ^= n >> 15;
    n *= 0x846ca68bu;
    n ^= n >> 16;
    return n;
}
uint32_t g_rng = 0x9E3779B9u;
float Rnd() {
    g_rng = Hash(g_rng + 0x6D2B79F5u);
    return float(g_rng & 0xFFFFFF) / 16777216.0f;
}
V RndSphere() {
    float z = Rnd() * 2 - 1, a = Rnd() * 6.2831853f, r = std::sqrt(std::max(0.0f, 1 - z * z));
    return {r * std::cos(a), r * std::sin(a), z};
}

void Add(const Particle& p) {
    if (g_parts.size() < kMost) {
        g_parts.push_back(p);
        return;
    }
    g_parts[g_next] = p;
    g_next = (g_next + 1) % kMost;
}

// Remastered's group: count of a kind from a place, about a direction, speed (m/s), spread, size (m), life (s),
// jitter (m), speed's spread, size's spread, stagger (s)
struct Group {
    Kind kind;
    float count, speed, spread, size, life, jitter, speed_var, size_var, stagger;
    bool snow = false;
};

void Throw(const V& at, const V& dir, const float (&rgb)[3], const Group& g, int burst) {
    int n = int(std::clamp(g.count, 0.0f, 1024.0f));
    for (int i = 0; i < n; i++) {
        Particle p;
        p.kind = g.kind;
        p.snow = g.snow;
        p.burst = burst;
        p.pos = at + RndSphere() * (std::cbrt(Rnd()) * g.jitter);
        V d = Unit(dir + RndSphere() * g.spread + V{0, 1e-5f, 0});
        if (g.spread < 1.5f && Dot(d, dir) < 0) d = d - dir * (2 * Dot(d, dir));
        p.vel = d * (g.speed * (1 - g.speed_var * Rnd()));
        p.life = g.life * (0.6f + 0.8f * Rnd());
        p.size = std::clamp(g.size * (1 - g.size_var + 2 * g.size_var * Rnd()), 0.002f, 15.9f);
        p.age = -Rnd() * g.stagger;
        float shade = 0.85f + 0.3f * Rnd();
        for (int c = 0; c < 3; c++) p.rgb[c] = rgb[c] * shade;
        p.seed = Rnd();
        p.turn = p.seed * 6.2831853f;
        p.spin = (Rnd() < 0.5f ? -1.0f : 1.0f) * (p.kind == kChip ? 4.0f + 6.0f * Rnd() : p.kind == kSpark ? 0 : 0.15f + 0.3f * Rnd());
        Add(p);
    }
}

constexpr float kSparkColour[3] = {1, 0.7f, 0.4f}, kFireColour[3] = {1, 0.6f, 0.25f},
                kSmokeColour[3] = {0.42f, 0.41f, 0.4f}, kChipColour[3] = {0.3f, 0.28f, 0.26f},
                kDustColour[3] = {0.5f, 0.47f, 0.42f}, kGrey[3] = {0.55f, 0.55f, 0.55f};
constexpr V kUpward{0, 1, 0};

// the floor's height under a place, and which way it faces there: between the heights the rays found round the
// explosion, else the flat floor under it; -1e9 over a drop no ray found the bottom of
float Ground(const Burst& b, float x, float z, V& normal) {
    normal = kUpward;
    const fx::Room& r = b.room;
    if (!r.ground_known) return r.floor;
    constexpr int kN = fx::Room::kGround;
    constexpr float kStep = fx::Room::kGroundStep, kHalf = (kN - 1) * 0.5f, kNone = -1e8f;
    float gx = std::clamp((x - b.at.x) / kStep + kHalf, 0.0f, kN - 1.001f);
    float gz = std::clamp((z - b.at.z) / kStep + kHalf, 0.0f, kN - 1.001f);
    int i = int(gx), j = int(gz);
    float fx_ = gx - float(i), fz = gz - float(j);
    float h[4] = {r.ground[size_t(j * kN + i)], r.ground[size_t(j * kN + i + 1)], r.ground[size_t((j + 1) * kN + i)],
                  r.ground[size_t((j + 1) * kN + i + 1)]};
    float nearest = h[(fx_ < 0.5f ? 0 : 1) + (fz < 0.5f ? 0 : 2)];
    if (nearest < kNone) return -1e9f;
    for (float& c : h) {
        if (c < kNone) c = nearest;
    }
    float dx = ((h[1] - h[0]) * (1 - fz) + (h[3] - h[2]) * fz) / kStep;
    float dz = ((h[2] - h[0]) * (1 - fx_) + (h[3] - h[1]) * fx_) / kStep;
    normal = Unit({-dx, 1, -dz});
    float near = h[0] + (h[1] - h[0]) * fx_, far = h[2] + (h[3] - h[2]) * fx_;
    return near + (far - near) * fz;
}

float Way(const V& from, const Burst& b) {
    float a = std::atan2(from.z - b.at.z, from.x - b.at.x);
    return b.room.wall[size_t(int(std::floor(a / 6.2831853f * kWays + 0.5f) + kWays) % kWays)];
}

// sparks and chips off the floor, the ceiling and the walls round where they were thrown; smoke, dust and fire stop
// rising at the ceiling and spread along it, and dust stays off the floor
void Collide(Particle& p, V& v, float dt) {
    if (p.burst < 0) return;
    const Burst& b = g_bursts[size_t(p.burst)];
    V next = p.pos + v * dt;
    bool solid = p.kind == kSpark || p.kind == kChip;
    if (next.y > b.room.ceiling - 0.05f && v.y > 0) {
        v.y = solid ? -v.y * 0.3f : 0;
        if (!solid) v.x *= 1.02f, v.z *= 1.02f;
    }
    V flat{next.x - b.at.x, 0, next.z - b.at.z};
    float out = Length(flat);
    if (out > 1e-3f && out > Way(next, b) - 0.05f) {
        V n = flat * (-1 / out);  // back toward the middle
        float vn = Dot(v, n);
        if (vn < 0) v = v - n * ((solid ? 1.4f : 1.0f) * vn);
    }
    V up;
    float floor = Ground(b, next.x, next.z, up);
    if (p.kind == kDust && next.y < floor + 0.05f && v.y < 0) v.y = 0;
    if (!solid || next.y > floor + 0.02f) return;
    float vn = Dot(v, up);
    if (vn >= 0) {  // leaving a slope it went under
        p.pos.y = std::max(p.pos.y, floor + 0.02f);
        return;
    }
    if (p.kind == kSpark && p.bounced) {  // a spark's second bounce: gone
        p.age = p.life;
        return;
    }
    V vt = v - up * vn;
    v = vt * (p.kind == kSpark ? 0.7f : 0.45f) + up * (-vn * (p.kind == kSpark ? 0.45f : 0.3f));
    p.bounced = true;
    p.pos.y = floor + 0.02f;
    p.spin *= 0.5f;  // the floor takes its spin as it does its speed
    if (p.kind == kChip && Length(v) < 0.7f) v = {}, p.resting = true, p.spin = 0;
}

// a low ring of dust rolling out along the floor
void Ring(const V& floor, float s, int burst) {
    int n = int(22 * s);
    for (int i = 0; i < n; i++) {
        Particle p;
        p.kind = kDust;
        p.burst = burst;
        float a = (float(i) + Rnd() * 0.8f) / float(n) * 6.2831853f;
        V way{std::cos(a), 0, std::sin(a)};
        p.pos = floor + way * (0.3f * s * Rnd()) + V{0, 0.08f + 0.1f * Rnd(), 0};
        p.vel = way * ((3.2f + 2.0f * Rnd()) * std::sqrt(s)) + V{0, 0.25f * Rnd(), 0};
        p.life = 1.6f + 1.2f * Rnd();
        p.size = (0.3f + 0.25f * Rnd()) * s;
        p.age = -0.06f * Rnd();
        float shade = 0.85f + 0.3f * Rnd();
        for (int c = 0; c < 3; c++) p.rgb[c] = kDustColour[c] * shade;
        p.seed = Rnd();
        p.turn = p.seed * 6.2831853f;
        p.spin = (Rnd() < 0.5f ? -1.0f : 1.0f) * (p.kind == kChip ? 4.0f + 6.0f * Rnd() : p.kind == kSpark ? 0 : 0.15f + 0.3f * Rnd());
        Add(p);
    }
}

}  // namespace

void fx::Clear() {
    g_parts.clear();
    g_next = 0;
    g_marks.clear();
    g_clouds.clear();
    for (Jolted& j : g_jolts) j = {};
}

float fx::Clock() { return g_clock; }

void fx::Step(float dt) {
    if (!(dt > 0)) return;
    dt = std::min(dt, 0.1f);
    g_clock += dt;
    float T = g_clock, around = 0.6f + 0.5f * std::sin(T * 0.02f), breeze = 0.5f + 0.3f * std::sin(T * 0.27f);
    V wind{breeze * std::cos(around), 0, breeze * std::sin(around)};
    for (Particle& p : g_parts) {
        if (p.age >= p.life) continue;
        if (p.age < 0) {
            p.age += dt;
            continue;
        }
        float t = p.age / p.life;
        V acc{};
        float drag = 0.5f, windk = 0;
        switch (p.kind) {
        case kSpark: acc.y = -9.8f, drag = 0.7f; break;
        case kSmokePuff: acc.y = 0.9f * (1 - t), drag = 1.4f, windk = 1; break;
        case kFire: acc.y = 4.5f * (1 - t), drag = 3.0f, windk = 0.4f; break;
        case kChip: acc.y = -9.8f, drag = 0.15f; break;
        case kDust: acc.y = -0.35f, drag = 2.2f, windk = 0.7f; break;
        case kDrop: acc.y = -9.8f, drag = 0.4f; break;
        case kRipple: case kColumn: case kCrown: case kFlare: drag = 0; break;
        case kMist: acc.y = -0.2f, drag = 2.2f, windk = 0.7f; break;
        }
        if (p.kind == kSmokePuff || p.kind == kFire || p.kind == kDust || p.kind == kMist) {  // a slow swirl
            float h = p.seed * 6.2831853f, s = p.kind == kFire ? 1.2f : 0.5f;
            acc.x += std::sin(T * 1.3f + h) * s;
            acc.z += std::cos(T * 1.1f + h * 1.7f) * s;
        }
        V v = p.vel;
        if (!p.resting) {
            v = v + (wind * windk - v) * (1 - std::exp(-drag * dt)) + acc * dt;
            Collide(p, v, dt);
        }
        p.vel = v;
        p.pos = p.pos + v * dt;
        p.turn += p.spin * dt;
        p.age += dt;
        if (p.kind == kDrop && v.y < 0 && p.pos.y < p.water) p.age = p.life;  // back in the water
    }
    std::erase_if(g_marks, [](const Mark& m) { return g_clock - m.made > kMarkFull + kMarkFades; });
    std::erase_if(g_clouds, [](const Cloud& c) { return g_clock > c.last + c.puff_seconds; });
}

void fx::Burst(const float (&at)[3], float radius, const Room& room, bool scorch, float grow, float close, float brief) {
    V c{at[0], at[1], at[2]};
    if (!Finite(c) || !(radius > 0)) return;
    int id = g_next_burst;
    g_next_burst = (g_next_burst + 1) % kExplosionBursts;
    g_bursts[size_t(id)] = {c, room};
    // the sizes Remastered gives one of this radius
    // (smaller: a grenade's, radius 8, as big as the game's own fire and no more)
    float g = std::clamp(grow, 0.25f, 4.0f), rm = std::clamp(radius, 1.0f, 12.0f), s = std::clamp(rm / 10, 0.35f, 1.4f) * g;
    // close by, the fire and smoke a smaller, denser ball and the chips fewer, so they do not fill the eye's view; the
    // sparks, thin streaks, all there. A bigger one's sparks (grow) a little thicker and faster, to be seen further off
    float n = std::clamp(close, 0.1f, 1.0f), f = s * n, few = std::sqrt(n), g2 = std::sqrt(g);
    Throw(c, kUpward, kFireColour, {kFire, 70 * s * few, 3.4f * f, 1.6f, 0.6f * f, 0.85f * brief, 0.45f * f, 0.8f, 0.4f, 0.1f}, id);
    Throw(c, kUpward, kSmokeColour, {kSmokePuff, 24 * s * few, 1.4f * f, 1.2f, 0.7f * f, 4.0f * brief, 0.5f * f, 0.7f, 0.4f, 0.6f * brief}, id);
    Throw(c, kUpward, kSparkColour, {kSpark, 80 * s, 14.0f * g2, 1.6f, 0.02f * g2, 1.4f * brief, 0.3f, 0.7f, 0.3f, 0}, id);
    Throw(c, kUpward, kChipColour, {kChip, 36 * s * few, 9.0f, 1.0f, 0.028f * std::sqrt(s), 3.0f * brief, 0.3f * s, 0.7f, 0.5f, 0}, id);
    // what lies on the floor near it: the dust it blows along, the mark it leaves
    float above = c.y - room.floor;
    if (room.floor_known && above > -0.3f && above < std::max(1.6f, 0.4f * rm)) {
        V floor{c.x, room.floor, c.z};
        if (brief == 1) Ring(floor, f, id);  // low on the ground, as the fire close by
        if (scorch) {
            float r = std::clamp(0.2f * rm, 0.6f, 2.0f);
            std::erase_if(g_marks, [&](const Mark& m) { return Length(m.at - floor) < 0.3f * r; });  // over an old one
            if (g_marks.size() >= kMostMarks) g_marks.erase(g_marks.begin());
            V n = Unit({room.floor_normal[0], room.floor_normal[1], room.floor_normal[2]});
            g_marks.push_back({floor, n.y > 0.3f ? n : kUpward, r, g_clock, Rnd()});
        }
    }
}

// snow: drawn as chips and dust, but lit as the snow round where it was thrown from looks (particles_hlsl.h)
constexpr float kSnow[3] = {1, 1, 1};

void fx::Spray(const float (&at)[3], const float (&normal)[3]) {
    V c{at[0], at[1], at[2]}, n = Unit({normal[0], normal[1], normal[2]});
    if (!Finite(c) || !Finite(n) || Length(n) < 0.5f) return;
    int id = kExplosionBursts + g_next_spray;
    g_next_spray = (g_next_spray + 1) % kSprayBursts;
    for (Particle& p : g_parts) {  // a slot still in use (fast fire): its flakes end, not take this hit's floor
        if (p.burst == id) p.age = p.life;
    }
    Room room;
    if (n.y > 0.2f) {  // ground, flat or sloping: they land back along the plane it hit; off a wall they fall past it
        constexpr int kN = Room::kGround;
        constexpr float kHalf = (kN - 1) * 0.5f;
        room.floor = c.y, room.floor_known = true, room.ground_known = true;
        for (int j = 0; j < kN; j++) {
            for (int i = 0; i < kN; i++) {
                float dx = (float(i) - kHalf) * Room::kGroundStep, dz = (float(j) - kHalf) * Room::kGroundStep;
                room.ground[size_t(j * kN + i)] = c.y - (n.x * dx + n.z * dz) / n.y;
            }
        }
    }
    g_bursts[size_t(id)] = {c, room};
    V way = Unit(n + kUpward * 0.8f);
    c = c + n * 0.03f;
    Throw(c, way, kSnow, {kChip, 30, 3.4f, 0.45f, 0.011f, 1.1f, 0.03f, 0.65f, 0.7f, 0.03f, true}, id);
    Throw(c, way, kSnow, {kChip, 16, 1.8f, 0.7f, 0.007f, 0.8f, 0.04f, 0.6f, 0.7f, 0.05f, true}, id);
    Throw(c, way, kSnow, {kDust, 6, 1.3f, 0.45f, 0.07f, 0.7f, 0.04f, 0.6f, 0.4f, 0.02f, true}, id);
    // and a sploosh: a column of powder, slowing as it goes, with flakes shot through it; straight up off the ground,
    // out off a wall or a ceiling
    V out = n.y > 0.5f ? kUpward : way, from = c + out * 0.06f;
    Throw(from, out, kSnow, {kDust, 10, 4.2f, 0.14f, 0.05f, 0.85f, 0.03f, 0.75f, 0.4f, 0.04f, true}, id);
    Throw(from, out, kSnow, {kChip, 18, 5.0f, 0.13f, 0.009f, 1.3f, 0.03f, 0.6f, 0.7f, 0.03f, true}, id);
}

void fx::Splash(const float (&at)[3], float size) {
    V c{at[0], at[1], at[2]};
    if (!Finite(c) || !std::isfinite(size)) return;
    float s = std::clamp(size, 0.5f, 7.0f), root = std::sqrt(s);
    constexpr float kWhite[3] = {1, 1, 1};  // the shader lights water from the scene round it
    auto make = [&](Kind kind, V pos, V vel, float life, float size_, float age) {
        Particle p;
        p.kind = kind;
        p.pos = pos;
        p.vel = vel;
        p.life = life;
        p.size = size_;
        p.age = age;
        p.water = c.y;
        for (int k = 0; k < 3; k++) p.rgb[k] = kWhite[k];
        p.seed = Rnd();
        p.turn = p.seed * 6.2831853f;
        Add(p);
    };
    // the water thrown up in one: a column and the crown round its foot, and for a blast a few lesser jets about it
    float width = 0.05f * s * root + 0.03f;
    make(kColumn, c, {}, 0.75f * root, width, 0);
    make(kCrown, c, {}, 0.5f * root, width * 1.6f, 0);
    for (int i = 0, n = s > 2 ? 3 : 0; i < n; i++) {
        float a = (float(i) + Rnd() * 0.6f) / float(n) * 6.2831853f;
        V off = V{std::cos(a), 0, std::sin(a)} * (width * (1.2f + Rnd()));
        make(kColumn, c + off, {}, 0.55f * root * (0.8f + 0.3f * Rnd()), width * (0.4f + 0.2f * Rnd()), -0.05f * Rnd());
    }
    // what breaks off it: drops flung up and out, falling back in
    int drops = int(7 * s);
    for (int i = 0; i < drops; i++) {
        float a = Rnd() * 6.2831853f, out = 0.3f + 0.6f * Rnd(), high = i % 3 == 0 ? 1.5f : 1.0f;
        V way = Unit({std::cos(a) * out, 1.0f, std::sin(a) * out});
        make(kDrop, c + V{std::cos(a), 0, std::sin(a)} * (width * Rnd()), way * ((1.6f + 1.6f * Rnd()) * root * high),
             1.5f, (0.01f + 0.012f * Rnd()) * root, -0.05f - 0.15f * Rnd());
    }
    for (int i = 0, n = int(2 * s); i < n; i++) {
        V way = RndSphere() * 0.3f + V{0, 0.4f + 0.4f * Rnd(), 0};
        make(kMist, c + V{0, 0.1f * s, 0}, way * root, 0.9f + 0.5f * Rnd(), (0.08f + 0.06f * Rnd()) * s, -0.1f * Rnd());
    }
    // waves spreading over the water, one after another
    for (int i = 0; i < 3; i++) {
        make(kRipple, c + V{0, 0.01f, 0}, {}, 1.2f + 0.4f * float(i), (0.6f + 0.4f * float(i)) * s, -0.18f * float(i));
    }
}

void fx::Douse(const float (&at)[3], float radius) {
    constexpr float kJustMade = 0.4f;  // s
    V c{at[0], at[1], at[2]};
    for (Particle& p : g_parts) {
        bool fiery = p.kind == kSpark || p.kind == kSmokePuff || p.kind == kFire;
        if (fiery && p.age < kJustMade && Length(p.pos - c) < radius) p.age = p.life;
    }
}

void fx::Jolt(const float (&at)[3], float radius) {
    V c{at[0], at[1], at[2]};
    if (!Finite(c) || !(radius > 0)) return;
    g_jolts[g_next_jolt] = {c, std::clamp(radius, 1.0f, 12.0f), g_clock};
    g_next_jolt = (g_next_jolt + 1) % g_jolts.size();
}

void fx::Puff(const float (&at)[3], float size, bool smoke) {
    V c{at[0], at[1], at[2]};
    if (!Finite(c) || !std::isfinite(size)) return;
    float sm = std::clamp(std::abs(size), 0.2f, 4.0f);
    if (smoke) Throw(c, kUpward, kGrey, {kSmokePuff, 1, 0.5f, 0.5f, 0.5f * sm, 3.0f, 0.2f * sm, 0.5f, 0.3f, 0}, -1);
    else Throw(c, kUpward, kFireColour, {kFire, 1, 1.0f, 0.5f, 0.5f * sm, 0.6f, 0.2f * sm, 0.5f, 0.3f, 0}, -1);
}

void fx::GunSmoke(const float (&at)[3], const float (&way)[3]) {
    const V c{at[0], at[1], at[2]}, w = Unit({way[0], way[1], way[2]});
    if (!Finite(c) || !Finite(w)) return;
    constexpr float kPale[3] = {0.80f, 0.79f, 0.76f};
    // gone as fast as a muzzle flash
    Throw(c, w, kPale, {kDust, 16, 9.0f, 0.22f, 0.045f, 0.10f, 0.012f, 0.85f, 0.35f, 0}, -1);
    Throw(c + w * 0.06f, w, kPale, {kSmokePuff, 9, 5.0f, 0.45f, 0.06f, 0.14f, 0.03f, 0.8f, 0.4f, 0}, -1);
}

void fx::Sparks(const float (&at)[3], const float (&normal)[3]) {
    const V c{at[0], at[1], at[2]}, n = Unit({normal[0], normal[1], normal[2]});
    if (!Finite(c) || !Finite(n)) return;
    constexpr float kElectric[3] = {0.72f, 0.88f, 1.0f}, kPale[3] = {0.55f, 0.57f, 0.60f};
    Throw(c + n * 0.03f, n, kSparkColour, {kSpark, 34, 3.6f, 0.75f, 0.006f, 0.55f, 0.03f, 0.8f, 0.4f, 0.10f}, -1);
    Throw(c + n * 0.03f, n, kElectric, {kSpark, 16, 4.6f, 0.9f, 0.007f, 0.22f, 0.04f, 0.7f, 0.4f, 0.16f}, -1);
    Throw(c + n * 0.05f, Unit(n + V{0, 0.8f, 0}), kPale, {kSmokePuff, 5, 0.45f, 0.4f, 0.07f, 0.9f, 0.04f, 0.6f, 0.4f, 0.15f}, -1);
}

void fx::FarFlash(const float (&at)[3]) {
    Particle p;
    p.kind = kFlare;
    p.pos = {at[0], at[1], at[2]};
    if (!Finite(p.pos)) return;
    p.life = 0.18f, p.size = 0.7f, p.turn = Rnd() * 6.2831853f, p.resting = true;
    Add(p);
}

void fx::SmokeCloud(const float (&at)[3], float puff_seconds, int steps) {
    V c{at[0], at[1], at[2]};
    if (!Finite(c) || !std::isfinite(puff_seconds)) return;
    puff_seconds = std::clamp(puff_seconds, 5.0f, 120.0f);  // never gone at once
    for (Cloud& k : g_clouds) {
        // a slow frame rate puts puffs far apart in seconds: a new cloud for each made it jump about
        if (g_clock - k.last < kCloudJoins && Length(k.foot - c) < kCloudGather) {
            // the can rolls on: the cloud follows it slowly. Set to each puff's place it jumped about, the more so as
            // the grenade's own puffs and their copies after it (explosions.cpp) come from places a little apart
            // (a step at each puff shifted all of its detail at once, a flicker every quarter second: now the foot
            // only goes there smoothly, in fx::Draw)
            k.aim = k.aim + (c - k.aim) * 0.05f;
            k.last = g_clock, k.puff_seconds = puff_seconds, k.steps = steps;
            return;
        }
    }
    if (g_clouds.size() >= kMostClouds) g_clouds.erase(g_clouds.begin());
    g_clouds.push_back({c, g_clock, g_clock, puff_seconds, Rnd(), steps, c, g_clock});
}

void fx::Draw(Params base, ToView to_view) {
    struct Seen {
        float z;
        uint32_t i;
    };
    static std::vector<Seen> seen;
    seen.clear();
    for (uint32_t i = 0; i < g_parts.size(); i++) {
        const Particle& p = g_parts[i];
        if (p.age < 0 || p.age >= p.life) continue;
        float v[3];
        to_view({p.pos.x, p.pos.y, p.pos.z}, 1, v);
        if (v[2] < 0.12f || v[2] > 400) continue;
        seen.push_back({v[2], i});
    }
    const uint32_t first_cloud = uint32_t(g_parts.size());
    for (uint32_t i = 0; i < g_clouds.size(); i++) {
        Cloud& k = g_clouds[i];
        // the foot to where the puffs come from at no more than 20 cm a second (once a frame: each view draws)
        V to = k.aim - k.foot;
        float far = Length(to), most = 0.2f * std::max(g_clock - k.moved, 0.0f);
        k.foot = far > most ? k.foot + to * (most / far) : k.aim;
        k.moved = g_clock;
        float v[3];
        to_view({k.foot.x, k.foot.y, k.foot.z}, 1, v);
        if (v[2] < -2 * kCloudRadius || v[2] > 400) continue;
        seen.push_back({std::max(v[2], 0.0f), first_cloud + i});
    }
    if (seen.empty()) return;
    // the nearest if there are too many, then far to near, so smoke blends over what is behind it
    std::sort(seen.begin(), seen.end(), [](const Seen& a, const Seen& b) { return a.z < b.z; });
    if (seen.size() > kMostDrawn) seen.resize(kMostDrawn);
    std::reverse(seen.begin(), seen.end());
    // the rings first, far to near: they lie on the water, under all a splash throws up. A ring is the water under it
    // bent (the scene before this pass, without the particles), so one drawn after a column, a crown or drops at about
    // its own distance painted the water back over them
    std::stable_partition(seen.begin(), seen.end(), [&](const Seen& s) { return s.i < first_cloud && g_parts[s.i].kind == kRipple; });
    static std::vector<float> all;
    all.assign(base.begin(), base.end());
    all[9] = gpu::kAoParticles;
    all[11] = float(seen.size());
    float* light = &all[gpu::kOcclusionParams];
    light[0] = light[1] = light[2] = 0.75f;
    for (const Seen& s : seen) {
        if (s.i >= first_cloud) {
            // its size and how thick: growing from a small one while the can puffs, thinning out over the last third
            // of its puffs' life once it is done, a little drift up as it goes
            const Cloud& k = g_clouds[s.i - first_cloud];
            float age = g_clock - k.made, since = g_clock - k.last;
            float u = std::clamp(age / kCloudGrows, 0.0f, 1.0f);
            float radius = kCloudRadius * (0.35f + 0.65f * u * (2 - u));
            float thick = std::clamp(age * 2.5f, 0.0f, 1.0f) * std::clamp((k.puff_seconds - since) / (k.puff_seconds / 3), 0.0f, 1.0f);
            // the ball's middle above the floor so the floor cuts it at 0.3 of its radius below (particles_hlsl.h)
            V mid = k.foot + V{0, radius * 0.3f - kCloudSinks, 0};
            float at[3], up[3], x[3];
            to_view({mid.x, mid.y, mid.z}, 1, at);
            to_view({0, 1, 0}, 0, up);
            to_view({1, 0, 0}, 0, x);  // with up, the cloud's frame: the world's, whichever way the view turns
            // x's last part as its sign on how thick (moved past 0 by 1), the seed under the steps
            const float q[12] = {at[0], at[1], at[2], float(kCloudKind) * 16 + radius, up[0], up[1], up[2], x[0],
                                 std::min(age, 600.0f), x[1], (x[2] < 0 ? -1.0f : 1.0f) * (1 + thick),
                                 float(k.steps) + k.seed * 0.9f};
            all.insert(all.end(), q, q + 12);
            continue;
        }
        const Particle& p = g_parts[s.i];
        float at[3], way[3];
        to_view({p.pos.x, p.pos.y, p.pos.z}, 1, at);
        to_view({p.vel.x, p.vel.y, p.vel.z}, 0, way);
        float size = p.resting && p.kind != kFlare ? p.size * 0.6f : p.size;  // a chip lying flat shows less of itself
        float col[3] = {p.rgb[0], p.rgb[1], p.rgb[2]};
        if (p.kind == kRipple) {  // flat on the water: the world's x and z in the view in place of colour and motion
            to_view({1, 0, 0}, 0, way);
            to_view({0, 0, 1}, 0, col);
        }
        int kind = p.kind;
        if (p.snow && p.burst >= 0) {  // where it came from, for its light
            const V& from = g_bursts[size_t(p.burst)].at;
            to_view({from.x, from.y, from.z}, 1, col);
            kind += kSnowKinds;
        }
        if (p.kind == kColumn || p.kind == kCrown) to_view({0, 1, 0}, 0, col);  // standing up: the world's up
        const float q[12] = {at[0], at[1], at[2], float(kind) * 16 + size, col[0], col[1], col[2],
                             p.age / p.life, way[0], way[1], way[2], p.turn};
        all.insert(all.end(), q, q + 12);
    }
    d3d::Occlusion(all.data(), uint32_t(all.size() / 4));
}

void fx::DrawScorches(Params p, ToView to_view) {
    if (g_marks.empty()) return;
    struct Seen {
        float away;
        size_t i;
    };
    std::array<Seen, kMostMarks> seen;
    size_t count = 0;
    for (size_t i = 0; i < g_marks.size() && count < seen.size(); i++) {
        float v[3];
        to_view({g_marks[i].at.x, g_marks[i].at.y, g_marks[i].at.z}, 1, v);
        float away = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (v[2] < -g_marks[i].radius || away > 150) continue;
        seen[count++] = {away, i};
    }
    if (!count) return;
    std::sort(seen.begin(), seen.begin() + count, [](const Seen& a, const Seen& b) { return a.away < b.away; });
    count = std::min(count, kMarksDrawn);
    p[9] = gpu::kAoScorch;
    p[11] = float(count);
    float* more = &p[gpu::kOcclusionParams];
    to_view({0, 1, 0}, 0, more);
    to_view({1, 0, 0}, 0, more + 4);
    to_view({0, 0, 1}, 0, more + 8);
    for (size_t n = 0; n < count; n++) {
        const Mark& m = g_marks[seen[n].i];
        float* o = more + 12 + n * 8;
        to_view({m.at.x, m.at.y, m.at.z}, 1, o);
        o[3] = m.radius;
        float age = g_clock - m.made;
        o[4] = 0.8f * std::clamp(1 - (age - kMarkFull) / kMarkFades, 0.0f, 1.0f) * std::min(1.0f, age * 8 + 0.3f);
        o[5] = m.seed;
        o[6] = m.normal.x;
        o[7] = m.normal.z;
    }
    d3d::Occlusion(p.data(), gpu::kOcclusionRects + 3 + uint32_t(count) * 2);
}

float fx::Closeness(const float (&eye)[3]) {
    V e{eye[0], eye[1], eye[2]};
    float most = 0;
    for (const Jolted& j : g_jolts) {
        float since = g_clock - j.when;
        if (since < 0 || since > kShakeSeconds) continue;
        // full within a few metres of a big one, nothing past some eight radii
        float near = 1 - std::clamp((Length(e - j.at) - j.radius) / (7 * j.radius + 4), 0.0f, 1.0f);
        float size = std::clamp(j.radius / 6, 0.3f, 1.0f);
        most = std::max(most, near * near * size * (1 - since / kShakeSeconds));
    }
    return most;
}

bool fx::Shake(const float (&eye)[3], float (&turn)[3]) {
    float k = Closeness(eye);
    if (k <= 1e-4f) return false;
    float a = kShakeMost * k, t = g_clock;
    turn[0] = a * (std::sin(t * 61) * 0.6f + std::sin(t * 37 + 1.3f) * 0.4f);
    turn[1] = a * (std::sin(t * 53 + 2.1f) * 0.6f + std::sin(t * 29 + 0.4f) * 0.4f);
    turn[2] = a * 0.4f * std::sin(t * 43 + 0.7f);
    return true;
}

float fx::BlastLight(float t) {
    if (t <= 0 || t >= kBlastLightSeconds) return 0;
    if (t < kBlastLightRise) {
        float u = t / kBlastLightRise;
        return u * u * (3 - 2 * u);
    }
    float u = (t - kBlastLightRise) / (kBlastLightSeconds - kBlastLightRise);
    return (1 - u) * (1 - u);
}
