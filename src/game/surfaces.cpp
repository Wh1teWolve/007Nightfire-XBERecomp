// The settings WATER, REFLECTIONS, SNOW and BUMPY SURFACES: one pass over a view's opaque scene (d3d/surface_hlsl.h),
// and the footprints it draws. Which pixels are water, ice or snow the renderer knows from their textures.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "common/options.h"
#include "common/save_keep.h"
#include "game/bones.h"
#include "game/scene_pass.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R16;
using kernel::R32;

constexpr float kClock = 600;  // seconds the waves repeat after

// the level's own lights (ambient_occlusion.cpp has the passing ones)
constexpr uint32_t kLights = 0x21570C;
constexpr uint32_t kNextLight = 0x04;
constexpr uint32_t kLightAt = 0x08;
constexpr uint32_t kLightFrames = 0x14;
constexpr uint32_t kLightReach = 0x30;
constexpr uint32_t kLightColour = 0x38;  // a byte each
constexpr uint32_t kLightOn = 0x3C;
constexpr int kMostListed = 256;

constexpr float kFlakes = 1;  // the share of cells with one
constexpr float kFlakesLit = 0.75f;
constexpr float kFall[3] = {0.5f, -1.1f, 0.25f};  // metres a second

// under a roof the flakes start this far off: what is seen through a door or a window
constexpr float kFlakesFrom = 0.4f;
constexpr float kFlakesFromInside = 14;
constexpr float kRoof = 15;
constexpr uint32_t kFirstThing = 0x1DF34C;
constexpr uint32_t kNextThing = 0x14;

struct Print {
    float at[3];
    float turn;  // 0 to 1
    float when;
};
constexpr size_t kMostPrints = 400;
constexpr float kPrintLasts = 150;  // seconds until the snow has filled it
constexpr float kPrintNear = 0.3f;
std::vector<Print> g_prints;
size_t g_next_print = 0;
save::Keep g_keep{g_prints, g_next_print};

float Seconds() {
    using Clock = std::chrono::steady_clock;
    static const Clock::time_point start = Clock::now();
    return std::chrono::duration<float>(Clock::now() - start).count();
}

// the view to the world: the camera turned round
void AddCamera(float* rows) {
    auto camera = [](uint32_t row, uint32_t column) { return G<float>(game::kCamera + (row * 4 + column) * 4); };
    for (uint32_t i = 0; i < 3; i++) {
        rows[i * 4 + 3] = 0;
        for (uint32_t k = 0; k < 3; k++) {
            rows[i * 4 + k] = camera(k, i);
            rows[i * 4 + 3] -= camera(k, i) * camera(k, 3);
        }
    }
}

float Squared(const float* a, const float* b) {
    float sum = 0;
    for (int i = 0; i < 3; i++) sum += (a[i] - b[i]) * (a[i] - b[i]);
    return sum;
}

void AddNearLights(const float (&eye)[3], float* out) {
    struct Near {
        float away;
        uint32_t light;
    };
    std::vector<Near> near;
    uint32_t light = R32(kLights);
    for (int i = 0; light && i < kMostListed; i++, light = R32(light + kNextLight)) {
        float reach = G<float>(light + kLightReach);
        if (!G<uint8_t>(light + kLightOn) || R16(light + kLightFrames) || reach <= 0) continue;
        float at[3];
        for (uint32_t c = 0; c < 3; c++) at[c] = G<float>(light + kLightAt + c * 4);
        near.push_back({Squared(at, eye), light});
    }
    size_t count = std::min<size_t>(near.size(), gpu::kSurfaceLights);
    std::partial_sort(near.begin(), near.begin() + std::ptrdiff_t(count), near.end(),
                      [](const Near& a, const Near& b) { return a.away < b.away; });
    for (size_t i = 0; i < count; i++, out += 8) {
        float at[3];
        for (uint32_t c = 0; c < 3; c++) at[c] = G<float>(near[i].light + kLightAt + c * 4);
        game::ToView(at, 1, out);
        out[3] = G<float>(near[i].light + kLightReach);
        for (uint32_t c = 0; c < 3; c++) out[4 + c] = G<uint8_t>(near[i].light + kLightColour + c) / 255.0f;
    }
}

uint32_t PlayerAt(const float (&eye)[3]) {
    constexpr float kItsOwn = 2;
    uint32_t best = 0;
    float nearest = kItsOwn * kItsOwn;
    uint32_t thing = R32(kFirstThing);
    for (int i = 0; thing && i < 4096; i++, thing = R32(thing + kNextThing)) {
        if (G<uint8_t>(thing + bones::kObjectType) != bones::kPlayer) continue;
        bones::V at = G<bones::V>(thing + bones::kPosition);
        float place[3] = {at.x, at.y, at.z};
        float away = Squared(place, eye);
        if (away >= nearest) continue;
        nearest = away;
        best = thing;
    }
    return best;
}

// how far from the eye the flakes start, eased as the player goes in or out
float FlakesFrom(X86Context& ctx, const float (&eye)[3], float now) {
    struct Cover {
        float inside = 0;
        float when = 0;
    };
    static std::unordered_map<uint32_t, Cover> covers;
    uint32_t player = PlayerAt(eye);
    if (!player) return kFlakesFrom;
    const bones::V from{eye[0], eye[1], eye[2]};
    constexpr float kAside = 0.6f;
    int roofs = 0;
    for (auto [x, z] : {std::pair{0.0f, 0.0f}, {kAside, 0.0f}, {-kAside, 0.0f}, {0.0f, kAside}, {0.0f, -kAside}}) {
        roofs += bones::Ray(ctx, player, from, from + bones::V{x, 1, z} * kRoof, bones::kLevelOnly).met;
    }
    constexpr int kMostOfThem = 4;
    constexpr float kEase = 0.6f;  // seconds
    auto [it, fresh] = covers.try_emplace(player);
    Cover& c = it->second;
    float way = roofs >= kMostOfThem ? 1.0f : -1.0f;
    float step = fresh || now - c.when > kEase ? 1.0f : (now - c.when) / kEase;
    c.inside = std::clamp(c.inside + way * step, 0.0f, 1.0f);
    c.when = now;
    return kFlakesFrom + (kFlakesFromInside - kFlakesFrom) * c.inside;
}

// the nearest prints, how fresh in whole hundredths and the turn as the fraction
size_t AddPrints(const float (&eye)[3], float now, float* out) {
    constexpr float kWholeTurn = 0.999f;
    std::vector<const Print*> near;
    for (const Print& f : g_prints) {
        if (now - f.when < kPrintLasts) near.push_back(&f);
    }
    size_t count = std::min<size_t>(near.size(), gpu::kSurfacePrints);
    std::partial_sort(near.begin(), near.begin() + std::ptrdiff_t(count), near.end(),
                      [&](const Print* a, const Print* b) { return Squared(a->at, eye) < Squared(b->at, eye); });
    for (size_t i = 0; i < count; i++, out += 4) {
        std::copy_n(near[i]->at, 3, out);
        float left = 1 - (now - near[i]->when) / kPrintLasts;
        out[3] = std::floor(std::min(left * 2, 1.0f) * 100) + near[i]->turn * kWholeTurn;
    }
    return count;
}

}  // namespace

void game::AddFootprint(const float place[3], float turn) {
    float now = Seconds();
    for (const Print& f : g_prints) {
        if (now - f.when < kPrintLasts / 2 && Squared(f.at, place) < kPrintNear * kPrintNear) return;
    }
    if (g_prints.size() < kMostPrints) g_prints.resize(g_prints.size() + 1);
    g_next_print %= g_prints.size();
    if (g_prints.size() < kMostPrints) g_next_print = g_prints.size() - 1;
    constexpr float kRound = 6.2831853f;
    float part = turn / kRound;
    g_prints[g_next_print++] = {{place[0], place[1], place[2]}, part - std::floor(part), now};
}

void game::ForgetFootprints() {
    g_prints.clear();
    g_next_print = 0;
}

void game::ApplySurfaces(X86Context& ctx, bool late) {
    const Options& o = Opt();
    PassParams p = BasePassParams();
    p[9] = gpu::kAoSurface;
    p[11] = late;
    float* more = &p[gpu::kOcclusionParams];
    AddCamera(more);
    float eye[3] = {more[3], more[7], more[11]};
    float now = Seconds();
    float* on = more + 3 * 4;
    on[0] = std::fmod(now, kClock);
    on[1] = o.water;
    on[2] = o.reflections;
    on[3] = o.bumps;
    // the renderer takes the flakes and the wetness down while the game draws no snow or rain
    float* weather = more + 4 * 4;
    weather[0] = o.snow ? 1 + FlakesFrom(ctx, eye, now) : 0;
    weather[1] = o.snow ? kFlakes : 0;
    weather[2] = o.reflections;
    float* flakes = more + 5 * 4;
    for (int i = 0; i < 3; i++) flakes[i] = kFall[i] * std::fmod(now, kClock);
    flakes[3] = kFlakesLit;
    if (o.water) AddNearLights(eye, more + gpu::kSurfaceLightsAt * 4);
    if (o.snow) weather[3] = float(AddPrints(eye, now, more + gpu::kSurfacePrintsAt * 4));
    d3d::Occlusion(p.data(), gpu::kOcclusionRects + gpu::kOcclusionMoreRects);
}
