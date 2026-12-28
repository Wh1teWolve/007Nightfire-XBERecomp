// Crouching and water on the converted PC maps.
//
// Crouching: a crouched player's two spheres reach 1.3 m over the floor and the eyes 1.27 m, too high for the PC maps'
// vents, which are 1.22 m and made for the PC's lower crouch. There the spheres are kCrouchedRadius round, not 0.55,
// which leaves 1.14 m, and the eyes go kLower further down with the crouch. (The spheres stay where 0xAB5D0 puts them:
// the collision after it goes from there, and moved onto each other they lose the floor.) Standing up under a low
// ceiling the game refuses by itself.
//
// Water: the converter makes deep water the game's own, a thing that sets its room's water level (0x20F70 gives the room
// the bottom of the thing's bounds). Below it the game neither lets anybody fall nor moves them by their speed up or
// down (0xAB6FB), runs down the air, plays its sound under water and drowns who stays there (0xACF50). Here, before
// 0xAB5D0, one sinks slowly in it, swims up with jump held and treads water with the eyes over it, and the view under it
// turns dim and green (in the missions too, such as under Double Cross's pond, which the game swims in by itself, its
// view there a night sky in a little fog). The computer players, whose routes on the PC went through the water, keep
// their heads over it; the characters another copy plays in a LAN match go where that copy puts them. Drowning is
// gentler than the game's (100 air, 5 of it a second under water, then 2 health each half second, 0xACF50): the air
// lasts kAirSeconds, then each second hurts by kHurts. The air stays at kSpared, over what the game drowns under, and the
// hurt is dealt here, as the game deals its own (on the converted maps only).
#include "game/pc_water.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>

#include "common/guest_call.h"
#include "game/blood_texture.h"
#include "game/hud_marks.h"
#include "game/lan_match.h"
#include "game/pc_maps.h"
#include "game/sharp_hud.h"
#include "game/vent_break.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using namespace game::hud;
using game::Picture;
using kernel::G;
using kernel::R32;

constexpr uint32_t kMatch = 0x260018;
constexpr uint32_t kPlayers = 4, kPlayerObjects = 0x1F6654, kPaused = 0x1F65D0;
constexpr uint32_t kFrameSeconds = 0x17C104;
// the object's
constexpr uint32_t kRoom = 0x20, kY = 0x28, kData = 0xBC, kPosture = 0xD2;
constexpr int16_t kStanding = 0, kJumping = 2, kFalling = 3, kCrouching = 4;
// the controller's
constexpr uint32_t kSpeedY = 0x40;
constexpr uint32_t kRadius = 0x75C;
constexpr float kCrouchedRadius = 0.47f, kClimbRadius = 0.05f;
constexpr uint32_t kEyes = 0x898, kEyesDrop = 0x89C;  // over the middle, and less as one crouches
constexpr uint32_t kHealth = 0x824, kPlayer = 0x8DE;
// the room's
constexpr uint32_t kWaterLevel = 0x80;
constexpr float kNoWater = -400;  // rooms have -500

constexpr float kCrouchDrop = 0.45f;  // the game's
constexpr float kLower = 0.3f;

constexpr uint32_t kAskButton = 0x6C9A0;  // (player, action, 1 held)
constexpr uint32_t kJump = 7;
constexpr float kSinks = 1.2f, kRises = 2.6f;  // metres a second
constexpr float kTakes = 5.0f;                 // how fast the water brings one to those, a second
constexpr float kEyesOut = 0.25f;              // treading water

constexpr uint32_t kAir = 0x850;                   // the data's, 0 to kFullAir
constexpr float kFullAir = 100, kAirLost = 5;       // the game's, a second
constexpr float kAirSeconds = 50;
constexpr float kSpared = 1.2f;                     // the game hurts under 1, after taking a frame's air
constexpr float kHurts = 3;                          // health, each second without air

constexpr uint32_t kShadeSide = 64;
constexpr uint32_t kTint = 0x0A2C36, kDeep = 0x020C12;  // 0x7F is full
constexpr float kTinted = 0.5f;

bool Converted() { return R32(kMatch) && game::PcMapNumber(); }

float WaterOf(uint32_t object) {
    uint32_t room = R32(object + kRoom);
    return room ? G<float>(room + kWaterLevel) : -500.0f;
}

float EyesOf(uint32_t object, uint32_t data) {
    return G<float>(object + kY) + G<float>(data + kEyes) - G<float>(data + kEyesDrop);
}

int LocalPlayer(uint32_t object) {
    for (uint32_t i = 0; i < kPlayers; i++)
        if (R32(kPlayerObjects + i * 4) == object) return int(i);
    return -1;
}

void Swim(X86Context& ctx, uint32_t object, uint32_t data) {
    float level = WaterOf(object);
    int16_t posture = G<int16_t>(object + kPosture);
    bool free = posture == kStanding || posture == kJumping || posture == kFalling || posture == kCrouching;
    if (level < kNoWater || !free || G<float>(object + kY) >= level || G<float>(data + kHealth) <= 0) return;
    if (game::LanPuppet(object)) return;
    bool up = true;
    if (LocalPlayer(object) >= 0) {
        int32_t player = G<int8_t>(data + kPlayer);
        up = (kernel::CallGuest(ctx, kAskButton, {uint32_t(player), kJump, 1}) & 0xFFFF) != 0;
    }
    float wanted = !up ? -kSinks : EyesOf(object, data) < level + kEyesOut ? kRises : 0.0f;
    float& speed = G<float>(data + kSpeedY);
    float dt = G<float>(kFrameSeconds);
    speed += (wanted - speed) * (1 - std::exp(-kTakes * dt));
    G<float>(object + kY) += speed * dt;
}

Picture MakeShade() {
    Picture p;
    p.width = p.height = kShadeSide;
    p.alpha.assign(size_t(kShadeSide) * kShadeSide, 0);
    p.grey = p.alpha;
    for (uint32_t y = 0; y < kShadeSide; y++) {
        for (uint32_t x = 0; x < kShadeSide; x++) {
            float dx = (float(x) + 0.5f) / kShadeSide * 2 - 1, dy = (float(y) + 0.5f) / kShadeSide * 2 - 1;
            float r = std::clamp((std::hypot(dx, dy) - 0.45f) / 0.9f, 0.0f, 1.0f);
            p.alpha[size_t(y) * kShadeSide + x] = uint8_t(std::lround(r * r * (3 - 2 * r) * 220));
        }
    }
    return p;
}
uint32_t g_shade = 0;
float g_level = game::kNoPcWater;
uint32_t g_level_of = 0;  // the map's number

void Breathe(X86Context& ctx, uint32_t object, uint32_t data) {
    constexpr uint32_t kFlags = 0x858, kUnder = 0x10, kHurt = 0xAC0A0, kPlaySound = 0xCB940, kGasp = 0x60B, kLevel = 0x42C80000;
    constexpr uint32_t kNobody = 0xFFFFFFFF, kDrowning = 7;  // who did it and how, for the game's words on it
    static std::array<float, kPlayers> since{};              // seconds without air, up to the next hurt
    float& air = G<float>(data + kAir);
    const float step = G<float>(kFrameSeconds);
    if (air < kFullAir) air = std::min(kFullAir, air + (kAirLost - kFullAir / kAirSeconds) * step);
    const uint8_t player = G<uint8_t>(data + kPlayer);
    if (player >= kPlayers || game::LanPuppet(object)) return;
    if (air >= kSpared || !(R32(data + kFlags) & kUnder)) {
        if (air > 2 * kSpared) since[player] = 1;  // the first as the air runs out
        return;
    }
    air = kSpared;
    since[player] += step;
    if (since[player] < 1) return;
    since[player] -= std::floor(since[player]);
    const X86Context before = ctx;
    kernel::CallGuest(ctx, kPlaySound, {kGasp, kLevel, 0, 0});
    ctx.esi = data, ctx.edi = kNobody, ctx.ebx = kDrowning;
    kernel::CallGuest(ctx, kHurt, {object, std::bit_cast<uint32_t>(kHurts)});
    ctx = before;
}

// Beringia's sea is a picture over its bed: nobody swims in it, and its cold kills
void Freeze(X86Context& ctx, uint32_t object, uint32_t data) {
    constexpr uint32_t kHurt = 0xAC0A0, kNobody = 0xFFFFFFFF, kDrowning = 7, kPlayersAll = 32;
    constexpr float kDeep = 0.4f, kSeconds = 1, kDeadly = 1000;
    static std::array<float, kPlayersAll> in{};
    const uint8_t player = G<uint8_t>(data + kPlayer);
    const float sea = game::PcMapColdSea();
    if (sea <= game::kNoPcWater || player >= kPlayersAll || game::LanPuppet(object)) return;
    if (G<float>(object + kY) > sea - kDeep || G<float>(data + kHealth) <= 0) {
        in[player] = 0;
        return;
    }
    in[player] += G<float>(kFrameSeconds);
    if (in[player] < kSeconds) return;
    in[player] = 0;
    const X86Context before = ctx;
    ctx.esi = data, ctx.edi = kNobody, ctx.ebx = kDrowning;
    kernel::CallGuest(ctx, kHurt, {object, std::bit_cast<uint32_t>(kDeadly)});
    ctx = before;
}

}  // namespace

void game::PcMapMoving(X86Context& ctx, uint32_t object) {
    uint32_t data = object ? R32(object + kData) : 0;
    if (!data || !Converted()) return;
    if (WaterOf(object) > kNoWater) g_level = WaterOf(object), g_level_of = game::PcMapNumber();
    Swim(ctx, object, data);
    Breathe(ctx, object, data);
    Freeze(ctx, object, data);
}

float game::PcMapWaterLevel() {
    return Converted() && g_level_of == game::PcMapNumber() ? g_level : kNoPcWater;
}

void game::PcMapMoved(X86Context& ctx, uint32_t object) {
    uint32_t data = object ? R32(object + kData) : 0;
    if (!data || !Converted()) return;
    const bool crouching = G<int16_t>(object + kPosture) == kCrouching;
    if (crouching) G<float>(data + kRadius) = kCrouchedRadius;
    if (LocalPlayer(object) >= 0 && !game::LanPuppet(object) &&
        game::ClimbIntoVent(ctx, object, uint32_t(LocalPlayer(object)), crouching, G<float>(kFrameSeconds)))
        G<float>(data + kRadius) = kClimbRadius;
}

// the drop the game eases toward is its own times a share
game::PcMapEyes::PcMapEyes(uint32_t object) {
    object_ = object;
    data_ = object && Converted() ? R32(object + kData) : 0;
    if (!data_) return;
    share_ = 1 + kLower / kCrouchDrop;
    G<float>(data_ + kEyesDrop) /= share_;
}

// The game has put the camera at the eyes by its own drop: it goes down with them. Left there, the gun in hand, which is
// placed after this, and the shots were kLower under the view.
game::PcMapEyes::~PcMapEyes() {
    constexpr uint32_t kCameraY = 0x13C;
    constexpr float kNear = 0.02f;  // metres: another camera, such as the dead's, is left alone
    if (!data_) return;
    const float own = G<float>(data_ + kEyesDrop), drop = own * share_;
    G<float>(data_ + kEyesDrop) = drop;
    const uint8_t player = G<uint8_t>(data_ + kPlayer);
    const uint32_t view = player < kPlayers ? R32(kViews + player * 4) : 0;
    if (!view) return;
    float& y = G<float>(view + kCameraY);
    if (std::abs(y - (G<float>(object_ + kY) + G<float>(data_ + kEyes) - own)) < kNear) y -= drop - own;
}

void game::DrawUnderwater(X86Context& ctx, uint32_t player) {
    if (player >= kPlayers || !(Converted() || !R32(kMatch)) || G<uint8_t>(kPaused)) return;
    uint32_t object = R32(kPlayerObjects + player * 4), data = object ? R32(object + kData) : 0;
    uint32_t view = R32(kViews + player * 4);
    if (!data || !view || EyesOf(object, data) >= WaterOf(object)) return;
    uint32_t item = AnyTexture();
    if (!item) return;
    X86Context before = ctx;
    {
        Painter p(ctx, item, view, kTint);
        if (p.Ready()) {
            if (!g_shade) g_shade = game::MakeGreyTexture(MakeShade());
            if (g_shade) p.Use(g_shade), p.Cover(kShadeSide, kDeep);
            p.UseMarks();
            p.Tint(kTint, kTinted);
        }
    }
    EndSharp();
    ctx = before;
}
