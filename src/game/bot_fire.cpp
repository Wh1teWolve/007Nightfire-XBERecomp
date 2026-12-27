// How computer players fire in a match, where the game's own way is no match for a person: a sniper rifle in their hands
// shoots true in the moment someone comes round the corner, and the minigun without its barrels up to speed.
// - With a sniper rifle they need to have seen who they fire at for a while, longer the worse they aim, and some of the
//   shots go past, more of them from afar.
// - The minigun's barrels come up to speed first, as in a person's hands, and slow down again once it is not wanted.
#include <algorithm>
#include <cmath>
#include <random>
#include <unordered_map>

#include "common/guest_call.h"
#include "common/save_keep.h"
#include "game/fpsfixes/step.h"
#include "game/pc_guns.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C, kRecordFlags = 0x68, kSniperRifle = 0x400000;
constexpr uint32_t kPlace = 0x24, kHand = 0xB8, kInHand = 0x52;  // of its object

// a computer player's data
constexpr uint32_t kObject = 0x0C;
constexpr uint32_t kAccuracy = 0x98;     // byte: 1 aims best, 8 worst
constexpr uint32_t kTarget = 0x148;
constexpr uint32_t kDistance = 0x168;    // float, metres
constexpr uint32_t kAimOffset = 0x1B4;   // three floats, from the target's place
constexpr uint32_t kUnseenFor = 0x204;   // frames since the target was last in sight

struct Fire {
    uint32_t target = 0;
    float needs = 0;     // seconds in sight before the first shot at this one
    float seen = 0;      // and how many it has been
    float spin = 0;      // of the barrels, seconds
    uint32_t last = 0;   // the frame it last wanted to fire
};
std::unordered_map<uint32_t, Fire> g_fire;  // by its data
save::Keep g_keep{g_fire};
std::mt19937 g_random{std::random_device{}()};

float Random(float from, float to) { return std::uniform_real_distribution<float>(from, to)(g_random); }
float Seconds(uint32_t frames) { return float(frames) / std::max(G<float>(game::kRate), 1.0f); }

int WeaponOf(uint32_t object) {
    const uint32_t hand = object ? R32(object + kHand) : 0;
    return hand ? G<int8_t>(hand + kInHand) : 0;
}
bool IsSniperRifle(int weapon) { return weapon > 0 && (R32(kRecords + uint32_t(weapon) * kRecordSize + kRecordFlags) & kSniperRifle); }

// it may fire as far as the game goes; whether it does yet
bool Ready(X86Context& ctx, uint32_t object, uint32_t data) {
    constexpr float kForgets = 1.0f;       // seconds without wanting to fire: the next is a new sight
    constexpr float kInSight = 0.25f;
    const int weapon = WeaponOf(object);
    const bool rifle = IsSniperRifle(weapon), minigun = weapon > 0 && game::PcGunAt(uint32_t(weapon)) == game::kMinigun;
    if (!rifle && !minigun) return true;
    Fire& f = g_fire[data];
    const uint32_t now = R32(game::kFrameCount), target = R32(data + kTarget);
    const float gone = now >= f.last ? Seconds(now - f.last) : kForgets * 2;
    f.last = now;
    if (minigun) {
        if (gone > kForgets) f.spin = 0;
        if (f.spin == 0) game::PlayOthersGunSound(ctx, game::kMinigun, game::GunSound::kSpinUp, object + kPlace);
        f.spin = std::min(f.spin + (gone > kForgets ? 0.001f : std::max(gone, 0.001f)), game::kSpinUpSeconds);
        return f.spin >= game::kSpinUpSeconds;
    }
    const float accuracy = float(std::clamp<int>(G<uint8_t>(data + kAccuracy), 1, 8));
    if (target != f.target || gone > kForgets) f.target = target, f.seen = 0, f.needs = 0.6f + 0.12f * accuracy + Random(0, 0.5f);
    if (Seconds(R32(data + kUnseenFor)) > kInSight) return false;
    f.seen += std::min(gone, kInSight);
    return f.seen >= f.needs;
}

}  // namespace

// whether a computer player may fire now, cdecl (its thinking: its object, its data); in al
X86_EXTERN_FUNC(__imp__sub_00066920);
X86_FUNC(sub_00066920) {
    const uint32_t thinking = R32(ctx.esp + 4), object = R32(thinking), data = R32(thinking + 4);
    __imp__sub_00066920(ctx, base);
    if (!(ctx.eax & 0xFF) || !R32(kMultiplayer)) return;
    const X86Context after = ctx;
    const bool ready = Ready(ctx, object, data);
    ctx = after;
    if (!ready) ctx.eax &= ~0xFFu;
}

// where on its target it aims, cdecl (its data), chosen anew for each burst: a rifle's shot
X86_EXTERN_FUNC(__imp__sub_000378F0);
X86_FUNC(sub_000378F0) {
    const uint32_t data = R32(ctx.esp + 4);
    __imp__sub_000378F0(ctx, base);
    const uint32_t object = R32(data + kObject), target = R32(data + kTarget);
    if (!R32(kMultiplayer) || !object || !target || !IsSniperRifle(WeaponOf(object))) return;
    const float accuracy = float(std::clamp<int>(G<uint8_t>(data + kAccuracy), 1, 8)), away = std::max(G<float>(data + kDistance), 0.0f);
    const float misses = std::min(0.15f + 0.06f * accuracy + std::min(away, 60.0f) / 150, 0.85f);
    if (Random(0, 1) >= misses) return;
    float across[2] = {G<float>(target + kPlace + 8) - G<float>(object + kPlace + 8), G<float>(object + kPlace) - G<float>(target + kPlace)};
    const float length = std::hypot(across[0], across[1]);
    if (length < 0.1f) return;
    const float by = Random(0.6f, 1.3f) * (Random(0, 1) < 0.5f ? -1.0f : 1.0f) / length;
    G<float>(data + kAimOffset) += across[0] * by;
    G<float>(data + kAimOffset + 8) += across[1] * by;
}
