#include "common/heat_haze.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace {

constexpr float kClock = 600;  // seconds the shimmer repeats after
constexpr float kLasts = 3.5f;  // an explosion's, seconds
constexpr float kLeast = 1.5f;  // metres
constexpr float kMost = 3.5f;
constexpr float kRises = 0.7f;  // metres a second
constexpr float kGrows = 0.35f;  // of its radius, until it is gone
constexpr float kBarrel = 0.11f;  // metres
// a barrel's heat, 0 to 1: a couple of seconds of automatic fire get it hot
constexpr float kHeats = 0.07f;  // a shot
constexpr float kShot = 0.05f;  // seconds its light may stay, and the least between two
constexpr float kCools = 0.25f;  // a second
constexpr float kShows = 0.15f;  // the heat that starts to show
constexpr int kPlayers = 4;

struct Spot {
    float at[3] = {};
    float radius = 0;
    float when = -kLasts;
};
std::array<Spot, gpu::kMostHaze - 1> g_spots;
size_t g_next = 0;

struct Barrel {
    float at[3] = {};
    float heat = 0;
    float when = 0;
    float shot = 0;  // when the last one was
};
std::array<Barrel, kPlayers> g_barrels;

struct Mark {
    float at[3] = {};
    float heat = 0;
    float when = 0;
};
constexpr float kMark = 0.12f;        // metres
constexpr float kMarkStrength = 1;
constexpr float kMarkHeats = 2.0f;    // a second
constexpr float kMarkCools = 2.5f;
constexpr float kMarkHolds = 0.1f;    // seconds from one frame of the beam to its next
std::array<Mark, kPlayers> g_marks;

float Seconds() {
    using Clock = std::chrono::steady_clock;
    static const Clock::time_point start = Clock::now();
    return std::chrono::duration<float>(Clock::now() - start).count();
}

}  // namespace

void game::AddHeat(const float (&at)[3], float radius) {
    Spot& s = g_spots[g_next++ % g_spots.size()];
    std::copy_n(at, 3, s.at);
    s.radius = std::clamp(radius, kLeast, kMost);
    s.when = Seconds();
}

void game::HeatBarrel(int player, const float (&at)[3], bool firing) {
    if (player < 0 || player >= kPlayers) return;
    Barrel& b = g_barrels[size_t(player)];
    float now = Seconds();
    b.heat = std::max(b.heat - (now - b.when) * kCools, 0.0f);
    b.when = now;
    if (!firing) return;
    std::copy_n(at, 3, b.at);
    if (now - b.shot < kShot) return;
    b.shot = now;
    b.heat = std::min(b.heat + kHeats, 1.0f);
}

void game::HeatMark(int player, const float (&at)[3]) {
    if (player < 0 || player >= kPlayers) return;
    Mark& m = g_marks[size_t(player)];
    float now = Seconds(), since = now - m.when;
    if (since < kMarkHolds) m.heat = std::min(m.heat + since * kMarkHeats, 1.0f);
    else m.heat = std::max(m.heat - (since - kMarkHolds) * kMarkCools, 0.0f);
    m.when = now;
    std::copy_n(at, 3, m.at);
}

void game::ApplyHaze(HazeParams p, int player, void (*to_view)(const float (&world)[3], float* out)) {
    float now = Seconds();
    uint32_t count = 0;
    float* out = &p[gpu::kOcclusionParams];
    *out = std::fmod(now, kClock);
    auto add = [&](float strength, float seed) {
        out[4 + count * 8 + 4] = strength;
        out[4 + count * 8 + 5] = seed;
        count++;
    };
    for (size_t i = 0; i < g_spots.size(); i++) {
        const Spot& s = g_spots[i];
        float age = (now - s.when) / kLasts;
        if (age < 0 || age >= 1) continue;
        float place[3] = {s.at[0], s.at[1] + kRises * age * kLasts, s.at[2]};
        float* spot = out + 4 + count * 8;
        to_view(place, spot);
        spot[3] = s.radius * (1 + kGrows * age);
        if (spot[2] > 0) add(1 - age * age, float(i) * 7);
    }
    if (player >= 0 && player < kPlayers && g_barrels[size_t(player)].heat > kShows) {
        const Barrel& b = g_barrels[size_t(player)];
        float* spot = out + 4 + count * 8;
        std::copy_n(b.at, 3, spot);
        spot[3] = kBarrel;
        add((b.heat - kShows) / (1 - kShows), 50);
    }
    for (const Mark& m : g_marks) {
        float heat = m.heat - std::max(now - m.when - kMarkHolds, 0.0f) * kMarkCools;
        if (heat <= 0 || count >= gpu::kMostHaze) continue;
        float* spot = out + 4 + count * 8;
        to_view(m.at, spot);
        spot[3] = kMark;
        spot[6] = 1;  // only on a surface: the beam may end in the air
        if (spot[2] > 0) add(heat * kMarkStrength, 80);
    }
    if (!count) return;
    p[9] = gpu::kAoHaze;
    p[11] = float(count);
    d3d::Occlusion(p.data(), gpu::kOcclusionRects + 1 + count * 2);
}
