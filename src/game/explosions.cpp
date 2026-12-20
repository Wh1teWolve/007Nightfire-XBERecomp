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

#include "common/explosion_fx.h"
#include "common/options.h"
#include "dsound/dsound.h"
#include "game/bones.h"
#include "game/impacts.h"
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
};
std::array<Drowned, 4> g_drowned;
size_t g_next_drowned = 0;

bool NearDrowned(const V& at) {
    auto now = std::chrono::steady_clock::now();
    for (const Drowned& d : g_drowned) {
        if (d.radius > 0 && now - d.when < std::chrono::duration<float>(kShowSeconds) && bones::Length(at - d.at) < d.radius) return true;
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

bool game::Explode(X86Context& ctx, uint32_t owner, const float (&at)[3], float radius) {
    if (!(radius > 0)) return false;
    V c{at[0], at[1], at[2]};
    if (!bones::Finite(c)) return false;
    // one an explosion under water sets off nearby (a barrel, a mine): drowned with it
    bool chained = NearDrowned(c);
    if (chained || game::SplashBlast(ctx, owner, at, radius) >= game::kInWater) {
        g_drowned[g_next_drowned] = {c, radius, std::chrono::steady_clock::now()};
        g_next_drowned = (g_next_drowned + 1) % g_drowned.size();
        game::HideUnderWaterBlasts();
        if (Opt().spatial_sound) dsound::Boom(0.5f * (1 - std::clamp((NearestView(c) - radius) / (8 * radius + 10), 0.0f, 1.0f)));
        if (Wanted()) Advance();
        if (Opt().explosion_shake && Wanted()) fx::Jolt(at, radius * 0.5f);
        fx::Douse(at, radius);
        return true;
    }
    // the bass of it, the nearer the deeper (3D SOUND, in 5.1)
    if (Opt().spatial_sound) dsound::Boom(1 - std::clamp((NearestView(c) - radius) / (8 * radius + 10), 0.0f, 1.0f));
    if (!Wanted()) return false;
    Advance();
    if (Opt().explosion_shake) fx::Jolt(at, radius);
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
    fx::Burst(at, radius, found, true);
    return false;
}

bool game::UnderWaterBlastLight(const float (&at)[3]) {
    constexpr float kNear = 1.5f;  // m: the game puts its light about half a metre off the explosion
    for (const Drowned& d : g_drowned) {
        if (d.radius > 0 && bones::Length(V{at[0], at[1], at[2]} - d.at) < kNear) return true;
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
            if (d.radius > 0 && bones::Length(G<V>(o + bones::kPosition) - d.at) < d.radius) {
                // the flag alone the game does not always heed: nothing to draw either
                kernel::W32(o + kObjectFlags, flags | kObjectHidden);
                G<float>(o + kObjectSize) = 0;
                break;
            }
        }
    }
}

bool game::TakeSprite(X86Context& ctx) {
    if (!Opt().explosions) return false;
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
