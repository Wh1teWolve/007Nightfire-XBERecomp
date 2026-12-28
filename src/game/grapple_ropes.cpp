#include "game/grapple_ropes.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

#include "game/bones.h"
#include "game/fpsfixes/step.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using namespace bones;
using kernel::W32;

constexpr uint32_t kMultiplayer = 0x260018, kPlayers = 0x1F6654, kViews = 0x1F661C;
constexpr uint32_t kFirstObject = 0x1DF34C, kNextObject = 0x14;
// an object
constexpr uint32_t kParent = 0x1C, kMatrix = 0x70, kMatrixAt = 0xA0, kObjectModel = 0xB4, kScale = 0xC4, kFlags = 0xCC, kSeenIn = 0xD4;
constexpr uint32_t kCentre = 0x60, kRadius = 0x6C;  // what it takes up
constexpr uint32_t kHidden = 0x10, kInAnyRoom = 0x8000;
constexpr uint32_t kHookPlace = 0xF4, kPulled = 0x10C, kFlies = 0x110;  // in a player's data: three floats, u16, u8
constexpr uint32_t kOwnRope = 0x108;                                    // and the object the game shows them
constexpr uint32_t kInHand = 0x52;

struct Rope {
    uint32_t object = 0, model = 0, frame = 0;
    V hook;
    bool out = false;
};
std::unordered_map<uint32_t, Rope> g_ropes;  // by shooter

// still ours: the game frees all of a level's with it
bool Lives(const Rope& r) {
    for (uint32_t o = r.object ? R32(kFirstObject) : 0; o; o = R32(o + kNextObject))
        if (o == r.object) return R32(o + kObjectModel) == r.model && !R32(o + kParent);
    return false;
}

// as the game makes a player's own (0xAA130), but nobody's
void Make(X86Context& ctx, Rope& r) {
    constexpr uint32_t kModelOf = 0x6B610, kMake = 0x2E320, kRopeModel = 0x2000138, kOne = 0x3F800000;
    const X86Context keep = ctx;
    r.model = kernel::CallGuest(ctx, kModelOf, {kRopeModel});
    r.object = r.model ? kernel::CallGuest(ctx, kMake, {0, 0, 0, 0, r.model, 0, 0, 5, kOne, 0x30, 0xFF, 0xFF, 0xFF}) : 0;
    ctx = keep;
}

// where the cable leaves: the gun has no muzzle of its own for the others, so just before the fist that holds it
V Muzzle(uint32_t shooter) {
    constexpr uint32_t kInstance = 0x58, kFist = 35;  // of the 73 bones, the right one
    constexpr float kArm = 1.4f, kGun = 0.12f, kHigh = 0.3f, kBefore = 0.45f;
    const V at = G<V>(shooter + kPosition);
    const float yaw = G<float>(shooter + kYaw);
    const V ahead{std::sin(yaw), 0, std::cos(yaw)};
    const uint32_t holder = R32(shooter + kHolder), world = holder ? R32(holder + kInstance + kWorld) : 0;
    uint32_t parents = 0;
    if (world && Human(holder + kInstance, parents)) {
        const V fist = Load(world + kFist * kMatrixSize).t;
        if (Finite(fist) && Length(fist - at) < kArm) return fist + ahead * kGun;
    }
    return at + kUp * kHigh + ahead * kBefore;
}

// its model is a metre long, from its place back to the gun
void Stretch(const Rope& r, V muzzle) {
    const V along = r.hook - muzzle;
    const float length = Length(along);
    if (length < 0.05f || !Finite(along)) return;
    const V ahead = along * (1 / length), beside = std::abs(ahead.y) > 0.99f ? V{1, 0, 0} : kUp;
    const V x = Unit(Cross(beside, ahead)), y = Cross(ahead, x);
    const V rows[3] = {x, y, along};
    for (uint32_t i = 0; i < 3; i++) std::memcpy(&G<float>(r.object + kMatrix + i * 0x10), &rows[i], sizeof(V));
    G<V>(r.object + kMatrixAt) = G<V>(r.object + kPosition) = r.hook;
    G<V>(r.object + kCentre) = (r.hook + muzzle) * 0.5f;
    G<float>(r.object + kRadius) = length / 2 + 0.2f;
}

}  // namespace

bool game::HookOut(uint32_t player, float at[3]) {
    const uint32_t data = player && G<uint8_t>(player + kObjectType) == kPlayer ? R32(player + kObjectData) : 0;
    const uint32_t holder = data ? R32(player + kHolder) : 0;
    if (!holder || G<float>(data + kPlayerHealth) <= 0) return false;
    const uint8_t held = G<uint8_t>(holder + kInHand);
    if ((held != 0x50 && held != 0x51) || (!G<uint8_t>(data + kFlies) && G<uint16_t>(data + kPulled) != 1)) return false;
    const V hook = G<V>(data + kHookPlace);
    if (!Finite(hook)) return false;
    std::memcpy(at, &hook, sizeof hook);
    return true;
}

void game::ShareRope(X86Context& ctx, uint32_t shooter, const float* hook) {
    if (!shooter || !R32(kMultiplayer)) return g_ropes.clear();
    auto found = g_ropes.find(shooter);
    if (!hook && (found == g_ropes.end() || !found->second.out)) return;
    Rope& r = g_ropes[shooter];
    const bool lives = Lives(r);
    r.out = hook != nullptr;
    if (!hook) {
        if (lives) W32(r.object + kFlags, R32(r.object + kFlags) | kHidden);
        return;
    }
    if (!lives) Make(ctx, r);
    if (!r.object) return;
    r.frame = R32(game::kFrameCount);
    std::memcpy(&r.hook, hook, sizeof r.hook);
    G<float>(r.object + kScale) = 1;  // the matrix has its length
    W32(r.object + kFlags, (R32(r.object + kFlags) & ~kHidden) | kInAnyRoom);
    G<uint16_t>(r.object + kSeenIn) = G<uint16_t>(shooter + kSeenIn);
    Stretch(r, Muzzle(shooter));
}

bool game::HidesSharedRope(uint32_t object, uint32_t view) {
    if (!object || !R32(kMultiplayer)) return false;
    // a player's own, from the gun before their eyes, is in the others' views of a split screen too
    for (uint32_t i = 0; i < 4; i++) {
        const uint32_t player = R32(kPlayers + i * 4), data = player ? R32(player + kObjectData) : 0;
        if (!data || R32(data + kOwnRope) != object) continue;
        for (uint32_t other = 0; other < 4; other++)
            if (other != i && R32(kPlayers + other * 4) && view == R32(kViews + other * 4)) return true;
        return false;
    }
    if (g_ropes.empty()) return false;
    const auto found = std::ranges::find_if(g_ropes, [&](const auto& e) { return e.second.object == object && e.second.out; });
    if (found == g_ropes.end()) return false;
    const auto& [shooter, r] = *found;
    if (R32(object + kObjectModel) != r.model || R32(object + kParent)) return false;
    if (R32(game::kFrameCount) - r.frame > 8) return true;  // its shooter is gone
    for (uint32_t i = 0; i < 4; i++)
        if (view == R32(kViews + i * 4) && R32(kPlayers + i * 4) == shooter) return true;
    Stretch(r, Muzzle(shooter));
    return false;
}
