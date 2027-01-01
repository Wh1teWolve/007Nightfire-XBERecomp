// Ambient occlusion, contact shadows and the passing lights go in once a view's opaque list is drawn: the world and its models are lit and in the depth
// buffer, and the sky's front layer, the additive and last lists, the effects and the HUD land on top.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>

#include "common/explosion_fx.h"
#include "common/heat_haze.h"
#include "common/options.h"
#include "d3d/occlusion.h"
#include "game/bones.h"
#include "game/explosions.h"
#include "game/feats.h"
#include "game/gadget_beam.h"
#include "game/match_stats.h"
#include "game/explosive_rounds.h"
#include "game/pc_maps.h"
#include "game/scene_pass.h"
#include "game/space_laser.h"
#include "game/screen_breaks.h"
#include "game/space_suit.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R16;
using kernel::R32;

constexpr uint16_t kOpaqueList = 0;  // 0xDA890's lists: opaque, additive, then the last ones
constexpr uint16_t kAdditiveList = 1;

// the projection as 0xE84A0 makes it, its columns 16 bytes apart; the draws use it times 0x2FF26C
constexpr uint32_t kProjection = 0x2FF0EC;
constexpr uint32_t kProjectionScale = 0x2FF26C;
constexpr uint32_t kScaleX = 0;
constexpr uint32_t kScaleY = 5;
constexpr uint32_t kCentreX = 2;
constexpr uint32_t kCentreY = 6;
constexpr uint32_t kDepthScale = 10;   // far / (far - near)
constexpr uint32_t kDepthOffset = 11;  // its negative times near
constexpr uint32_t kWFromZ = 14;  // 1: clip w is view z
constexpr uint32_t kWConst = 15;

// the level's linear fog as 0xE3DF0, 0xE3E60 and 0xE3F00 set it, over the scaled view z
constexpr uint32_t kFogOn = 0x2C6FBC;
constexpr uint32_t kFogSlope = 0x2FF33C;   // 1 / (end - start)
constexpr uint32_t kFogOffset = 0x2FF340;  // start / (end - start)

// the game's lights, a list: those placed with the level are in its own lighting, those with frames left pass
constexpr uint32_t kLights = 0x21570C;
constexpr uint32_t kNextLight = 0x04;
constexpr uint32_t kLightAt = 0x08;
constexpr uint32_t kLightFrames = 0x14;  // 16 bits, 0 for good
constexpr uint32_t kLightReach = 0x30;
constexpr uint32_t kLightPower = 0x34;
constexpr uint32_t kLightColour = 0x38;  // a byte each
constexpr uint32_t kLightKind = 0x3B;
constexpr uint32_t kOwnerOnly = 2;  // lights its owner's model alone
constexpr uint32_t kBlastLight = 1;  // an explosion's
constexpr uint32_t kLightOn = 0x3C;
constexpr int kMostListed = 256;
constexpr uint64_t kShotFadeMs = 100;
constexpr float kLightShare = 0.5f;  // of the power the game lights its characters with

using Params = game::PassParams;
using game::ToView;

float Projection(uint32_t i) { return G<float>(kProjection + i * 4); }

bool Perspective() {
    bool w_is_z = Projection(kWFromZ) == 1.0f && Projection(kWConst) == 0.0f;
    return w_is_z && Projection(kScaleX) != 0 && Projection(kScaleY) != 0;
}

bool Passing(uint32_t light) {
    bool lit = G<uint8_t>(light + kLightOn) && G<float>(light + kLightReach) > 0;
    return lit && R16(light + kLightFrames) && G<uint8_t>(light + kLightKind) != kOwnerOnly;
}

// an explosion (0x690A0) makes no light of its own in the game: its arguments off esp, the place an address
constexpr uint32_t kExplosionAt = 8;
constexpr uint32_t kExplosionRadius = 0x14;
constexpr uint64_t kExplosionFadeMs = uint64_t(fx::kBlastLightSeconds * 1000);
constexpr float kExplosionReach = 1.5f;  // times its radius, within these: 2.5 lit far past the blast
constexpr float kLeastReach = 4;
constexpr float kMostReach = 15;
constexpr float kPopReach = 1.7f;  // the AW50F's rounds', metres
constexpr uint64_t kPopFadeMs = 180;
constexpr float kExplosionColour[3] = {3.0f, 1.7f, 0.7f};
constexpr float kExplosionRise = 0.5f;  // off the floor it lies on

// a gunshot's light lives one frame: it is kept here and faded out over a few more
struct Flash {
    uint32_t light = 0;  // the game's, or an explosion's place's address; 0 for none
    uint64_t fade = kShotFadeMs;
    uint64_t seen = 0;   // ms
    float at[3] = {};
    float reach = 0;
    float colour[3] = {};
    bool drowned = false;  // an explosion's under water: it lights nothing, and the game's own light for it goes out
};
std::array<Flash, gpu::kMostLights> g_flashes;

// the light's own, else the one seen longest ago
Flash& FlashOf(uint32_t light) {
    Flash* oldest = &g_flashes[0];
    for (Flash& f : g_flashes) {
        if (f.light == light) return f;
        if (f.seen < oldest->seen) oldest = &f;
    }
    return *oldest;
}

uint64_t NowMs() {
    using std::chrono::milliseconds;
    auto since_boot = std::chrono::steady_clock::now().time_since_epoch();
    return uint64_t(std::chrono::duration_cast<milliseconds>(since_boot).count());
}

void AddExplosion(uint32_t at, float radius, bool drowned) {
    Flash& f = FlashOf(at);
    f.drowned = drowned;
    f.light = at;
    f.seen = NowMs();
    f.fade = game::Popping() ? kPopFadeMs : kExplosionFadeMs;
    f.reach = game::Popping() ? kPopReach : std::clamp(radius * kExplosionReach, kLeastReach, kMostReach);
    for (uint32_t i = 0; i < 3; i++) {
        f.at[i] = G<float>(at + i * 4);
        f.colour[i] = drowned ? 0 : kExplosionColour[i];
    }
    f.at[1] += kExplosionRise;
}

void FindFlashes(uint64_t now) {
    uint32_t light = R32(kLights);
    for (int i = 0; light && i < kMostListed; i++, light = R32(light + kNextLight)) {
        if (!Passing(light)) continue;
        Flash& f = FlashOf(light);
        f.light = light;
        f.drowned = false;
        f.seen = now;
        f.fade = kShotFadeMs;
        f.reach = G<float>(light + kLightReach);
        for (uint32_t c = 0; c < 3; c++) {
            f.at[c] = G<float>(light + kLightAt + c * 4);
            f.colour[c] = G<float>(light + kLightPower) * G<uint8_t>(light + kLightColour + c) / 256.0f;
        }
    }
}

// the passing lights after the base parameters; how many
uint32_t AddLights(Params& p) {
    uint64_t now = NowMs();
    FindFlashes(now);
    uint32_t count = 0;
    for (const Flash& f : g_flashes) {
        uint64_t age = now - f.seen;
        if (!f.light || age >= f.fade) continue;
        bool blast = f.fade == kExplosionFadeMs;  // up and down with its fire; a shot's goes out at once
        float left = blast ? fx::BlastLight(float(age) / 1000.0f) : 1 - float(age) / float(f.fade);
        float* out = &p[gpu::kOcclusionParams + count * 8];
        ToView(f.at, 1, out);
        out[3] = f.reach;
        for (uint32_t c = 0; c < 3; c++) out[4 + c] = f.colour[c] * left * kLightShare;
        count++;
    }
    return count;
}

// The Exchange's four parts, Skyrail, Snow Blind and Ravine; of the maps that are not the console's, Romania, Austria and
// RetroWars's Beringia and Cold Cave (pc_maps.cpp has the numbers)
bool SnowLevel() {
    constexpr uint32_t kLevel = 0x1F658C, kMatch = 0x260018, kPcMap = 0x07000026;
    constexpr uint32_t kLevels[] = {0x07000005, 0x07000006, 0x07000007, 0x07000008, 0x07000024, 0x07000029, 0x0700004B};
    constexpr uint32_t kPcMaps[] = {3, 11, 13, 18};
    const uint32_t level = R32(kLevel), map = level == kPcMap && R32(kMatch) ? game::PcMapNumber() : 0;
    return map ? std::ranges::find(kPcMaps, map) != std::end(kPcMaps) : std::ranges::find(kLevels, level) != std::end(kLevels);
}

void ApplyOcclusion() {
    Params p = game::BasePassParams();
    p[9] = game::AmbientOcclusion() == 1 ? gpu::kAoSsao : gpu::kAoGtao;
    d3d::Occlusion(p.data(), gpu::kOcclusionRects);
}

void ApplyContactShadows() {
    Params p = game::BasePassParams();
    p[9] = gpu::kAoContact;
    ToView({0, 1, 0}, 0, &p[gpu::kOcclusionParams]);
    p[gpu::kOcclusionParams + 3] = 1;  // the level casts none: along every wall they were a dark line
    d3d::Occlusion(p.data(), gpu::kOcclusionRects + 1);
}

// the game's own light of an explosion, its place's on the corners of what is near, at full power for over a second and
// then out at once: with the passing lights on, theirs of each pixel stands for it; else it rises and fades with the fire
constexpr float kGameBlastRise = 0.08f;  // s
constexpr float kGameBlastLife = 1.2f;  // s, out before the game takes it away
constexpr float kGameBlastNear = 1.0f;   // m from the explosion it came with

struct GameBlast {
    uint32_t light = 0;
    uint64_t born = 0;  // ms, its explosion's
    float power = 0;    // the game's
};
std::array<GameBlast, 8> g_game_blasts;

float GameBlastLeft(float seconds) {
    if (seconds < kGameBlastRise) return std::max(seconds / kGameBlastRise, 0.0f);
    float u = std::min((seconds - kGameBlastRise) / (kGameBlastLife - kGameBlastRise), 1.0f);
    return (1 - u) * (1 - u);
}

// the explosion of the last moments at a light's place, if any
const Flash* BlastAt(uint32_t light, uint64_t now) {
    for (const Flash& f : g_flashes) {
        if (!f.light || f.fade != kExplosionFadeMs || now - f.seen >= kExplosionFadeMs) continue;
        float d2 = 0;
        for (uint32_t c = 0; c < 3; c++) {
            float d = G<float>(light + kLightAt + c * 4) - (f.at[c] - (c == 1 ? kExplosionRise : 0));
            d2 += d * d;
        }
        if (d2 < kGameBlastNear * kGameBlastNear) return &f;
    }
    return nullptr;
}

void FadeGameBlasts() {
    uint64_t now = NowMs();
    uint32_t light = R32(kLights);
    for (int i = 0; light && i < kMostListed; i++, light = R32(light + kNextLight)) {
        if (!G<uint8_t>(light + kLightOn) || R16(light + kLightFrames)) continue;  // placed with the level, or a shot's
        // one under water's, as long as it lasts: dark for all that read it, its power or not
        float place[3] = {G<float>(light + kLightAt), G<float>(light + kLightAt + 4), G<float>(light + kLightAt + 8)};
        if (G<uint8_t>(light + kLightKind) == kBlastLight && game::UnderWaterBlastLight(place)) {
            G<float>(light + kLightPower) = 0;
            for (uint32_t c = 0; c < 3; c++) G<uint8_t>(light + kLightColour + c) = 0;
            continue;
        }
        const Flash* blast = BlastAt(light, now);
        if (!blast || !(blast->drowned || game::Opt().explosions || game::Opt().shot_lights)) continue;
        GameBlast* g = nullptr;
        for (GameBlast& b : g_game_blasts) {
            if (b.light == light && b.born == blast->seen) g = &b;
        }
        if (!g) {
            g = &g_game_blasts[0];
            for (GameBlast& b : g_game_blasts) {
                if (b.born < g->born) g = &b;
            }
            *g = {light, blast->seen, G<float>(light + kLightPower)};
        }
        float left = game::Opt().shot_lights || blast->drowned ? 0 : GameBlastLeft(float(now - g->born) / 1000.0f);
        G<float>(light + kLightPower) = g->power * left;
    }
}

void ApplyLights() {
    Params p = game::BasePassParams();
    uint32_t count = AddLights(p);
    if (!count) return;
    p[9] = gpu::kAoLights;
    p[11] = float(count);
    d3d::Occlusion(p.data(), gpu::kOcclusionRects + count * 2);
}

constexpr uint32_t kViews = 0x1F661C;  // the players'
constexpr uint32_t kViewPosition = 0xB8;
constexpr int kPlayerViews = 4;

// the player through whose eyes the view is drawn, -1 for others'
int PlayerOfView() {
    constexpr float kSame = 0.05f;
    for (int i = 0; i < kPlayerViews; i++) {
        uint32_t view = R32(kViews + uint32_t(i) * 4);
        if (!view) continue;
        float at[3], seen[3];
        for (uint32_t c = 0; c < 3; c++) at[c] = G<float>(view + kViewPosition + c * 4);
        ToView(at, 1, seen);
        if (std::abs(seen[0]) + std::abs(seen[1]) + std::abs(seen[2]) < kSame) return i;
    }
    return -1;
}

// whether the player whose view it is holds a gun: the stunner and the laser watch light the air too, with no barrel
bool HoldsGun(int player) {
    constexpr uint32_t kPlayerObjects = 0x1F6654, kCharacter = 0xB8, kController = 0xBC;
    constexpr uint32_t kWeaponInHand = 0x52, kPlayerIndex = 0x8DE;  // signed bytes
    constexpr int kBareHands = 0x01, kFirstGadget = 0x4A;           // the stunner; all past it are gadgets
    for (int i = 0; i < kPlayerViews; i++) {
        uint32_t object = R32(kPlayerObjects + uint32_t(i) * 4);
        uint32_t character = object ? R32(object + kCharacter) : 0, controller = object ? R32(object + kController) : 0;
        if (!character || !controller || G<int8_t>(controller + kPlayerIndex) != player) continue;
        int weapon = G<int8_t>(character + kWeaponInHand);
        return weapon > kBareHands && weapon < kFirstGadget;
    }
    return false;
}

// the player's own shots light the air right before the eye
void FindBarrel(int player) {
    constexpr float kNearest = 0.15f;
    constexpr float kFarthest = 1.8f;
    constexpr float kAside = 0.8f;
    uint32_t light = R32(kLights);
    float found[3] = {};
    bool firing = false;
    for (int i = 0; light && i < kMostListed && !firing; i++, light = R32(light + kNextLight)) {
        if (!Passing(light)) continue;
        float at[3];
        for (uint32_t c = 0; c < 3; c++) at[c] = G<float>(light + kLightAt + c * 4);
        ToView(at, 1, found);
        firing = found[2] > kNearest && found[2] < kFarthest && std::abs(found[0]) < kAside && std::abs(found[1]) < kAside;
    }
    game::HeatBarrel(player, found, firing);
}

void ApplyHeat() {
    int player = PlayerOfView();
    if (player >= 0 && !HoldsGun(player)) player = -1;  // nor does the last gun's barrel shimmer on with it away
    FindBarrel(player);
    game::ApplyHaze(game::BasePassParams(), player, [](const float (&world)[3], float* out) { ToView(world, 1, out); });
}

}  // namespace

void game::ToView(const float (&world)[3], float w, float* out) {
    for (uint32_t row = 0; row < 3; row++) {
        float sum = G<float>(kCamera + (row * 4 + 3) * 4) * w;
        for (uint32_t i = 0; i < 3; i++) sum += G<float>(kCamera + (row * 4 + i) * 4) * world[i];
        out[row] = sum;
    }
}

game::PassParams game::BasePassParams() {
    float fog_on = G<uint32_t>(kFogOn) ? 1.0f : 0.0f;
    float fog_slope = G<float>(kFogSlope) * G<float>(kProjectionScale);
    return {
        1 / Projection(kScaleX), 1 / Projection(kScaleY), Projection(kCentreX), Projection(kCentreY),
        Projection(kDepthOffset), Projection(kDepthScale), fog_slope, -G<float>(kFogOffset), fog_on,
        0, 1 / G<float>(kProjectionScale)};
}

// an explosion, cdecl (what went off, ...)
X86_EXTERN_FUNC(__imp__sub_000690A0);
X86_FUNC(sub_000690A0) {
    if (game::PutOffBurst(ctx.esp + 4)) return kernel::Return(ctx, 0, 0);
    uint32_t at = R32(ctx.esp + kExplosionAt);
    game::SawBurst(R32(ctx.esp + 4), at);
    game::StatsBurst(R32(ctx.esp + 4));
    float radius = G<float>(ctx.esp + kExplosionRadius);
    if (at && radius > 0) {
        float place[3] = {G<float>(at), G<float>(at + 4), G<float>(at + 8)};
        game::AddHeat(place, radius);
        game::BlastBodies(ctx, place, radius);
        game::ScreensBlasted(ctx, place, radius);
        // one under water lights nothing round it: the water thrown up is all that shows of it
        AddExplosion(at, radius, game::Explode(ctx, R32(ctx.esp + 4), place, radius, game::Popping()));
    }
    __imp__sub_000690A0(ctx, base);
    game::HideUnderWaterBlasts();  // what it made for one under water, before it is drawn once
}

// one of a view's sorted lists (view, list), cdecl
X86_EXTERN_FUNC(__imp__sub_000DA890);
X86_FUNC(sub_000DA890) {
    uint16_t list = kernel::R16(ctx.esp + 8);
    uint32_t view = R32(ctx.esp + 4);
    if (list == kOpaqueList) {
        FadeGameBlasts();
        game::HideUnderWaterBlasts();
    }
    static bool over = false;
    constexpr uint16_t kLastList = 2;
    const uint32_t index = ctx.esi;
    if (over) return __imp__sub_000DA890(ctx, base);
    game::HoldSight(view, list);
    __imp__sub_000DA890(ctx, base);
    if (list == kLastList) over = true, game::DrawHeldSight(ctx, view, index), over = false;
    game::SeaAfterSky(game::kNoSeaMesh);
    if (list == kOpaqueList) game::DrawPcMapMarks(ctx, view);
    if (list == kAdditiveList && game::Opt().water && Perspective()) game::ApplySurfaces(ctx, true);
    if (list == kAdditiveList && Perspective()) game::DrawSpaceLasers(ctx);
    if (list == kAdditiveList && Perspective()) game::DrawExplosions();
    if (list == kAdditiveList && game::Opt().heat_haze && Perspective()) ApplyHeat();
    if (list != kOpaqueList || !Perspective()) return;
    game::SeeThroughVisor(game::BasePassParams(), PlayerOfView());
    game::g_snow_level = SnowLevel();
    if (game::AmbientOcclusion()) ApplyOcclusion();
    if (game::Opt().contact_shadows) ApplyContactShadows();
    if (game::Opt().explosions) game::DrawScorches();
    if (game::Opt().shot_lights) ApplyLights();
    if (game::MarksSurfaces()) game::ApplySurfaces(ctx, false);
}
