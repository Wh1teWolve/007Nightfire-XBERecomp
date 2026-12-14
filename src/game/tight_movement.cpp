// Tighter Movement, from 007 Nightfire Remastered (third_party/nightfire_remastered/LICENSE): jumps as high as the
// game's with a quicker rise and fall, and grenades that fly faster and go off sooner. Off, nothing changes.
#include <array>
#include <cmath>
#include <cstdint>

#include "game/tight_movement.h"

#include "common/options.h"
#include "game/crouch_height.h"
#include "game/feats.h"
#include "game/lan_match.h"
#include "game/match_stats.h"
#include "game/pc_guns.h"
#include "game/scope_recoil.h"
#include "common/save_keep.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr float kGravityScale = 1.6f;
constexpr uint32_t kGravity = 0x1F664C;  // the y of the vector at 0x1F6648, which players and thrown weapons fall by

constexpr uint32_t kObjectData = 0xBC;
constexpr uint32_t kPosture = 0xD2;  // s16
constexpr int16_t kStanding = 0;
constexpr int16_t kCrouching = 4;
// the controller
constexpr uint32_t kRise = 0x40;      // upwards speed
constexpr uint32_t kAirborne = 0x8DC;  // byte, 1 once a jump starts

// a round's data
constexpr uint32_t kSpeed = 0xD0;
constexpr uint32_t kFuse = 0xD4;  // frames left
constexpr float kThrowScale = 1.5f;
constexpr float kFuseScale = 0.7f;
// weapon records start with their number: the grenades, the remote mine after them stays as it is
constexpr uint16_t kFirstGrenade = 52;
constexpr uint16_t kLastGrenade = 55;

std::array<uint32_t, 16> g_grenades{};  // in flight, the oldest replaced
size_t g_next = 0;
std::optional<bool> g_given;

bool Tight() { return g_given.value_or(game::Opt().tight_movement); }
save::Keep g_keep{g_grenades, g_next};

// not in water, on a ladder or a cable
bool OnFoot(uint32_t object) {
    if (!object) return false;
    int16_t posture = G<int16_t>(object + kPosture);
    return posture == kStanding || posture == kCrouching;
}

bool Grenade(uint32_t object) {
    for (uint32_t g : g_grenades)
        if (g && g == object) return true;
    return false;
}

// gravity scaled while it is in scope
class Heavier {
public:
    explicit Heavier(bool on) : was_(G<float>(kGravity)), on_(on) {
        if (on_) G<float>(kGravity) = was_ * kGravityScale;
    }
    ~Heavier() {
        if (on_) G<float>(kGravity) = was_;
    }

private:
    float was_;
    bool on_;
};

}  // namespace

void game::SetTightMovement(std::optional<bool> on) { g_given = on; }

// a jump starts (eax the controller, ecx the object): the speed that keeps its height under the scaled gravity
X86_EXTERN_FUNC(__imp__sub_000A9990);
X86_FUNC(sub_000A9990) {
    uint32_t controller = ctx.eax;
    bool tight = Tight() && OnFoot(ctx.ecx);
    bool grounded = tight && G<uint8_t>(controller + kAirborne) == 0;
    __imp__sub_000A9990(ctx, base);
    if (grounded && G<uint8_t>(controller + kAirborne) == 1) G<float>(controller + kRise) *= std::sqrt(kGravityScale);
}

// a player's movement and fall, cdecl (object)
X86_EXTERN_FUNC(__imp__sub_000AB5D0);
X86_FUNC(sub_000AB5D0) {
    Heavier heavier(Tight() && OnFoot(R32(ctx.esp + 4)));
    game::SmoothHeight smooth(R32(ctx.esp + 4), true);
    __imp__sub_000AB5D0(ctx, base);
}

// a round is made, cdecl (?, owner, shooter, weapon record, origin, direction, sound): its object
X86_EXTERN_FUNC(__imp__sub_000211F0);
X86_FUNC(sub_000211F0) {
    uint32_t record = R32(ctx.esp + 0x10);
    game::LanRound shot{R32(ctx.esp + 8), record, R32(ctx.esp + 0x14), R32(ctx.esp + 0x18), R32(ctx.esp + 0x1C)};
    if (!game::LanMayShoot(shot.shooter)) return kernel::Return(ctx, 0, 0);
    __imp__sub_000211F0(ctx, base);
    game::LanShot(shot);
    game::ScopeShot(shot.shooter, record);
    game::PcGunShot(shot.shooter);
    uint32_t object = ctx.eax;
    if (!object) return;
    game::SawRoundMade(object);
    game::StatsRound(object, shot.shooter, record);
    // the object may be a spent grenade's, made again
    for (uint32_t& g : g_grenades)
        if (g == object) g = 0;
    uint16_t weapon = record ? G<uint16_t>(record) : 0;
    bool grenade = weapon >= kFirstGrenade && weapon <= kLastGrenade;
    uint32_t data = R32(object + kObjectData);
    if (!grenade || !data || !Tight()) return;
    G<float>(data + kSpeed) *= kThrowScale;
    G<float>(data + kFuse) *= kFuseScale;
    g_grenades[g_next] = object;
    g_next = (g_next + 1) % g_grenades.size();
}

// a round's update, cdecl (object)
X86_EXTERN_FUNC(__imp__sub_00023670);
X86_FUNC(sub_00023670) {
    Heavier heavier(Grenade(R32(ctx.esp + 4)));
    __imp__sub_00023670(ctx, base);
}
