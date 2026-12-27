// Reflections on ice, a sea, ambient occlusion and contact shadows go in once a view's opaque passes are drawn (0x8CFA0): the
// sky, the world's opaque lists, the cars and the people are lit and in the depth buffer, and the world's alpha list
// (0xC8370), the effects and the HUD land on top.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "common/explosion_fx.h"
#include "common/heat_haze.h"
#include "common/options.h"
#include "d3d/dynamic_lights.h"
#include "d3d/occlusion.h"
#include "driving/explosions.h"
#include "driving/fpsfixes/frame_rate.h"
#include "dsound/dsound.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

// the view (esi at 0x8D04A): its camera, whose projection 0xE46D0 makes at +0x40, D3DX's row layout
constexpr uint32_t kViewCamera = 0x18;
constexpr uint32_t kCameraProjection = 0x40;
constexpr uint32_t kScaleX = 0;
constexpr uint32_t kScaleY = 5;
constexpr uint32_t kCentreX = 8;
constexpr uint32_t kCentreY = 9;
constexpr uint32_t kDepthScale = 10;  // far / (far - near)
constexpr uint32_t kWFromZ = 11;      // 1: clip w is view z
constexpr uint32_t kDepthOffset = 14;  // its negative times near
constexpr uint32_t kWConst = 15;
constexpr uint32_t kCameraView = 0x80;  // world to view, the same layout

// the fog render states 0xE7950 to 0xE7A20 write into D3D_RenderState (0x175628), by D3DRS index 92 to 95
constexpr uint32_t kFogEnable = 0x175798;
constexpr uint32_t kFogTableMode = 0x17579C;
constexpr uint32_t kFogStart = 0x1757A0;
constexpr uint32_t kFogEnd = 0x1757A4;
constexpr uint32_t kFogLinear = 3;  // D3DFOG_LINEAR

constexpr uint32_t kMissionName = 0x244084;
constexpr char kAlpineEscape[] = "snow1a_mis3";
constexpr uint32_t kVehicles = 0x234E40;  // pointers to the first and past the last of a list, the player's first
constexpr uint32_t kVehiclesEnd = 0x234E44;
constexpr uint32_t kVehicleBody = 0x4A;  // its number
constexpr uint32_t kVehicleDrawn = 0x4C;
constexpr uint32_t kVehicleDriven = 0x3FF;  // byte: 0 once its driver is gone or it is a wreck
constexpr uint32_t kDrawnHeadlights = 0x26C;  // of its switches, a float: its lamps and their glare show
constexpr uint32_t kBodies = 0x233FF0;
constexpr uint32_t kBodiesMoved = 4;
constexpr uint32_t kBodiesBefore = 0x1C;
constexpr uint32_t kBodiesNow = 0x28;
constexpr uint32_t kBodySize = 0x80;
constexpr uint32_t kBodyPlace = 0x10;
constexpr uint32_t kBodyTurn = 0x5C;  // pointer to its matrix
constexpr uint32_t kTurnAhead = 0x20;
constexpr uint32_t kGlowDistance = 0x191B58;  // 14

using Params = std::array<float, gpu::kOcclusionMostParams>;

struct Fog {
    float slope = 0;
    float offset = 0;
    float on = 0;
};

float Projection(uint32_t camera, uint32_t i) { return G<float>(camera + kCameraProjection + i * 4); }

bool Perspective(uint32_t camera) {
    bool w_is_z = Projection(camera, kWFromZ) == 1.0f && Projection(camera, kWConst) == 0.0f;
    return w_is_z && Projection(camera, kScaleX) != 0 && Projection(camera, kScaleY) != 0;
}

// the linear fog over view z; other modes are left out
Fog LinearFog() {
    float start = G<float>(kFogStart);
    float end = G<float>(kFogEnd);
    bool linear = R32(kFogEnable) && R32(kFogTableMode) == kFogLinear && end > start;
    if (!linear) return {};
    return {1 / (end - start), start / (end - start), 1.0f};
}

Params BaseParams(uint32_t camera) {
    Fog fog = LinearFog();
    return {
        1 / Projection(camera, kScaleX), 1 / Projection(camera, kScaleY), Projection(camera, kCentreX),
        Projection(camera, kCentreY), Projection(camera, kDepthOffset), Projection(camera, kDepthScale), fog.slope,
        -fog.offset, fog.on, 0, 1.0f};
}

void ApplyOcclusion(uint32_t camera) {
    Params p = BaseParams(camera);
    p[9] = game::AmbientOcclusion() == 1 ? gpu::kAoSsao : gpu::kAoGtao;
    d3d::Occlusion(p.data(), gpu::kOcclusionRects);
}

void ApplyContactShadows(uint32_t camera) {
    Params p = BaseParams(camera);
    p[9] = gpu::kAoContact;
    // the world's up in the view: the matrix's second row
    for (uint32_t i = 0; i < 3; i++) p[gpu::kOcclusionParams + i] = G<float>(camera + kCameraView + (4 + i) * 4);
    d3d::Occlusion(p.data(), gpu::kOcclusionRects + 1);
}

uint32_t g_camera = 0;  // the view's being drawn

// the game's own camera looks down -z: its clip w is the negative of view z
bool LooksBack(uint32_t camera) {
    return Projection(camera, kWFromZ) == -1.0f && Projection(camera, kWConst) == 0.0f && Projection(camera, kScaleX) != 0 &&
        Projection(camera, kScaleY) != 0;
}

// ahead is +z, as the passes have it
void ToView(const float (&world)[3], float* out) {
    auto row = [](uint32_t r, uint32_t c) { return G<float>(g_camera + kCameraView + (r * 4 + c) * 4); };
    for (uint32_t c = 0; c < 3; c++) out[c] = world[0] * row(0, c) + world[1] * row(1, c) + world[2] * row(2, c) + row(3, c);
    if (LooksBack(g_camera)) out[2] = -out[2];
}

// for the passes that take either camera
Params EitherParams(uint32_t camera) {
    Params p = BaseParams(camera);
    if (LooksBack(camera)) {
        for (uint32_t i : {2, 3, 5}) p[i] = -p[i];  // the centre and the depth scale go with view z
    }
    return p;
}

void ApplyHeat(uint32_t camera) {
    g_camera = camera;
    game::ApplyHaze(EitherParams(camera), -1, ToView);
}

// a place (w 1) or a direction (w 0) in the view, ahead +z
void ToViewW(const float (&world)[3], float w, float* out) {
    auto row = [](uint32_t r, uint32_t c) { return G<float>(g_camera + kCameraView + (r * 4 + c) * 4); };
    for (uint32_t c = 0; c < 3; c++) out[c] = world[0] * row(0, c) + world[1] * row(1, c) + world[2] * row(2, c) + w * row(3, c);
    if (LooksBack(g_camera)) out[2] = -out[2];
}

// IMPROVED EXPLOSIONS and EXPLOSION SHAKE in the driving missions (common/explosion_fx.cpp). Their explosions give a
// kind (0x1C3634 names them) and no radius, and the level no rays here: each kind has a size of its own, the floor a
// little under those that go off on the ground and none under those in the air (what falls goes on behind the ground),
// no walls. Deep Descent's, under water, stay the game's own alone.
struct Look {
    float radius;  // metres, as on foot
    float grow;    // and the more of it, seen from a car
    bool ground;   // goes off on the ground
    bool fire;     // false: a flash of light alone
};
constexpr Look kLooks[] = {
    {10, 2.0f, true, true},  // 0 Explosion: a car's or a helicopter's end
    {6, 1.2f, false, true},  // 1 ShellExplosion
    {8, 1.5f, false, true},  // 2 MissileExplosion: rockets, and the explosive rounds of Super Bullets
    {8, 1.5f, true, true},   // 3 MineExplosion
    {8, 1.2f, true, true},   // 4 FireExplosion
    {3, 1.0f, false, false},  // 5 FlamerExplosion
    {3, 1.0f, false, false},  // 6 FlashExplosion
    {12, 3.0f, true, true},   // 7 NuclearExplosion
};
constexpr Look kOtherLook = {4, 1.0f, false, true};
constexpr float kFloorUnder = 0.5f;  // metres
constexpr char kDeepDescent[] = "uw_mis11";
constexpr uint32_t kClockState = 0x233FF0 + 0xE34, kClockPaused = 3;  // as frame_rate.cpp
constexpr float kTickSeconds = 0.016f;
float g_eye[3] = {};  // the last view's, in the world
bool g_seen_eye = false;

constexpr uint32_t kMission = 0x244504;  // as cheats.cpp: 1 to 8, in its low byte
void ClearFlashes();

// the frame's step, once whatever the views, by the game's clock; a new mission or a long stop (a load) clears them,
// as on foot, so that one mission's debris and marks do not lie about the next one's start
void Advance() {
    static uint32_t frame = 0, mission = 0;
    static std::chrono::steady_clock::time_point stepped;
    auto at = std::chrono::steady_clock::now();
    uint32_t here = R32(kMission) & 0xFF;
    if (here != mission || at - stepped > std::chrono::seconds(2)) {
        fx::Clear();
        ClearFlashes();
    }
    mission = here;
    stepped = at;
    uint32_t now = driving::FrameCount();
    if (now == frame) return;
    frame = now;
    bool paused = R32(kClockState) == kClockPaused;
    fx::Step(paused ? 0.0f : float(driving::FrameTicks()) * kTickSeconds);
}

// the explosions' light on what is near: as the shots' and explosions' on foot, up and down with the fire
struct Flash {
    float at[3] = {};
    float made = -1e9f;
};
std::array<Flash, 4> g_flashes;
size_t g_next_flash = 0;
void ClearFlashes() { g_flashes = {}; }
constexpr float kFlashSeconds = fx::kBlastLightSeconds, kFlashReach = 14, kFlashShare = 0.5f;
float g_flash_reach[4] = {kFlashReach, kFlashReach, kFlashReach, kFlashReach};
float g_flash_share[4] = {kFlashShare, kFlashShare, kFlashShare, kFlashShare};
// close by, ours stays near the original's: the game's own fireball already fills the view (his word: a blast 2 m off
// whited out the screen), so within kNear our fire and smoke shrink to kNearShare of their size and the light to
// kNearLight of its own; the sparks stay whole (shrunk with the rest they had all but gone, his word: "missing the
// sparks and some of the glow")
constexpr float kNear = 12, kNearShare = 0.3f, kNearLight = 0.6f;
constexpr float kFlashColour[3] = {3.0f, 1.7f, 0.7f};

void ApplyFlashes(uint32_t camera) {
    Params p = EitherParams(camera);
    uint32_t count = 0;
    for (const Flash& f : g_flashes) {
        float age = fx::Clock() - f.made;
        if (age < 0 || age >= kFlashSeconds || count >= gpu::kMostLights) continue;
        float* out = &p[gpu::kOcclusionParams + count * 8];
        ToViewW(f.at, 1, out);
        out[3] = g_flash_reach[&f - g_flashes.data()];
        for (uint32_t c = 0; c < 3; c++) out[4 + c] = kFlashColour[c] * fx::BlastLight(age) * g_flash_share[&f - g_flashes.data()];
        count++;
    }
    if (!count) return;
    p[9] = gpu::kAoLights;
    p[11] = float(count);
    d3d::Occlusion(p.data(), gpu::kOcclusionRects + count * 2);
}

void ApplyExplosions(uint32_t camera) {
    g_camera = camera;
    // the eye in the world: the view's place undone by its turn
    for (uint32_t i = 0; i < 3; i++) {
        g_eye[i] = 0;
        for (uint32_t c = 0; c < 3; c++) g_eye[i] -= G<float>(camera + kCameraView + (12 + c) * 4) * G<float>(camera + kCameraView + (i * 4 + c) * 4);
    }
    g_seen_eye = true;
    if (!game::Opt().explosions) return;
    Advance();
    ApplyFlashes(camera);
    fx::Draw(EitherParams(camera), ToViewW);
}

// the view to the world: each row a world axis in the view, then the eye's place along it
void AddWorld(uint32_t camera, Params& p) {
    float ahead = LooksBack(camera) ? -1.0f : 1.0f;
    for (uint32_t axis = 0; axis < 3; axis++) {
        float* row = &p[gpu::kOcclusionParams + axis * 4];
        row[3] = 0;
        for (uint32_t c = 0; c < 3; c++) {
            float turn = G<float>(camera + kCameraView + (axis * 4 + c) * 4);
            row[c] = c == 2 ? turn * ahead : turn;
            row[3] -= turn * G<float>(camera + kCameraView + (12 + c) * 4);
        }
    }
}

// the lakes' and rivers' ice mirrors the scene
void ApplyIce(uint32_t camera) {
    Params p = EitherParams(camera);
    p[9] = gpu::kAoIce;
    AddWorld(camera, p);
    d3d::Occlusion(p.data(), gpu::kOcclusionRects + 3);
}

// Island Infiltration's sea: the shader of Beringia's (game/surfaces.cpp), out to the horizon in place of the game's,
// a sheet some 600 m across that goes along with the sky, its picture repeating. What is see-through at the shore (surf,
// splashes) goes over it. The three parts: the drive, the flight and the last.
struct Sea {
    const char* mission;
    float level;  // metres, of the beaches' surf and of the rivers' mouths
};
constexpr Sea kSeas[] = {{"junglea_mis13a", -31}, {"jungleb_mis13b", -594.1f}, {"junglec_mis13c", -594.1f}};

void ApplySea(uint32_t camera) {
    constexpr double kClock = 600;       // surface_hlsl.h's kTurn: a whole number of the waves' rounds
    constexpr float kIslandSea = 20000;  // to the shader, with the level
    for (const Sea& sea : kSeas) {
        if (std::strcmp(&G<char>(kMissionName), sea.mission)) continue;
        Params p = EitherParams(camera);
        p[9] = gpu::kAoSurface;
        AddWorld(camera, p);
        float* more = &p[gpu::kOcclusionParams];
        more[12] = float(std::fmod(std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(), kClock));
        more[13] = kIslandSea + sea.level;
        more[14] = float(&sea - kSeas);
        d3d::Occlusion(p.data(), uint32_t(p.size() / 4));
        return;
    }
}

// a beam from a vehicle's front, where it is in the game's list of bodies
bool BeamOf(uint32_t vehicle, gpu::lights::Beam& beam, float place[3]) {
    constexpr float kFront = 1.5f;
    uint32_t bodies = R32(kBodies + (G<uint8_t>(kBodies + kBodiesMoved) ? kBodiesNow : kBodiesBefore));  // as 0xB2700
    uint32_t body = bodies + uint32_t(int32_t(G<int16_t>(vehicle + kVehicleBody))) * kBodySize;
    uint32_t turn = R32(body + kBodyTurn);
    if (!turn) return false;
    for (uint32_t i = 0; i < 3; i++) {
        place[i] = G<float>(body + kBodyPlace + i * 4);
        beam.ahead[i] = G<float>(turn + kTurnAhead + i * 4);
        beam.at[i] = place[i] + beam.ahead[i] * kFront;
    }
    return true;
}

bool HeadlightsOn(uint32_t vehicle) {
    uint32_t drawn = R32(vehicle + kVehicleDrawn);
    return drawn && G<uint8_t>(vehicle + kVehicleDriven) && G<float>(drawn + kDrawnHeadlights) > 0;
}

// The game ends each view by setting next frame's glow for the headlights of the player's vehicle (0x8CE50), and gives
// the others' headlights a glare alone: the renderer is told of a beam for the player's and for the nearest of the
// others. In Alpine Escape alone: the beams were made for its dark forest, the other missions keep the glow.
void ShowHeadlights() {
    using gpu::lights::Beam;
    constexpr float kFades = 110, kGone = 150;  // meters from the player
    constexpr uint32_t kMostVehicles = 64;
    gpu::lights::InVehicle();
    uint32_t list = R32(kVehicles), end = R32(kVehiclesEnd);
    if (!list || end <= list || !R32(list) || std::strcmp(&G<char>(kMissionName), kAlpineEscape) != 0) return;
    Beam own{.strength = 1};
    float at[3], glow[3];
    if (!BeamOf(R32(list), own, at)) return;
    for (int i = 0; i < 3; i++) glow[i] = own.ahead[i] * G<float>(kGlowDistance) + at[i];

    struct Other {
        float away;
        Beam beam;
    };
    std::array<Other, kMostVehicles> others;
    size_t count = 0;
    for (uint32_t v = list + 4; v < end && count < others.size(); v += 4) {
        Other& o = others[count];
        o.beam = {.cold = 1};
        float place[3];
        if (!R32(v) || !HeadlightsOn(R32(v)) || !BeamOf(R32(v), o.beam, place)) continue;
        o.away = std::hypot(place[0] - at[0], place[1] - at[1], place[2] - at[2]);
        o.beam.strength = std::clamp((kGone - o.away) / (kGone - kFades), 0.0f, 1.0f);
        if (o.beam.strength > 0) count++;
    }
    std::sort(others.begin(), others.begin() + count, [](const Other& a, const Other& b) { return a.away < b.away; });

    std::array<Beam, gpu::lights::kBeams> beams{own};
    count = std::min(count, beams.size() - 1);
    for (size_t i = 0; i < count; i++) beams[i + 1] = others[i].beam;
    gpu::lights::Headlights(glow, beams.data(), int(count) + 1);
}

}  // namespace

void driving::Explode(uint32_t kind, const float (&at)[3]) {
    if (!std::isfinite(at[0]) || !std::isfinite(at[1]) || !std::isfinite(at[2])) return;
    const Look& look = kind < std::size(kLooks) ? kLooks[kind] : kOtherLook;
    const float away = g_seen_eye ? std::hypot(at[0] - g_eye[0], at[1] - g_eye[1], at[2] - g_eye[2]) : 1e9f;
    const float off = kNearShare + (1 - kNearShare) * std::clamp((away - look.radius * 0.5f) / kNear, 0.0f, 1.0f);
    if (game::Opt().spatial_sound && g_seen_eye) {
        dsound::Boom(1 - std::clamp((away - look.radius) / (8 * look.radius + 10), 0.0f, 1.0f));
    }
    if (!game::Opt().explosions && !game::Opt().explosion_shake) return;
    if (!std::strcmp(&G<char>(kMissionName), kDeepDescent)) return;
    Advance();
    if (game::Opt().explosion_shake && look.fire) fx::Jolt(at, look.radius);
    if (!game::Opt().explosions) return;
    size_t n = g_next_flash;
    g_next_flash = (g_next_flash + 1) % g_flashes.size();
    g_flashes[n] = {{at[0], at[1] + 0.5f, at[2]}, fx::Clock()};
    const float lit = kNearLight + (1 - kNearLight) * (off - kNearShare) / (1 - kNearShare);
    g_flash_reach[n] = kFlashReach * look.grow * (0.5f + 0.5f * off);
    g_flash_share[n] = kFlashShare * lit;
    if (!look.fire) return;
    fx::Room room;
    if (look.ground) {
        room.floor = at[1] - kFloorUnder;
        room.floor_known = true;
    }
    fx::Burst(at, look.radius, room, false, look.grow, off);  // the game leaves its own scorch marks here
}

// the view's camera, as the draw copied it before taking its view (0x96EF0: copy, the game's camera layout): turned a
// little about its own axes when an explosion is near, its world and view both
void driving::ShakeCamera(uint32_t copy) {
    // its world, 4x4 in rows: right, up, ahead, place. The draw next turns its ahead about (0x78500), which marks the
    // view to be made again from the world (0x784A0): turning the world's rows is enough
    constexpr uint32_t kWorld = 0x10;
    if (!game::Opt().explosion_shake) return;
    Advance();
    float* w = &G<float>(copy + kWorld);
    float eye[3] = {w[12], w[13], w[14]};
    float turn[3];
    if (!fx::Shake(eye, turn)) return;
    auto turn_rows = [&](int a, int b, float angle) {
        float cs = std::cos(angle), sn = std::sin(angle);
        for (int c = 0; c < 3; c++) {
            float x = w[a * 4 + c], y = w[b * 4 + c];
            w[a * 4 + c] = x * cs - y * sn;
            w[b * 4 + c] = x * sn + y * cs;
        }
    };
    turn_rows(0, 2, turn[0]);  // about up
    turn_rows(1, 2, turn[1]);  // about right
    turn_rows(0, 1, turn[2]);  // about ahead
}

// an explosion goes off, thiscall with seven arguments: its kind first, its place's address fourth
X86_EXTERN_FUNC(__imp__sub_000B5D50);
X86_FUNC(sub_000B5D50) {
    constexpr uint32_t kKind = 4, kPlace = 0x10;
    constexpr float kRadius = 4;
    if (uint32_t at = R32(ctx.esp + kPlace)) {
        float place[3] = {G<float>(at), G<float>(at + 4), G<float>(at + 8)};
        game::AddHeat(place, kRadius);
        driving::Explode(R32(ctx.esp + kKind), place);
    }
    __imp__sub_000B5D50(ctx, base);
}

// Alpine Escape and Enemies Vanquished, snow1a_mis3 and snow2a_mis4
bool SnowMission() {
    return !std::strncmp(&G<char>(kMissionName), "snow", 4);
}

// at 0x8D04A, after the cars and people and before the world's alpha list; the view in esi
void DrivingAmbientOcclusion(X86Context& ctx, uint8_t*) {
    ShowHeadlights();
    uint32_t camera = R32(ctx.esi + kViewCamera);
    if (!camera) return;
    if (LooksBack(camera) || Perspective(camera)) {
        if (game::Opt().water) ApplySea(camera);
        if (game::Opt().shiny_cars) ApplyIce(camera);
        ApplyExplosions(camera);
        if (game::Opt().heat_haze) ApplyHeat(camera);
    }
    if (!Perspective(camera)) return;
    game::g_snow_level = SnowMission();
    if (game::AmbientOcclusion()) ApplyOcclusion(camera);
    if (game::Opt().contact_shadows) ApplyContactShadows(camera);
}
