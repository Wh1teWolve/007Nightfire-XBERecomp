#include "game/screen_breaks.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <utility>

#include "common/explosion_fx.h"
#include "common/options.h"
#include "common/save_keep.h"
#include "game/chart_table.h"
#include "game/control_room.h"
#include "game/countdown_screens.h"
#include "game/holo_table.h"
#include "game/lan_breaks.h"
#include "game/level_start.h"
#include "kernel/memory.h"

namespace {

using bones::V;
using game::BrokenLayer;
using game::Pane;
using kernel::G;
using kernel::W32;
using Clock = std::chrono::steady_clock;

constexpr int kDies = 3;          // hits
constexpr size_t kMostCracks = 5;  // three quads each, and what is left over

struct Crack {
    float u = 0, v = 0;  // across and down the glass
    float turn = 0, side = 0;  // radians, metres
    int which = 0;       // of the four, and those again turned over
};
struct Screen {
    std::array<V, 4> corners;  // in the level
    V facing;
    int hits = 0;
    std::vector<Crack> cracks;
    Clock::time_point died;
    uint32_t seed = 0;
    uint32_t item = 0;
    bool always = false;
};
std::vector<Screen> g_screens;
uint32_t g_level = 0;  // LevelStarts() of theirs: a quick load brings both back
save::Keep g_keep{g_screens, g_level};

struct Told {
    V middle;
    int hits;
    float u, v;
};
std::vector<Told> g_told;  // of screens not seen yet
constexpr float kSamePlace = 0.03f;

uint32_t Mixed(uint32_t n) {
    n ^= n >> 16, n *= 0x7feb352du;
    n ^= n >> 15, n *= 0x846ca68bu;
    return n ^ n >> 16;
}
float Part(uint32_t n) { return float(Mixed(n) & 0xFFFFFF) / 16777216.0f; }  // 0 to 1

void Fresh() {
    if (std::exchange(g_level, game::LevelStarts()) != game::LevelStarts()) g_screens.clear(), g_told.clear();
}

// one of ours is what is there now, and not the level's own snow
bool Shown(const Screen& s) {
    constexpr uint32_t kItemMesh = 4;
    if (s.always) return game::Opt().modern_terminals;
    const uint32_t mesh = game::Opt().modern_terminals && s.item ? kernel::R32(s.item + kItemMesh) : 0;
    return mesh && (game::HasCountdownScreens(mesh) || game::HasControlRoomScreens(mesh) || game::HasChartTable(mesh) || game::HasHoloTable(mesh));
}

V Middle(const std::array<V, 4>& c) { return (c[0] + c[1] + c[2] + c[3]) * 0.25f; }
V On(const std::array<V, 4>& c, float u, float v) { return bones::Mix(bones::Mix(c[0], c[1], u), bones::Mix(c[3], c[2], u), v); }
V Facing(const std::array<V, 4>& c) { return bones::Unit(bones::Cross(c[1] - c[0], c[0] - c[3])); }

// where a place is on a glass: across, down and in front, the last in metres
V Place(const std::array<V, 4>& c, V p) {
    const V x = c[1] - c[0], y = c[3] - c[0], d = p - c[0];
    return {bones::Dot(d, x) / bones::Dot(x, x), bones::Dot(d, y) / bones::Dot(y, y), bones::Dot(d, Facing(c))};
}

double Seconds() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }

// a dying screen's last moment
constexpr float kLasts = 0.22f;
float SinceDeath(const Screen& s) { return std::chrono::duration<float>(Clock::now() - s.died).count(); }
bool Dying(const Screen& s) { const float t = SinceDeath(s); return t >= 0 && t < kLasts; }

// whether a screen's picture tears now, and how it goes on doing so: it comes in bouts, more of them the more it is broken
struct Bout {
    bool on = false;
    uint32_t seed = 0;
};
Bout BoutOf(const Screen& s) {
    constexpr double kEach = 0.07;
    const uint32_t step = uint32_t(uint64_t(Seconds() / kEach));
    if (Dying(s)) return {true, s.seed + step};
    const float share = s.hits > 1 ? 0.62f : 0.38f;
    const bool on = Part(s.seed ^ step / 9 * 0x9E3779B9u) < share && Part(s.seed + step * 31) < 0.72f;
    return {on, s.seed + step * 7919};
}

float Light(const Screen& s) {
    if (Dying(s)) return 2.4f * (1 - SinceDeath(s) / kLasts);
    constexpr double kEach = 0.045;
    const uint32_t step = uint32_t(uint64_t(Seconds() / kEach)) * 2 + 1;
    const float jitter = Part(s.seed ^ step * 0x85EBCA6Bu);
    const bool worse = s.hits > 1;
    float light = (worse ? 0.52f : 0.74f) + (jitter - 0.5f) * (worse ? 0.16f : 0.09f);
    if (Part(s.seed + step / 2 * 104729) < (worse ? 0.10f : 0.035f)) light *= 0.35f;  // it nearly goes out
    return light;
}

uint32_t Dimmed(uint32_t colour, float k) {
    uint32_t out = colour & 0xFF000000;
    for (int i = 0; i < 24; i += 8) out |= uint32_t(std::clamp(float(colour >> i & 0xFF) * k, 0.0f, 255.0f)) << i;
    return out;
}

void Quad(BrokenLayer& to, const BrokenLayer::Vertex& tl, const BrokenLayer::Vertex& tr, const BrokenLayer::Vertex& br, const BrokenLayer::Vertex& bl) {
    if (to.vertices.size() + 4 <= BrokenLayer::kVertices) to.vertices.insert(to.vertices.end(), {bl, tl, br, tr});
}

// ---- breaking

void Sound(X86Context& ctx, V at) {
    constexpr uint32_t kPlayAt = 0xCB8C0, kWindow = 0x2E, kLevel = 0x42C80000, kOwn = 0xBF800000;  // as 0x1FEE0 breaks one
    static const uint32_t place = mem::AllocSystem(sizeof(V));
    G<V>(place) = at;
    kernel::CallGuest(ctx, kPlayAt, {kWindow, place, kLevel, kOwn, kOwn, 0, 0, 0});
}

// what the game throws off a hit on glass, and on metal, with its sound
void Bits(X86Context& ctx, uint32_t room, V at, V facing) {
    constexpr uint32_t kHitEffects = 0x70430, kSize = 0x80, kNormal = 0x10, kAt = 0x38, kOf = 0x44, kRoom = 0x48, kDebrisAndSound = 0x20;
    constexpr uint8_t kMetal = 6, kGlass = 16;
    static const uint32_t contact = mem::AllocSystem(kSize);
    for (const uint8_t material : {kGlass, kMetal}) {
        for (uint32_t i = 0; i < kSize; i += 4) W32(contact + i, 0);
        G<V>(contact + kNormal) = facing;
        G<V>(contact + kAt) = at + facing * 0.02f;
        G<uint8_t>(contact + kOf) = material;
        W32(contact + kRoom, room);
        kernel::CallGuest(ctx, kHitEffects, {contact, 0, kDebrisAndSound, 0x3F800000});
    }
}

void Crackle(Screen& s, float u, float v) {
    if (s.cracks.size() < kMostCracks) {
        const uint32_t seed = s.seed + uint32_t(s.cracks.size() + 1) * 7001;
        const float high = bones::Length(s.corners[3] - s.corners[0]);
        // the first goes nearly to the edges, the next stop at its cracks
        const float side = high * (s.cracks.empty() ? 1.75f : 1.15f) * (0.85f + 0.3f * Part(seed + 1));
        const int last = s.cracks.empty() ? -1 : s.cracks.back().which;
        int which = int(Part(seed + 2) * 8);
        if (which % 4 == last % 4) which = (which + 1) % 8;
        s.cracks.push_back({std::clamp(u, 0.02f, 0.98f), std::clamp(v, 0.02f, 0.98f), 6.2831853f * Part(seed + 3), side, which});
    }
}

void Hit(X86Context& ctx, Screen& s, float u, float v, uint32_t room, int count) {
    Crackle(s, u, v);
    if (s.hits >= kDies) return;
    s.hits = std::min(s.hits + count, kDies);
    game::ScreenBreaks(Middle(s.corners), s.hits, s.cracks.back().u, s.cracks.back().v);
    if (s.hits < kDies) return;
    s.died = Clock::now();
    const X86Context before = ctx;
    const V at = On(s.corners, s.cracks.back().u, s.cracks.back().v), facing = s.facing;
    if (room < 0x10000) room = bones::RoomAt(ctx, at + facing * 0.1f);
    if (room >= 0x10000) Bits(ctx, room, at, facing);
    Sound(ctx, at);
    fx::Sparks({at.x, at.y, at.z}, {facing.x, facing.y, facing.z});
    ctx = before;
}

}  // namespace

game::Pane game::PaneOf(const pcmodel::Model& quad) {
    Pane p;
    float left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f;
    const uint32_t count = pcmodel::Word(quad, 8);
    std::vector<BrokenLayer::Vertex> all(count);
    std::memcpy(all.data(), quad.mesh.data() + pcmodel::kHeader, count * sizeof all[0]);
    for (const auto& c : all) left = std::min(left, c.u), right = std::max(right, c.u), top = std::min(top, c.v), bottom = std::max(bottom, c.v);
    for (const auto& c : all) {
        const bool r = c.u > (left + right) / 2, b = c.v > (top + bottom) / 2;
        p.corners[b ? (r ? 2 : 3) : (r ? 1 : 0)] = c.at;
        p.normal = c.normal, p.colour = c.colour;
    }
    p.picture = {left, top, right, bottom};
    return p;
}

size_t game::SeeScreen(const Pane& glass, uint32_t matrix, uint32_t item, size_t last, bool always) {
    Fresh();
    Screen s;
    const bones::M m = matrix ? bones::Load(matrix) : bones::kSame;
    for (size_t i = 0; i < 4; i++) s.corners[i] = bones::Turned(glass.corners[i], m) + m.t;
    const V middle = Middle(s.corners);
    const auto there = [&](size_t i) { return i < g_screens.size() && bones::Length(Middle(g_screens[i].corners) - middle) < kSamePlace; };
    if (there(last)) return g_screens[last].item = item, last;
    for (size_t i = 0; i < g_screens.size(); i++)
        if (there(i)) return g_screens[i].item = item, i;
    s.item = item;
    s.always = always;
    s.facing = Facing(s.corners);
    s.seed = Mixed(uint32_t(int32_t(middle.x * 100)) * 73856093u ^ uint32_t(int32_t(middle.y * 100)) * 19349663u ^ uint32_t(int32_t(middle.z * 100)) * 83492791u);
    std::erase_if(g_told, [&](const Told& t) {
        if (bones::Length(t.middle - middle) >= kSamePlace) return false;
        s.hits = std::max(s.hits, t.hits);
        Crackle(s, t.u, t.v);
        return true;
    });
    g_screens.push_back(std::move(s));
    return g_screens.size() - 1;
}

game::Broken game::StateOf(size_t screen) {
    const Screen& s = g_screens[screen];
    if (s.hits >= kDies) return Dying(s) ? Broken::Cracked : Broken::Dead;
    return s.hits ? Broken::Cracked : Broken::No;
}

bool game::Tears(size_t screen) { return BoutOf(g_screens[screen]).on; }

game::BrokenLayer game::Torn(size_t screen, const Pane& of, const Pane& layer) {
    constexpr int kStrips = 14;
    const Screen& s = g_screens[screen];
    const Bout bout = BoutOf(s);
    const float light = Light(s);
    const float from = Place(of.corners, layer.corners[0]).y, to = Place(of.corners, layer.corners[3]).y;
    // the strips' edges, the same for all the layers of a screen
    float edges[kStrips + 1] = {};
    for (int i = 0; i < kStrips; i++) edges[i + 1] = edges[i] + 0.25f + Part((bout.on ? bout.seed : s.seed) + uint32_t(i) * 17);
    BrokenLayer out;
    // one that never comes back
    const int dark = s.hits > 1 ? int(Part(s.seed + 5) * (kStrips - 2)) + 1 : -1;
    for (int i = 0; i < kStrips; i++) {
        const float y0 = std::max(edges[i] / edges[kStrips], from), y1 = std::min(edges[i + 1] / edges[kStrips], to);
        if (y1 <= y0) continue;
        const uint32_t seed = bout.seed + uint32_t(i) * 131;
        float aside = 0, bright = light;
        if (bout.on && Part(seed) < 0.5f) {
            aside = (Part(seed + 1) - 0.5f) * (s.hits > 1 ? 0.22f : 0.12f);
            bright *= 0.65f + 0.75f * Part(seed + 2);
        }
        if (i == dark && !bout.on) bright *= 0.3f;
        const float a = (y0 - from) / (to - from), b = (y1 - from) / (to - from);
        const auto corner = [&](float u, float v) {
            const float wide = layer.picture[2] - layer.picture[0];
            return BrokenLayer::Vertex{On(layer.corners, u, v), layer.normal, Dimmed(layer.colour, bright),
                                       layer.picture[0] + wide * (u + aside), layer.picture[1] + (layer.picture[3] - layer.picture[1]) * v};
        };
        Quad(out, corner(0, a), corner(1, a), corner(1, b), corner(0, b));
    }
    return out;
}

game::BrokenLayer game::Whole(const Pane& layer, float over) {
    const V out = Facing(layer.corners) * over;
    const auto corner = [&](int i) {
        return BrokenLayer::Vertex{layer.corners[size_t(i)] + out, layer.normal, layer.colour, float(i == 1 || i == 2), float(i > 1)};
    };
    BrokenLayer made;
    Quad(made, corner(0), corner(1), corner(2), corner(3));
    return made;
}

game::BrokenLayer game::Cracks(size_t screen, const Pane& of, float over, float bright) {
    struct P {
        float x, y;
    };
    const Screen& s = g_screens[screen];
    const float wide = bones::Length(of.corners[1] - of.corners[0]), high = bones::Length(of.corners[3] - of.corners[0]);
    const V out = Facing(of.corners) * over;
    const uint32_t colour = Dimmed(0xFF808080, bright);
    BrokenLayer made;
    for (const Crack& c : s.cracks) {
        const float turn = std::cos(c.turn), aside = std::sin(c.turn);
        // in the crack's picture, its middle 0 and its edges 1/2 away
        const auto in = [&](P p) {
            const float x = p.x - c.u * wide, y = p.y - c.v * high;
            return P{(x * turn + y * aside) / c.side, (y * turn - x * aside) / c.side};
        };
        // the glass, as far as the picture goes
        std::vector<P> shape{{0, 0}, {wide, 0}, {wide, high}, {0, high}};
        for (int edge = 0; edge < 4; edge++) {
            const auto inside = [&](P p) {
                const P q = in(p);
                return 0.498f - (edge == 0 ? q.x : edge == 1 ? -q.x : edge == 2 ? q.y : -q.y);
            };
            std::vector<P> kept;
            for (size_t i = 0; i < shape.size(); i++) {
                const P a = shape[i], b = shape[(i + 1) % shape.size()];
                const float da = inside(a), db = inside(b);
                if (da >= 0) kept.push_back(a);
                if ((da >= 0) != (db >= 0)) kept.push_back({a.x + (b.x - a.x) * da / (da - db), a.y + (b.y - a.y) * da / (da - db)});
            }
            shape = std::move(kept);
        }
        if (shape.size() < 3) continue;
        const auto corner = [&](size_t i) {
            const P p = shape[std::min(i, shape.size() - 1)], q = in(p);
            const float u = (c.which >= 4 ? -q.x : q.x) + 0.5f;
            return BrokenLayer::Vertex{On(of.corners, p.x / wide, p.y / high) + out, of.normal, colour,
                                       (u + float(c.which % 2)) / 2, (q.y + 0.5f + float(c.which / 2 % 2)) / 2};
        };
        for (size_t i = 1; i + 1 < shape.size(); i += 2) Quad(made, corner(0), corner(i), corner(i + 1), corner(i + 2));
    }
    return made;
}

bool game::ScreenShot(X86Context& ctx, V at, V facing, uint32_t room, bool heavy) {
    constexpr float kNear = 0.05f, kEdge = 0.01f;
    Fresh();
    for (Screen& s : g_screens) {
        if (bones::Dot(facing, s.facing) < 0.3f) continue;
        const V p = Place(s.corners, at);
        if (std::abs(p.z) > kNear || p.x < -kEdge || p.x > 1 + kEdge || p.y < -kEdge || p.y > 1 + kEdge || !Shown(s)) continue;
        Hit(ctx, s, p.x, p.y, room, heavy ? kDies : 1);
        return true;
    }
    return false;
}

bool game::ScreenOnLine(V from, V way, float length, V& at, V& facing) {
    constexpr float kBefore = 0.3f, kPast = 0.6f;
    Fresh();
    float best = length + kBefore;
    bool met = false;
    for (const Screen& s : g_screens) {
        const float slope = bones::Dot(way, s.facing);
        if (!s.always || slope > -0.05f) continue;
        const float far = bones::Dot(s.corners[0] - from, s.facing) / slope;
        if (far < std::max(length - kPast, 0.0f) || far >= best) continue;
        const V p = Place(s.corners, from + way * far);
        if (p.x < 0 || p.x > 1 || p.y < 0 || p.y > 1 || !Shown(s)) continue;
        best = far, met = true;
        at = from + way * far, facing = s.facing;
    }
    return met;
}

void game::ScreenBrokenElsewhere(X86Context& ctx, V middle, int hits, float u, float v) {
    constexpr size_t kMost = 1024;
    Fresh();
    if (!bones::Finite(middle) || !std::isfinite(u) || !std::isfinite(v)) return;
    hits = std::clamp(hits, 1, kDies);
    for (Screen& s : g_screens) {
        if (bones::Length(Middle(s.corners) - middle) >= kSamePlace) continue;
        if (s.hits < hits) Hit(ctx, s, u, v, 0, hits - s.hits);
        return;
    }
    if (g_told.size() < kMost) g_told.push_back({middle, hits, u, v});
}

void game::ScreensBlasted(X86Context& ctx, const float (&place)[3], float radius) {
    constexpr float kKills = 0.4f, kCracks = 0.7f, kMost = 3.5f;  // of its reach; metres that it kills at the most
    const V at{place[0], place[1], place[2]};
    Fresh();
    if (g_screens.empty() || !bones::Finite(at)) return;
    const X86Context before = ctx;
    const float kills = std::min(radius * kKills, kMost), cracks = std::min(radius * kCracks, kMost * kCracks / kKills);
    uint32_t room = 0;
    for (Screen& s : g_screens) {
        const V p = Place(s.corners, at);
        constexpr float kOnItsBody = 0.6f;  // one that stands free; the others are in a wall or a desk
        const bool behind = p.z < -0.02f, body = s.always && behind && bones::Length(Middle(s.corners) - at) < kOnItsBody;
        if (behind && !body) continue;
        const float u = std::clamp(p.x, 0.1f, 0.9f), v = std::clamp(p.y, 0.1f, 0.9f);
        const V glass = On(s.corners, u, v) + s.facing * 0.08f;
        const float far = bones::Length(glass - at);
        if (far > cracks || !Shown(s)) continue;
        if (far > 0.2f && !body) {
            if (!room) room = bones::RoomAt(ctx, at);
            // a wall between; a box round the screen's own body is none
            constexpr float kBody = 0.35f;
            const bones::Hit wall = room >= 0x10000 ? bones::RayFrom(ctx, room, at, glass, bones::kLevelOnly) : bones::Hit{};
            if (wall.met && !(s.always && bones::Length(wall.at - glass) < kBody)) continue;
        }
        Hit(ctx, s, u, v, 0, far < kills ? kDies : 1);
    }
    ctx = before;
}
