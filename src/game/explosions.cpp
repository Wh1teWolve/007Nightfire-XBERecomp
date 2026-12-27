// IMPROVED EXPLOSIONS and EXPLOSION SHAKE in the missions on foot; what explosions throw and leave is common/explosion_fx.cpp.
// Each explosion (0x690A0) gets ten rays of the level's round it, for its floor, its ceiling and the walls eight ways
// round, and 81 down onto the ground about it for what falls to land on, slopes and steps as they are; the game's fire and smoke sprites (0xCD140: rockets' trails, burning characters, the explosions' own) are made
// invisible and stand for a puff or a flame of ours now and then. The views drawn near one shake a little.
#include "game/explosions.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

#include "common/explosion_fx.h"
#include "common/options.h"
#include "dsound/dsound.h"
#include "game/bones.h"
#include "game/fpsfixes/step.h"
#include "game/impacts.h"
#include "game/level_start.h"
#include "game/scene_pass.h"
#include "kernel/memory.h"

namespace {

using bones::V;
using kernel::G;
using kernel::R32;

constexpr uint32_t kLevel = 0x1F658C;
constexpr uint32_t kDrawnFrame = 0x1F65BC;  // counts the passes over the screen
constexpr uint32_t kSmoke = 0x200001F, kFireball = 0x20008BC, kFlame = 0x200026E;  // the sprites' textures
constexpr float kReach = 12;  // the rays round an explosion, metres
constexpr int kWays = 8;
constexpr float kGroundAbove = 2.5f;  // where the rays for the ground round one start, over it
constexpr float kGroundDepth = 12;    // and how far down they go
constexpr uint32_t kViews = 0x1F661C;  // the local players'
constexpr uint32_t kViewPosition = 0xB8;
constexpr uint32_t kViewZoom = 0xF4;
constexpr uint32_t kViewWorld = 0x108;  // the camera the view is drawn from (0xDD950): its right, up and ahead, 4 floats apart, then its place
constexpr size_t kWorldFloats = 15;
constexpr uint32_t kPlayerObjects = 0x1F6654;

uint32_t g_level = 0, g_drawn = 0;

// the objects the game shows an explosion with, made about the time it goes off: of type 0, flagged so (no other
// object in a level is)
constexpr uint32_t kFirstObject = 0x1DF34C, kNextObject = 0x14, kObjectType = 0xDB;
constexpr uint32_t kObjectFlags = 0xCC, kObjectHidden = 0x10, kBlastShow = 0x229;
constexpr uint32_t kBlastShowAlso = 0x8000;  // on its big glow at times
constexpr uint32_t kObjectSize = 0xC4;
constexpr int kMostObjects = 8192;
constexpr float kShowSeconds = 3.0f;  // how long the show lasts, at the most
struct Drowned {
    V at;
    float radius = 0;
    std::chrono::steady_clock::time_point when;
    std::chrono::milliseconds after{0};  // for a small round's, which is no water's: the game's show is cut short
};
std::array<Drowned, 12> g_drowned;
size_t g_next_drowned = 0;

bool NearDrowned(const V& at) {
    auto now = std::chrono::steady_clock::now();
    for (const Drowned& d : g_drowned) {
        if (d.radius > 0 && !d.after.count() && now - d.when < std::chrono::duration<float>(kShowSeconds) && bones::Length(at - d.at) < d.radius) return true;
    }
    return false;
}

std::chrono::steady_clock::time_point g_stepped;

bool Wanted() { return game::Opt().explosions || game::Opt().explosion_shake; }

// the frame's step, once whatever the views; a new level or a long stop (a load) clears them
void Advance() {
    auto now = std::chrono::steady_clock::now();
    uint32_t level = R32(kLevel);
    if (level != g_level || now - g_stepped > std::chrono::seconds(2)) fx::Clear();
    g_level = level;
    g_stepped = now;
    uint32_t drawn = R32(kDrawnFrame);
    if (drawn == g_drawn) return;
    g_drawn = drawn;
    fx::Step(bones::FrameSeconds());
}

bool Place(uint32_t at, V& out) {
    if (at < 0x10000) return false;
    out = G<V>(at);
    return bones::Finite(out) && std::abs(out.x) < 1e6f && std::abs(out.y) < 1e6f && std::abs(out.z) < 1e6f;
}

void Out(const float (&world)[3], float w, float* out) { game::ToView(world, w, out); }

// the nearest local player's view to a place, metres
float NearestView(const V& at) {
    float best = 1e9f;
    for (uint32_t i = 0; i < 4; i++) {
        uint32_t view = R32(kViews + i * 4), player = R32(kPlayerObjects + i * 4);
        if (!view || !player) continue;
        best = std::min(best, bones::Length(G<V>(view + kViewPosition) - at));
    }
    return best;
}


}  // namespace

bool game::Explode(X86Context& ctx, uint32_t owner, const float (&at)[3], float radius, bool pop) {
    if (!(radius > 0)) return false;
    V c{at[0], at[1], at[2]};
    if (!bones::Finite(c)) return false;
    // one an explosion under water sets off nearby (a barrel, a mine): drowned with it
    bool chained = NearDrowned(c);
    if (chained || game::SplashBlast(ctx, owner, at, radius) >= game::kInWater) {
        g_drowned[g_next_drowned] = {c, radius, std::chrono::steady_clock::now(), {}};
        g_next_drowned = (g_next_drowned + 1) % g_drowned.size();
        game::HideUnderWaterBlasts();
        if (Opt().spatial_sound) dsound::Boom(0.5f * (1 - std::clamp((NearestView(c) - radius) / (8 * radius + 10), 0.0f, 1.0f)));
        if (Wanted()) Advance();
        if (Opt().explosion_shake && Wanted()) fx::Jolt(at, radius * 0.5f);
        fx::Douse(at, radius);
        return true;
    }
    if (pop) {
        constexpr float kShow = 1;  // metres from it
        g_drowned[g_next_drowned] = {c, kShow, std::chrono::steady_clock::now(), std::chrono::milliseconds(120)};
        g_next_drowned = (g_next_drowned + 1) % g_drowned.size();
    }
    // the bass of it, the nearer the deeper (3D SOUND, in 5.1)
    if (Opt().spatial_sound && !pop) dsound::Boom(1 - std::clamp((NearestView(c) - radius) / (8 * radius + 10), 0.0f, 1.0f));
    if (!Wanted()) return false;
    Advance();
    if (Opt().explosion_shake && !pop) fx::Jolt(at, radius);
    if (!Opt().explosions) return false;
    uint32_t room = owner >= 0x10000 ? R32(owner + bones::kRoom) : 0;
    if (room < 0x10000) room = bones::RoomAt(ctx, c);
    fx::Room found;
    if (room >= 0x10000) {
        V from = c + V{0, 0.3f, 0};
        auto reach = [&](V way) {
            bones::Hit h = bones::RayFrom(ctx, room, from, from + way * kReach, bones::kLevelOnly);
            return h.met ? std::optional<V>(h.at) : std::nullopt;
        };
        bones::Hit down = bones::RayFrom(ctx, room, from, from + V{0, -kReach, 0}, bones::kLevelOnly);
        if (down.met) {
            found.floor = down.at.y, found.floor_known = true;
            found.floor_normal[0] = down.normal.x, found.floor_normal[1] = down.normal.y, found.floor_normal[2] = down.normal.z;
        }
        if (auto up = reach({0, 1, 0})) found.ceiling = up->y;
        for (int i = 0; i < kWays; i++) {
            float a = float(i) / kWays * 6.2831853f;
            V way{std::cos(a), 0, std::sin(a)};
            if (auto w = reach(way)) found.wall[size_t(i)] = bones::Length(V{w->x - c.x, 0, w->z - c.z});
        }
        // the ground round it, down from a little above it (under the ceiling), for what falls to land on
        if (found.floor_known) {
            constexpr int kN = fx::Room::kGround;
            float top = std::min(found.ceiling - 0.05f, std::max(c.y, found.floor) + kGroundAbove);
            for (int j = 0; j < kN; j++) {
                for (int i = 0; i < kN; i++) {
                    V a{c.x + (float(i) - (kN - 1) * 0.5f) * fx::Room::kGroundStep, top,
                        c.z + (float(j) - (kN - 1) * 0.5f) * fx::Room::kGroundStep};
                    bones::Hit h = bones::RayFrom(ctx, room, a, a - V{0, kGroundDepth, 0}, bones::kLevelOnly);
                    found.ground[size_t(j * kN + i)] = h.met ? h.at.y : -1e9f;
                }
            }
            found.ground_known = true;
        }
    }
    if (!pop) return fx::Burst(at, radius, found, true), false;
    constexpr float kGrow = 1.15f, kClose = 0.25f, kBrief = 0.18f;  // a bigger flash than its radius has, gone at once
    fx::Burst(at, radius, found, false, kGrow, kClose, kBrief);
    return false;
}

bool game::UnderWaterBlastLight(const float (&at)[3]) {
    constexpr float kNear = 1.5f;  // m: the game puts its light about half a metre off the explosion
    const auto now = std::chrono::steady_clock::now();
    for (const Drowned& d : g_drowned) {
        if (d.radius > 0 && now - d.when >= d.after && bones::Length(V{at[0], at[1], at[2]} - d.at) < kNear) return true;
    }
    return false;
}

void game::HideUnderWaterBlasts() {
    auto now = std::chrono::steady_clock::now();
    bool any = false;
    for (Drowned& d : g_drowned) {
        if (d.radius > 0 && now - d.when > std::chrono::duration<float>(kShowSeconds)) d.radius = 0;
        any = any || d.radius > 0;
    }
    if (!any) return;
    int n = 0;
    for (uint32_t o = R32(kFirstObject); o >= 0x10000 && n < kMostObjects; o = R32(o + kNextObject), n++) {
        uint32_t flags = R32(o + kObjectFlags);
        if (G<uint8_t>(o + kObjectType) || (flags & ~(kObjectHidden | kBlastShowAlso)) != kBlastShow) continue;
        for (const Drowned& d : g_drowned) {
            if (d.radius > 0 && now - d.when >= d.after && bones::Length(G<V>(o + bones::kPosition) - d.at) < d.radius) {
                // the flag alone the game does not always heed: nothing to draw either
                kernel::W32(o + kObjectFlags, flags | kObjectHidden);
                G<float>(o + kObjectSize) = 0;
                break;
            }
        }
    }
}

bool g_hit_flash = false;  // a hit's flash is being made: the fireball's sprite, but a spark

void game::HitFlash(bool making) { g_hit_flash = making; }

// The smoke grenade's cloud: the game's own, a puff every few frames for some 5 s from where the grenade lies, which
// then sinks away. His ask: four times as long. Each puff it makes is remembered, and made again in turn from where it
// lay, for three times as long again once the grenade is gone (each rises out of sight a few seconds after it is made:
// a longer life only takes it higher).
namespace {
constexpr uint32_t kSmokeGrenade = 0x217DB;  // where the game's puffs are made, returned to
constexpr uint32_t kFrame = 0x1F65B4;        // the game's count of frames drawn: changes when it is not paused
// a clock of 60 fps frames, by which its puffs are timed (the frames drawn ran it faster past 60 fps: at 260 the
// gap between the can's puffs, now on 60 fps frames, looked like the can had stopped, and no copies were made)
double g_ticks = 0;
uint32_t Ticks() { return uint32_t(g_ticks); }
constexpr uint32_t kSmokeLonger = 3;         // times its own, after it
constexpr uint32_t kSmokeGone = 30;          // frames without a puff: the grenade has stopped
constexpr float kSinks = 0.3f;               // metres lower than it lay: it is sinking away
struct Puff {
    V way, pull;                      // its speed and how that changes
    std::array<uint32_t, 8> rest{};   // the rest of what it was made with: size, texture, colours, life...
};
struct SmokeCloud {
    uint32_t starts = 0, room = 0;  // LevelStarts() when made
    V at{};
    std::vector<Puff> puffs;
    uint32_t first = 0, last = 0;  // frames of the game's first and last puff
    uint32_t next = 0;             // of the next of ours
    size_t made = 0;
};
std::vector<SmokeCloud> g_smoke;
bool g_making_smoke = false;

void RememberPuff(X86Context& ctx) {
    const uint32_t frame = Ticks(), place = R32(ctx.esp + 8), way = R32(ctx.esp + 0xC), pull = R32(ctx.esp + 0x10);
    if (!place || !way || !pull) return;
    const V at = G<V>(place);
    if (!bones::Finite(at)) return;
    SmokeCloud* cloud = nullptr;
    // across the floor only: the can sinks through it as it puffs (some 3.5 s after it lands it falls away, at any
    // frame rate), which split its cloud in two
    for (SmokeCloud& c : g_smoke)
        if (c.starts == game::LevelStarts() && frame - c.last < kSmokeGone && std::hypot(c.at.x - at.x, c.at.z - at.z) < 3) cloud = &c;
    if (!cloud) cloud = &g_smoke.emplace_back(SmokeCloud{game::LevelStarts(), R32(ctx.esp + 4), at, {}, frame, frame});
    Puff p{G<V>(way), G<V>(pull)};
    for (uint32_t i = 0; i < p.rest.size(); i++) p.rest[i] = R32(ctx.esp + 0x14 + i * 4);
    cloud->puffs.push_back(p);
    cloud->last = frame;
    // where it lies, not where it sinks to as it goes
    if (at.y > cloud->at.y - kSinks) {
        cloud->at = at, cloud->room = R32(ctx.esp + 4);
    } else {
        // and a puff from under the floor comes from where it lay instead: half its puffs were made underground,
        // unseen, the cloud the smaller and thinner for it
        static const uint32_t lay = mem::AllocSystem(sizeof(V));
        G<V>(lay) = cloud->at;
        kernel::W32(ctx.esp + 4, cloud->room);
        kernel::W32(ctx.esp + 8, lay);
    }
}
}  // namespace

void game::SmokeFrame(X86Context& ctx) {
    static uint32_t seen = 0;
    if (R32(kFrame) == seen) return;  // paused
    seen = R32(kFrame);
    g_ticks += G<float>(game::kStepScale);
    if (g_smoke.empty()) return;
    const uint32_t frame = Ticks();
    static const uint32_t place = mem::AllocSystem(3 * sizeof(V));
    std::erase_if(g_smoke, [&](SmokeCloud& c) {
        // another level, or the same begun again: its room is gone, and a puff put in it wrote to freed memory
        if (c.starts != game::LevelStarts() || frame < c.last || c.puffs.empty()) return true;
        if (frame - c.last < kSmokeGone) return false;
        const uint32_t took = c.last - c.first, every = std::max<uint32_t>(took / std::max<uint32_t>(uint32_t(c.puffs.size()) - 1, 1), 1);
        if (!c.next) c.next = c.last + every;
        if (frame > c.last + took * kSmokeLonger) return true;
        while (c.next <= frame) {
            c.next += every;
            const Puff& p = c.puffs[c.made++ % c.puffs.size()];
            G<V>(place) = c.at, G<V>(place + sizeof(V)) = p.way, G<V>(place + 2 * sizeof(V)) = p.pull;
            const X86Context before = ctx;
            g_making_smoke = true;
            kernel::CallGuest(ctx, 0xCD140, {c.room, place, place + uint32_t(sizeof(V)), place + 2 * uint32_t(sizeof(V)), p.rest[0], p.rest[1],
                                             p.rest[2], p.rest[3], p.rest[4], p.rest[5], p.rest[6], p.rest[7]});
            g_making_smoke = false;
            ctx = before;
        }
        return false;
    });
}

bool game::TakeSprite(X86Context& ctx) {
    // the smoke grenade's puffs, its own and the copies made after it, are the game's (or the volume's,
    // smoke_volume.cpp): our own puffs in their place were never seen
    if (g_making_smoke) return false;
    if (R32(ctx.esp) == kSmokeGrenade) {
        RememberPuff(ctx);
        return false;
    }
    if (!Opt().explosions || g_hit_flash) return false;
    uint32_t texture = R32(ctx.esp + 0x1C);
    bool smoke = texture == kSmoke, fire = texture == kFireball || texture == kFlame;
    if (!smoke && !fire) return false;
    Advance();
    static uint32_t count = 0;
    V at;
    float size = G<float>(ctx.esp + 0x18);
    if (++count % (smoke ? 3 : 2) == 0 && Place(R32(ctx.esp + 8), at)) fx::Puff({at.x, at.y, at.z}, size, smoke);
    return true;
}

void game::RocketSmoke(X86Context& ctx, uint32_t room, const float (&from)[3], const float (&to)[3]) {
    constexpr float kApart = 0.45f, kSize = 0.5f, kMostPuffs = 12;
    const V a{from[0], from[1], from[2]}, b{to[0], to[1], to[2]};
    if (!bones::Finite(a) || !bones::Finite(b)) return;
    if (Opt().explosions) {
        Advance();
        const float n = std::min(std::ceil(bones::Length(b - a) / kApart), kMostPuffs);
        for (float i = 0; i < n; i++) {
            const V at = a + (b - a) * (i / n);
            fx::Puff({at.x, at.y, at.z}, kSize, true);
        }
        return;
    }
    // as the missions' rockets have it, which the game leaves out of matches
    static const uint32_t place = mem::AllocSystem(2 * sizeof(V));
    G<V>(place) = b;
    const uint32_t still = place + uint32_t(sizeof(V));  // it neither moves nor speeds up
    G<V>(still) = {};
    const X86Context before = ctx;
    kernel::CallGuest(ctx, 0xCD140, {room, place, still, still, 0x3DCCCCCD, 0x3F000000, kSmoke, 7, 0x404040FF, 0x40404001, 0x78, 0});
    ctx = before;
}

void game::GunSmoke(const float (&from)[3], const float (&way)[3]) {
    Advance();
    fx::GunSmoke(from, way);
}

void game::SniperFlash(uint32_t record, uint32_t origin) {
    constexpr uint32_t kFlags = 0x68, kSniperRifle = 0x400000, kChainReaction = 0x0700000C, kChainReactionTwo = 0x0700000D;
    const uint32_t level = R32(kLevel);
    if ((level != kChainReaction && level != kChainReactionTwo) || !record || !origin || !(R32(record + kFlags) & kSniperRifle)) return;
    Advance();
    fx::FarFlash({G<float>(origin), G<float>(origin + 4), G<float>(origin + 8)});
}

// no size, no colour: alpha blended, added or taken away alike, it shows nothing; the game keeps it as it was made
void game::HideSprite(uint32_t sprite) {
    constexpr uint32_t kSize = 0xC4, kColour = 0xDF, kData = 0xBC;
    constexpr uint32_t kColourSteps = 0x0C, kColourNow = 0x1C, kSizeStep = 0x30;
    if (sprite < 0x10000) return;
    G<float>(sprite + kSize) = 0;
    for (uint32_t i = 0; i < 4; i++) G<uint8_t>(sprite + kColour + i) = 0;
    uint32_t data = R32(sprite + kData);
    if (data < 0x10000) return;
    for (uint32_t i = 0; i < 4; i++) G<float>(data + kColourSteps + 4 * i) = 0, G<float>(data + kColourNow + 4 * i) = 0;
    G<float>(data + kSizeStep) = 0;
}

// water's splashes too (impacts.cpp), whatever IMPROVED EXPLOSIONS is
void game::DrawExplosions() {
    Advance();
    fx::Draw(BasePassParams(), Out);
}

void game::DrawScorches() {
    if (!Opt().explosions) return;
    Advance();
    fx::DrawScorches(BasePassParams(), Out);
}

// after the game set a player's camera this frame (0xA8A60): its view turned a little about its own axes
bool game::ShakeCamera(uint32_t view, std::array<float, 15>& saved) {
    if (!view || !Opt().explosion_shake || !Wanted()) return false;
    bool local = false;
    for (uint32_t i = 0; i < 4; i++) local |= R32(kViews + i * 4) == view && R32(kPlayerObjects + i * 4) != 0;
    if (!local) return false;
    Advance();
    float eye[3] = {G<float>(view + kViewPosition), G<float>(view + kViewPosition + 4), G<float>(view + kViewPosition + 8)};
    float turn[3];
    if (!fx::Shake(eye, turn)) return false;
    float zoom = std::max(G<float>(view + kViewZoom), 1.0f);  // through a scope as much on the screen
    for (float& t : turn) t /= zoom;
    float* m = &G<float>(view + kViewWorld);
    std::copy(m, m + kWorldFloats, saved.begin());
    // its axes turned about up (yaw), right (pitch) and ahead (roll): small angles, so their order hardly matters
    auto turn_rows = [&](int a, int b, float angle) {
        float c = std::cos(angle), n = std::sin(angle);
        for (int k = 0; k < 3; k++) {
            float x = m[a * 4 + k], y = m[b * 4 + k];
            m[a * 4 + k] = x * c - y * n;
            m[b * 4 + k] = x * n + y * c;
        }
    };
    turn_rows(0, 2, turn[0]);
    turn_rows(1, 2, turn[1]);
    turn_rows(0, 1, turn[2]);
    return true;
}

void game::UnshakeCamera(uint32_t view, const std::array<float, 15>& saved) {
    std::copy(saved.begin(), saved.end(), &G<float>(view + kViewWorld));
}
