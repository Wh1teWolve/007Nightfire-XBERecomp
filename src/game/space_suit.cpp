#include "game/space_suit.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

#include "common/match_slots.h"
#include "common/options.h"
#include "common/save_keep.h"
#include "game/hud_marks.h"
#include "game/sharp_hud.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using namespace game::hud;
using kernel::G;
using kernel::R32;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kLevel = 0x1F658C, kEquinox = 0x0700001B;
constexpr uint32_t kMultiplayer = 0x260018;
constexpr float kSunWay[3] = {1043.2f, 859.8f, -286.0f};  // the sun's picture in the sky's model (d3d/sky_hlsl.h)
constexpr float kPi = 3.14159265f, kDegrees = 180 / kPi;

bool InSpace() { return R32(kLevel) == kEquinox; }

// a player of a match who plays as Bond or Drake in a spacesuit, alive and seeing with their own eyes
bool SuitedInMatch(int player) {
    constexpr uint32_t kCharacters = match_slots::kCharacters, kObjects = match_slots::kObjects, kSize = match_slots::kSize;
    constexpr uint32_t kBondSpacesuit = 0x0E, kDrakeSpacesuit = 0x28, kType = 0xDB, kController = 0xBC, kCraft = 0x808;
    constexpr uint8_t kAlive = 3;
    if (player < 0 || !R32(kMultiplayer)) return false;
    const uint32_t plays = R32(kCharacters + uint32_t(player) * kSize);
    if (plays != kBondSpacesuit && plays != kDrakeSpacesuit) return false;
    uint32_t object = R32(kObjects + uint32_t(player) * kSize);
    if (!object || G<uint8_t>(object + kType) != kAlive) return false;
    uint32_t controller = R32(object + kController);
    return controller && !R32(controller + kCraft);  // a missile's view has no helmet
}

// the sky's model to the world, rows, as it was last drawn: it turns all the time
float g_sky[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
bool g_sky_drawing = false;

constexpr uint32_t kPlayers = 4;
game::PassParams g_visor[kPlayers];  // of each player's view
bool g_worn[kPlayers] = {};          // it is still to be drawn

bool Split() { return R32(kMultiplayer) && R32(kViews + 4); }  // player 2 has a view

void Draw(uint32_t i) {
    g_worn[i] = false;
    d3d::Occlusion(g_visor[i].data(), gpu::kOcclusionRects + 2);
}

struct Suit {
    uint32_t player = 0;  // its object: another one after a death or a new start
    uint32_t controller = 0;
    Clock::time_point last;
    float worn = 0;  // seconds, without the pauses
    float at[3] = {};
    float speed = 0;  // meters a second
    float told = 0;   // how far a message at the view's top has taken the place of the compass, of 1
    float heading = 0, turn = 0, climb = 0, pitch = 0;  // degrees, and those a second
};
Suit g_suit;
save::Keep g_keep{g_suit};

constexpr uint32_t kViewAt = 0xB8, kViewMatrix = 0x144;  // the world's axes to the view's, a row each

float Wrap(float degrees) { return degrees - 360 * std::floor(degrees / 360); }
float Nearest(float degrees) { return Wrap(degrees + 180) - 180; }
int Whole(float v) { return int(std::lround(v)); }

template <class... Args>
std::string Format(const char* how, Args... args) {
    char text[32];
    std::snprintf(text, sizeof text, how, args...);
    return text;
}

// NEW OBJECTIVE and the like, over the place of the compass: the panel's stage is 0 while it waits for one
bool MessageShown(uint32_t controller) {
    constexpr uint32_t kHud = 0x770, kPanels = 8, kPanelSize = 0x20, kMessages = 3;
    constexpr uint32_t kDescriptor = 0x1813EC, kState = 4, kShown = 0x1C, kStage = 4;
    uint32_t hud = R32(controller + kHud), panel = hud + kPanels + kMessages * kPanelSize;
    if (!hud || R32(panel) != kDescriptor || !G<uint8_t>(panel + kShown)) return false;
    uint32_t state = R32(panel + kState);
    return state && R32(state + kStage) != 0;
}

void Track(Suit& s, uint32_t view) {
    constexpr uint32_t kPlayerObjects = 0x1F6654, kPaused = 0x1F65D0;
    constexpr float kEase = 0.15f, kLeap = 20;  // seconds, and meters in a frame: it was put elsewhere
    uint32_t player = R32(kPlayerObjects);
    Clock::time_point now = Clock::now();
    float passed = std::min(std::chrono::duration<float>(now - s.last).count(), 0.1f);
    bool first = s.player != player;
    if (first) s = {};
    if (!first && passed < 0.001f) return;
    s.player = player;
    s.last = now;
    if (G<uint8_t>(kPaused)) return;
    float ahead[3], at[3], moved = 0;
    for (uint32_t i = 0; i < 3; i++) {
        ahead[i] = G<float>(view + kViewMatrix + 8 + i * 16);
        at[i] = G<float>(view + kViewAt + i * 4);
        moved += (at[i] - s.at[i]) * (at[i] - s.at[i]);
        s.at[i] = at[i];
    }
    float heading = Wrap(std::atan2(-ahead[0], ahead[2]) * kDegrees);
    float pitch = std::asin(std::clamp(ahead[1], -1.0f, 1.0f)) * kDegrees;
    if (!first) {
        float eased = 1 - std::exp(-passed / kEase);
        moved = std::sqrt(moved);
        if (moved < kLeap) s.speed += (moved / passed - s.speed) * eased;
        s.turn += (Nearest(heading - s.heading) / passed - s.turn) * eased;
        s.climb += ((pitch - s.pitch) / passed - s.climb) * eased;
        s.worn += passed;
        constexpr float kGives = 0.2f;  // seconds
        s.told = std::clamp(s.told + (MessageShown(s.controller) ? passed : -passed) / kGives, 0.0f, 1.0f);
    }
    s.heading = heading, s.pitch = pitch;
}

// the readouts lie on the curved visor: higher in the middle than at its sides
float Curved(float x) { return x * x * 0.07f; }

void DrawCompass(Painter& p, const Suit& s) {
    constexpr float kTop = -0.86f, kHalf = 0.42f, kDegree = 0.0095f;
    constexpr std::string_view kWinds[] = {"N", "E", "S", "W"};
    int first = int(s.heading / 5) - 9;
    for (int mark = first; mark <= first + 19; mark++) {
        float x = (float(mark) * 5 - s.heading) * kDegree, y = kTop + Curved(x);
        float fade = std::clamp((1 - std::fabs(x) / kHalf) * 3, 0.0f, 1.0f);
        p.Draw(mark % 3 ? kTickUpright : kTickUprightLong, x, y, fade * 0.7f);
        if (mark % 6) continue;
        int degrees = Whole(Wrap(float(mark) * 5));
        std::string text = degrees % 90 ? Format("%03d", degrees) : std::string(kWinds[degrees / 90 % 4]);
        p.Text(text, x, y + 0.04f, 0, true, fade * 0.8f);
    }
    p.Draw(kCaretUp, 0, kTop - 0.035f, 0.9f, false, true);
}

// a name, its share of 1 as a row of cells, and the number
void DrawGauge(Painter& p, std::string_view name, float share, float x, float y, float alpha) {
    constexpr int kCells = 10;
    float middle = y + p.Small() / 2, bar = x + p.Small() * 5.2f;
    p.Text(name, x, y, -1, true, alpha);
    for (int i = 0; i < kCells; i++) {
        float lit = std::clamp(share * kCells - float(i), 0.0f, 1.0f);
        p.Draw(kCell, bar + float(i) * 0.0135f, middle, alpha * (0.2f + 0.7f * lit));
    }
    p.Text(Format("%d%%", Whole(share * 100)), bar + kCells * 0.0135f + 0.015f, y, -1, true, alpha);
}

float HealthOf(uint32_t controller) {
    constexpr uint32_t kHealthLeft = 0x824, kPlayer = 0x8DE;  // of 100 and the player's handicap
    constexpr uint32_t kHandicaps = match_slots::kHandicaps, kProfileSize = match_slots::kSize;
    int32_t handicap = G<int32_t>(kHandicaps + uint32_t(G<int8_t>(controller + kPlayer)) * kProfileSize);
    return std::clamp(G<float>(controller + kHealthLeft) / std::max(float(handicap) + 100, 1.0f), 0.0f, 1.0f);
}

}  // namespace

void game::SkyToWorld(const float (&way)[3], float* out) {
    for (int i = 0; i < 3; i++) out[i] = way[0] * g_sky[0][i] + way[1] * g_sky[1][i] + way[2] * g_sky[2][i];
}

// the sky's models of a view, cdecl (view, group)
X86_EXTERN_FUNC(__imp__sub_000D9D60);
X86_FUNC(sub_000D9D60) {
    g_sky_drawing = InSpace();
    __imp__sub_000D9D60(ctx, base);
    g_sky_drawing = false;
}

void game::SawModel(uint32_t drawn, uint32_t matrix) {
    if (!g_sky_drawing) return;
    for (uint32_t i = 0; i < 9; i++) g_sky[i / 3][i % 3] = G<float>(matrix + i / 3 * 16 + i % 3 * 4);
}

void game::SeeThroughVisor(const PassParams& base, int player) {
    bool visor = Opt().space_visor && player >= 0;
    bool space = InSpace();
    if (!space && player < 0) return;
    uint32_t i = space ? 0 : uint32_t(std::max(player, 0));
    g_worn[i] = space ? visor || Opt().space_flares : visor && SuitedInMatch(player);
    if (!g_worn[i]) return;
    PassParams& p = g_visor[i];
    p = base;
    p[9] = float(gpu::kAoVisor);
    float* out = &p[gpu::kOcclusionParams];
    float sun[3] = {0.3f, 0.9f, 0.3f};  // a match's maps have no known sun: the helmet is lit from above
    if (space) SkyToWorld(kSunWay, sun);
    ToView(sun, 0, out);
    float length = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
    for (int k = 0; k < 3 && length > 0; k++) out[k] /= length;
    out[3] = !space ? -1.0f : Opt().space_flares && length > 0 ? 1.0f : 0.0f;
    constexpr float kFarthest = 4000;
    float share = 1 - base[5], far = share != 0 ? base[4] / share : kFarthest;
    float ahead[3];
    for (uint32_t k = 0; k < 3; k++) ahead[k] = G<float>(kCamera + (8 + k) * 4);
    out[4] = visor ? 1.0f : 0.0f;
    out[5] = far > 0 ? far : kFarthest;
    out[6] = std::atan2(ahead[0], ahead[2]);
    out[7] = std::asin(std::clamp(ahead[1], -1.0f, 1.0f));
}

void game::DrawVisor() {
    if (g_worn[0]) Draw(0);
    std::fill(std::begin(g_worn), std::end(g_worn), false);
}

// the end of a player's view, its number in ebp. 0xDAC20 goes through all the views pass by pass, so split screen's
// visors each go on here, over the sky and all; a lone view's goes on later, before the HUD
X86_EXTERN_FUNC(__imp__sub_000A3560);
X86_FUNC(sub_000A3560) {
    constexpr uint32_t kFromLoop = 0xDAE29;
    uint32_t i = R32(ctx.esp) == kFromLoop ? ctx.ebp : kPlayers;
    __imp__sub_000A3560(ctx, base);
    if (i < kPlayers && g_worn[i] && Split()) Draw(i);
}

void game::SuitFrame(uint32_t controller, uint32_t slot) {
    constexpr uint32_t kItems = 8, kItemCount = 0x18, kShown = 0x1C, kPlayerIndex = 0x8DE;
    constexpr uint32_t kColour = 0x10, kX = 0x24, kY = 0x26, kW = 0x2C, kH = 0x2E, kLayer = 0x38;
    constexpr uint8_t kHidden = 0xFF, kFlares = 0x31;
    uint32_t items = R32(slot + kItems), count = kernel::R16(slot + kItemCount), view = R32(kViews);
    if (!InSpace() || !G<uint8_t>(slot + kShown) || !items || !count || !view) return;
    if (G<int8_t>(controller + kPlayerIndex) != 0) return;
    g_suit.controller = controller;
    Track(g_suit, view);
    g_suit.controller = controller;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t item = R32(items + i * 4);
        if (item && Opt().space_flares) G<uint8_t>(item + kLayer) = kHidden;
    }
    // the readouts are drawn in the place of the last and faintest flare
    uint32_t item = R32(items + (count - 1) * 4);
    if (!item) return;
    if (!Opt().space_suit_hud) return MarkSharp(item, Sharp::No);
    MarkSharp(item, Sharp::SuitHud);
    G<uint32_t>(item + kColour) = 0xFFFFFFFF;
    G<int16_t>(item + kX) = int16_t(kFrameWidth / 2);
    G<int16_t>(item + kY) = int16_t(kFrameHeight / 2);
    G<uint16_t>(item + kW) = G<uint16_t>(item + kH) = 16;
    G<uint8_t>(item + kLayer) = kFlares;
}

bool game::DrawSuitHud(X86Context& ctx, const SharpSprite& sprite) {
    constexpr uint32_t kCraft = 0x808, kZoom = 0x860;
    constexpr uint32_t kMarks = 0x5A747F, kWarning = 0x7F4818;  // as the remote helicopter's, and amber
    constexpr float kMostZoom = 1.3f, kLow = 0.35f;
    uint32_t view = R32(kViews);
    const Suit& s = g_suit;
    if (!view || !s.controller) return true;
    // a missile's view and a scope have readouts of their own
    if (R32(s.controller + kCraft) || G<float>(s.controller + kZoom) > kMostZoom) return true;
    Painter p(ctx, sprite.item, view, kMarks);
    if (!p.Ready()) return true;
    p.UseMarks();
    // it comes on piece by piece, and hangs back a little as the head turns
    auto opens = [&](float from) {
        float t = std::clamp((s.worn - from) / 0.5f, 0.0f, 1.0f);
        return t < 1 && std::fmod(s.worn, 0.12f) < 0.05f ? t * 0.4f : t;
    };
    constexpr float kLag = 0.00022f, kMostLag = 0.02f;
    float across = std::clamp(-s.turn * kLag, -kMostLag, kMostLag), down = std::clamp(s.climb * kLag, -kMostLag, kMostLag);
    float health = HealthOf(s.controller), left = -std::min(1.25f, p.HalfWide() - 0.2f), top = -0.8f;
    float line = p.Small() * 1.75f, minutes = s.worn / 60, over = 1 - s.told;
    bool low = health < kLow, dark = low && std::fmod(s.worn, 0.6f) < 0.22f;
    int tenths = int(s.worn * 10);
    auto draw = [&](uint32_t marks, uint32_t warning, float alpha) {
        p.Colour(marks);
        p.FadeAll(alpha * over * opens(0.6f));
        DrawCompass(p, s);
        p.FadeAll(alpha * opens(1.0f));
        if (low) p.Colour(warning);
        p.Draw(kLamp, left - 0.025f, top + p.Small() / 2, low ? (dark ? 0.2f : 1.0f) : 0.8f);
        DrawGauge(p, "SUIT", health, left, top, dark ? 0.4f : 1.0f);
        p.Colour(marks);
        p.FadeAll(alpha * opens(1.3f));
        DrawGauge(p, "O2", std::max(0.98f - minutes * 0.012f, 0.4f), left, top + line, 0.85f);
        DrawGauge(p, "PWR", std::max(1 - minutes * 0.007f, 0.5f), left, top + line * 2, 0.85f);
        p.FadeAll(alpha * over * opens(1.6f));
        constexpr float kLine = -0.735f;  // under the compass, clear of the gun
        p.Text(Format("VEL %04.1f M/S", s.speed), -0.04f, kLine, 1, true, 0.85f);
        p.Text(Format("T+%02d:%02d.%d", tenths / 600, tenths / 10 % 60, tenths % 10), 0.04f, kLine, -1, true, 0.85f);
    };
    // a shadow under them, as the ammo's, to be read before the white station
    constexpr float kShadow = 0.003f;
    float aside = std::max(kShadow, 1 / p.Unit());
    p.Shift(across + aside, down + aside);
    draw(0, 0, 1);
    p.Shift(across, down);
    draw(kMarks, kWarning, 1);
    return true;
}
