#include "common/save_keep.h"
#include "game/laser_sight.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "game/fpsfixes/step.h"
#include "game/scope_pictures.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// A gun's laser sight (0xB8940) is cast from the eyes to the point 100 units along its barrel, while the shots go from
// the eyes to the crosshair (0xB85A0). The held guns do not point quite there, each off by its own angle, so the dot
// lay beside the crosshair (the P99's 1.6 degrees below it, more with a wider field of view). While the gun
// is ready or firing its laser goes to the crosshair; while it is reloaded, changed or raised the laser follows the
// barrel as before, and it moves from one to the other.
namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kPlayers = 4;
constexpr uint32_t kPlayerController = 0xBC;
constexpr uint32_t kEyePosition = 0xA89A0;  // cdecl (out, player, 0)
constexpr uint32_t kAimPoint = 0xB85A0;     // cdecl (player, out), 256 units from the eyes
// controller
constexpr uint32_t kControllerModel = 0x778;  // the first person model
constexpr uint32_t kControllerDot = 0x7FC;     // the object that shows where the laser ends
constexpr uint32_t kControllerPlayer = 0x8DE;  // byte
// object
constexpr uint32_t kObjectPosition = 0x24;
constexpr uint32_t kObjectMatrix = 0x70;
constexpr uint32_t kObjectViews = 0xD4;  // ushort, 0 while hidden
// the model's state, a word
constexpr uint32_t kModelState = 0xD0;
constexpr uint16_t kReady = 0;
constexpr uint16_t kFiring = 9;
// a matrix: the axis along the barrel and the position
constexpr uint32_t kForward = 0x20;
constexpr uint32_t kPosition = 0x30;
constexpr float kReach = 100;  // of the laser along the barrel, as 0xB8940 asks for it

constexpr float kTurnSeconds = 0.15f;
constexpr float kPointed = 0.985f;  // a ready gun's barrel is within 10 degrees of the aim, cosine

struct Vec {
    float x, y, z;
};
Vec Read(uint32_t at) { return {G<float>(at), G<float>(at + 4), G<float>(at + 8)}; }
Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec operator*(Vec a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float Length(Vec a) { return std::sqrt(Dot(a, a)); }

struct Sight {
    float aimed = 0;  // 0 along the barrel, 1 at the crosshair
    uint32_t frame = 0;
};
std::array<Sight, kPlayers> g_sights;
save::Keep g_keep{g_sights};

struct Drawing {
    bool on = false;
    bool cast = false;  // the gun in hand has a laser and it is on
    uint32_t controller;
    Vec eye, aim;  // the aim as far off as the barrel's end
    Vec end;       // where the laser is cast to
};
Drawing g_drawing;

// how far the laser is turned from the barrel to the crosshair, for a barrel that ends at this point
float Aimed(uint32_t controller, Vec barrel) {
    Sight& sight = g_sights[uint32_t(G<int8_t>(controller + kControllerPlayer)) % kPlayers];
    uint16_t state = kernel::R16(R32(controller + kControllerModel) + kModelState);
    Vec along = barrel - g_drawing.eye, aim = g_drawing.aim - g_drawing.eye;
    bool pointed = Dot(along, aim) > kPointed * Length(along) * Length(aim);
    bool aims = state == kFiring || (state == kReady && pointed);
    uint32_t frame = R32(game::kFrameCount);
    if (frame != sight.frame) {
        float step = frame == sight.frame + 1 ? G<float>(game::kFrameTime) / kTurnSeconds : 1;
        sight.aimed = std::clamp(sight.aimed + (aims ? step : -step), 0.0f, 1.0f);
        sight.frame = frame;
    }
    return sight.aimed * sight.aimed * (3 - 2 * sight.aimed);
}

// The dot is lifted off the surface it lies on, straight out of it, which close to a slanted wall put it beside the
// laser's end. It stays as far off the surface but goes back along the line from the eyes.
void PlaceDot(uint32_t dot) {
    constexpr float kEdgeOn = 0.05f;  // a surface seen at less, as a cosine, keeps the game's place
    if (!dot || !kernel::R16(dot + kObjectViews)) return;
    Vec along = g_drawing.end - g_drawing.eye;
    along = along * (1 / Length(along));
    Vec out = Read(dot + kObjectMatrix + kForward);
    float facing = Dot(along, out);
    if (std::fabs(facing) < kEdgeOn) return;
    Vec at = g_drawing.eye + along * (Dot(Read(dot + kObjectPosition) - g_drawing.eye, out) / facing);
    G<float>(dot + kObjectPosition) = at.x;
    G<float>(dot + kObjectPosition + 4) = at.y;
    G<float>(dot + kObjectPosition + 8) = at.z;
}

}  // namespace

void game::AimLaserSight(uint32_t matrix) {
    if (!g_drawing.on || !matrix) return;
    g_drawing.cast = true;
    Vec at = Read(matrix + kPosition);
    Vec barrel = at + Read(matrix + kForward) * kReach;
    g_drawing.end = barrel + (g_drawing.aim - barrel) * Aimed(g_drawing.controller, barrel);
    Vec forward = (g_drawing.end - at) * (1 / kReach);
    G<float>(matrix + kForward) = forward.x;
    G<float>(matrix + kForward + 4) = forward.y;
    G<float>(matrix + kForward + 8) = forward.z;
}

// a player's laser sight each frame, cdecl (player)
X86_EXTERN_FUNC(__imp__sub_000B8940);
X86_FUNC(sub_000B8940) {
    uint32_t player = R32(ctx.esp + 4);
    if (game::LooksThroughScope(player)) return kernel::Return(ctx, ctx.eax, 0);  // the gun is hidden, its beam too
    uint32_t controller = R32(player + kPlayerController);
    if (R32(controller + kControllerModel)) {
        static const uint32_t eye = mem::AllocSystem(sizeof(Vec));
        static const uint32_t aim = mem::AllocSystem(sizeof(Vec));
        kernel::CallGuest(ctx, kEyePosition, {eye, player, 0});
        kernel::CallGuest(ctx, kAimPoint, {player, aim});
        Vec to = Read(aim) - Read(eye);
        g_drawing = {true, false, controller, Read(eye), Read(eye) + to * (kReach / Length(to)), {}};
    }
    __imp__sub_000B8940(ctx, base);
    if (g_drawing.cast) PlaceDot(R32(controller + kControllerDot));
    g_drawing.on = false;
}
