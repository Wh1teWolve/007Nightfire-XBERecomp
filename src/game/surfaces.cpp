// The settings WATER, REFLECTIONS, SNOW and BUMPY SURFACES: one pass over a view's opaque scene (d3d/surface_hlsl.h),
// and the footprints it draws. Which pixels are water, ice or snow the renderer knows from their textures.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <utility>
#include <vector>

#include "common/options.h"
#include "common/save_keep.h"
#include "game/bones.h"
#include "game/explosions.h"
#include "game/pc_maps.h"
#include "game/pc_water.h"
#include "game/fpsfixes/step.h"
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
constexpr float kNoFlakes = 1000;
constexpr float kRoof = 15, kHallRoof = 30;  // a cutscene shows halls from high up or far off
constexpr uint32_t kFirstThing = 0x1DF34C;
constexpr uint32_t kLevel = 0x1F658C;
constexpr uint32_t kMatch = 0x260018;
constexpr uint32_t kAtlantis = 0x07000023;  // its floors and walls mirror nothing (his ask): water stays water
constexpr uint32_t kPhoenixBase = 0x07000026;  // its pool (d3d/surfaces.cpp)
constexpr uint32_t kSubPen = 0x07000025;       // its pens
constexpr uint32_t kDoubleCross = 0x07000001, kDoubleCrossLast = 0x07000004;  // its pond
constexpr uint32_t kMissileSilo = 0x07000028;  // its flooded bottom floor
constexpr uint32_t kFortKnox = 0x07000027;  // marble and steel all over: at full strength a hall of mirrors (his ask)
constexpr uint32_t kNextThing = 0x14;

// The footprints go by their age alone, wherever the player is: nearing an old track must not bring it back.
struct Print {
    float at[3];
    float turn;  // 0 to 1
    float when;  // by g_played
};
constexpr float kPrintFades = 0.5f;   // the share of its time a print takes to fade, the last of it
constexpr float kPrintTrodden = 0.15f;  // a new print takes the place of those nearer than this
constexpr size_t kPrintsLeaving = gpu::kMostPrints / 8;  // the oldest of a full list, fading to make room
std::vector<Print> g_prints;  // the oldest first
float g_played = 0;           // seconds, without the pauses
save::Keep g_keep{g_prints, g_played};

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
        if (game::UnderWaterBlastLight(at)) continue;
        near.push_back({Squared(at, eye), light});
    }
    size_t count = std::min<size_t>(near.size(), gpu::kSurfaceLights);
    size_t sorted = std::min(near.size(), count + 1);
    std::partial_sort(near.begin(), near.begin() + std::ptrdiff_t(sorted), near.end(),
                      [](const Near& a, const Near& b) { return a.away < b.away; });
    // of more lights than there is room for, one fades out as the first left out comes as near as it: Missile Silo's 53
    // reach 100 m each, and taken in and out at once their glints on its flooded floor flickered at every few steps
    constexpr float kFades = 1.5f;  // metres
    const float next = sorted > count ? std::sqrt(near[count].away) : INFINITY;
    for (size_t i = 0; i < count; i++, out += 8) {
        float at[3];
        for (uint32_t c = 0; c < 3; c++) at[c] = G<float>(near[i].light + kLightAt + c * 4);
        game::ToView(at, 1, out);
        out[3] = G<float>(near[i].light + kLightReach);
        float share = std::min((next - std::sqrt(near[i].away)) / kFades, 1.0f);
        for (uint32_t c = 0; c < 3; c++) out[4 + c] = G<uint8_t>(near[i].light + kLightColour + c) / 255.0f * share;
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

// Out in the open, under something a ray meets, or in a room the level marks indoors (the game's own breath goes by
// it); from no player in a cutscene. The flag comes first: many ceilings, The Exchange's halls and library among them,
// have no collision for a ray to meet. Under a roof the flakes start a way off, for those seen through a door; a room
// marked indoors has none at all, as The Exchange's library is longer than that way.
enum class Cover { kOpen, kRoofed, kIndoors };
Cover Roofed(X86Context& ctx, uint32_t player, uint32_t room, const bones::V& from) {
    constexpr uint32_t kRoomFlags = 0x3C;
    constexpr uint32_t kIndoors = 0x10000000;
    if (R32(room + kRoomFlags) & kIndoors) return Cover::kIndoors;
    constexpr float kAside = 0.6f;
    constexpr int kMostOfThem = 4;
    int roofs = 0;
    for (auto [x, z] : {std::pair{0.0f, 0.0f}, {kAside, 0.0f}, {-kAside, 0.0f}, {0.0f, kAside}, {0.0f, -kAside}}) {
        bones::V to = from + bones::V{x, 1, z} * (player ? kRoof : kHallRoof);
        roofs += (player ? bones::Ray(ctx, player, from, to, bones::kLevelOnly)
                         : bones::RayFrom(ctx, room, from, to, bones::kLevelOnly)).met;
    }
    return roofs >= kMostOfThem ? Cover::kRoofed : Cover::kOpen;
}

// how far from the eye the flakes start, eased as the player goes in or out
float FlakesFrom(X86Context& ctx, const float (&eye)[3], float now) {
    constexpr uint32_t kCutscene = 0x1F6678;
    struct Covered {
        float inside = 0;
        float when = 0;
        Cover cover = Cover::kOpen;
        float looked = 0;  // up, the last time
    };
    static std::unordered_map<uint32_t, Covered> covers;
    const bones::V from{eye[0], eye[1], eye[2]};
    // a cutscene's camera is in no player, who may be elsewhere or out of the level
    uint32_t player = R32(kCutscene) ? 0 : PlayerAt(eye);
    uint32_t room = player ? R32(player + bones::kRoom) : bones::RoomAt(ctx, from);
    if (!room) return kFlakesFrom;
    // a cutscene cuts from one place to another: nothing to ease
    if (!player) return Roofed(ctx, player, room, from) != Cover::kOpen ? kNoFlakes : kFlakesFrom;
    constexpr float kEase = 0.6f;       // seconds
    constexpr float kLookEvery = 0.1f;  // not every frame: the rays take a slow processor a while
    auto [it, fresh] = covers.try_emplace(player);
    Covered& c = it->second;
    if (fresh || now - c.looked > kLookEvery) {
        c.cover = Roofed(ctx, player, room, from);
        c.looked = now;
    }
    float step = fresh || now - c.when > kEase ? 1.0f : (now - c.when) / kEase;
    c.inside = std::clamp(c.inside + (c.cover != Cover::kOpen ? step : -step), 0.0f, 1.0f);
    c.when = now;
    float inside = c.cover == Cover::kIndoors ? kNoFlakes : kFlakesFromInside;
    return kFlakesFrom + (inside - kFlakesFrom) * c.inside;
}

void CountPlayed() {
    static uint32_t counted = 0;
    uint32_t frame = R32(game::kFrameCount);
    if (std::exchange(counted, frame) != frame) g_played += bones::FrameSeconds();
}

// every print, by its cell (occlusion.h); how many
size_t AddPrints(std::vector<float>& params) {
    constexpr uint32_t kCells = gpu::kPrintCells * gpu::kPrintCells;
    const float lasts = float(std::max(game::Opt().footprint_seconds, 1u));
    std::erase_if(g_prints, [&](const Print& f) { return g_played - f.when >= lasts; });
    if (g_prints.empty()) return 0;
    auto cell_of = [](const Print& f) {
        auto side = [](float at) { return uint32_t(int32_t(std::floor(at))) % gpu::kPrintCells; };
        return side(f.at[2]) * gpu::kPrintCells + side(f.at[0]);
    };
    uint32_t first[kCells + 1] = {};
    for (const Print& f : g_prints) first[cell_of(f) + 1]++;
    for (uint32_t i = 0; i < kCells; i++) first[i + 1] += first[i];
    std::vector<uint32_t> words(kCells + (g_prints.size() + 1) / 2 * 4);
    for (uint32_t i = 0; i < kCells; i++) words[i] = first[i] | (first[i + 1] - first[i]) << 16;
    size_t room = gpu::kMostPrints - g_prints.size();
    for (size_t i = 0; i < g_prints.size(); i++) {
        const Print& f = g_prints[i];
        auto part = [](float at, float parts) { return uint32_t(int32_t(std::floor(at * parts))); };
        float left = (1 - (g_played - f.when) / lasts) / kPrintFades;
        float fresh = std::clamp(std::min(left, float(room + i) / kPrintsLeaving), 0.0f, 1.0f);
        uint32_t* out = &words[kCells + size_t(first[cell_of(f)]++) * 2];
        out[0] = (part(f.at[0], 256) & 0x3FFFF) | part(f.at[1], 32) << 18;
        out[1] = (part(f.at[2], 256) & 0x3FFFF) | (uint32_t(f.turn * 128) & 127) << 18 | uint32_t(fresh * 127) << 25;
    }
    size_t at = params.size();
    params.resize(at + words.size());
    std::memcpy(&params[at], words.data(), words.size() * sizeof(uint32_t));
    return g_prints.size();
}

}  // namespace

void game::AddFootprint(const float place[3], float turn) {
    std::erase_if(g_prints, [&](const Print& f) { return Squared(f.at, place) < kPrintTrodden * kPrintTrodden; });
    if (g_prints.size() >= gpu::kMostPrints) g_prints.erase(g_prints.begin());
    constexpr float kRound = 6.2831853f;
    float part = turn / kRound;
    g_prints.push_back({{place[0], place[1], place[2]}, part - std::floor(part), g_played});
}

void game::ForgetFootprints() { g_prints.clear(); }

namespace {
// Beringia's open sea, over its bed and the sky's lower half: 5000 and its level; Caviar's harbour past the map: 8000
void DrawSea() {
    game::PassParams p = game::BasePassParams();
    p[9] = gpu::kAoSurface;
    float* more = &p[gpu::kOcclusionParams];
    AddCamera(more);
    more[12] = std::fmod(Seconds(), kClock);
    more[13] = game::PcMapLake() > game::kNoPcWater ? 8000 + game::PcMapLake() : 5000 + game::PcMapSea();
    d3d::Occlusion(p.data(), uint32_t(p.size() / 4));
}
}  // namespace

// The game draws the sky after all that is solid, and before what is see-through (smoke): the sea goes between those.
void game::SeaAfterSky(uint32_t mesh) {
    static bool sky = false;
    const bool lake = PcMapLake() > kNoPcWater;  // that map's own water is marked as the sky would be
    const bool still = mesh != kNoSeaMesh && (lake || PcMapSea() > kNoPcWater) && PcMapSky(mesh);
    if (sky && !still) {
        d3d::MarksSeaSky(false);
        DrawSea();
    }
    if (still && !sky && !lake) d3d::MarksSeaSky(true);
    sky = still;
}

void game::ApplySurfaces(X86Context& ctx, bool late) {
    const Options& o = Opt();
    CountPlayed();
    PassParams p = BasePassParams();
    p[9] = gpu::kAoSurface;
    p[11] = late;
    float* more = &p[gpu::kOcclusionParams];
    AddCamera(more);
    float eye[3] = {more[3], more[7], more[11]};
    float now = Seconds();
    float* on = more + 3 * 4;
    on[0] = std::fmod(now, kClock);
    // Caviar's pods: 2, or its water's level and 1000 once one has swum in it (the renderer lays caustics under it);
    // Phoenix Base's pool and Sub Pen's pens: 3, Caviar's dark mirror without the fish pens; Missile Silo's flooded
    // floor: 1.25, about as bright as the game's own; the fountain of Bloc: 1.35
    float level = PcMapPods() ? PcMapWaterLevel() : kNoPcWater;
    uint32_t here = R32(kLevel);
    on[1] = !o.water ? 0.0f : PcMapPods() ? level > kNoPcWater ? 1000 + level : 2.0f : PcMapBasin() ? 1.35f : here == kPhoenixBase || here == kSubPen ? 3.0f : here == kMissileSilo ? 1.25f : here >= kDoubleCross && here <= kDoubleCrossLast ? 1.05f : 1.0f;
    bool mirrors = o.reflections && here != kAtlantis;
    on[2] = !mirrors ? 0.0f : here == kFortKnox ? 0.5f : 1.0f;  // and how strongly
    on[3] = o.bumps;
    // the renderer takes the flakes and the wetness down while the game draws no snow or rain
    float* weather = more + 4 * 4;
    bool snow = o.snow && !late;
    weather[0] = snow ? 1 + FlakesFrom(ctx, eye, now) : 0;
    weather[1] = snow ? kFlakes : 0;
    // it rains on none of the matches' maps: the rings the renderer takes for rain's are of steps and shots in water
    weather[2] = mirrors && !R32(kMatch);
    float* flakes = more + 5 * 4;
    for (int i = 0; i < 3; i++) flakes[i] = kFall[i] * std::fmod(now, kClock);
    flakes[3] = kFlakesLit;
    if (o.water) AddNearLights(eye, more + gpu::kSurfaceLightsAt * 4);
    static std::vector<float> all;
    all.assign(p.begin(), p.end());
    if (snow) all[size_t(weather + 3 - p.data())] = float(AddPrints(all));
    d3d::Occlusion(all.data(), uint32_t(all.size() / 4));
}
