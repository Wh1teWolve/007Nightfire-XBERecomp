// The weapon in hand trails a few millimetres behind the view as it turns, and comes back as that stops. The console's
// stand as if fixed to the glass; Options::weapon_sway off leaves them so. The place alone moves: the laser sights and
// the aim go by the weapon's direction.
#include "game/weapon_sway.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "common/options.h"
#include "game/bones.h"
#include "game/pc_guns.h"
#include "kernel/memory.h"

using kernel::G;
using kernel::R32;

namespace {

constexpr uint32_t kObjects = 0x1F6654, kViews = 0x1F661C;
constexpr uint32_t kController = 0xBC, kHand = 0x778, kOwnView = 0x8DE;
constexpr uint32_t kViewWorld = 0x108;  // the camera, as an object's matrix
constexpr uint32_t kPlace = 0x24;       // of the figure, from the eyes: left, up and ahead
constexpr float kTrails = 0.0016f, kMost = 0.0055f, kFollows = 10;  // metres for a radian a second, metres, a second
constexpr float kLeast = 0.001f, kLongest = 0.1f, kJump = 0.6f;     // seconds, and a turn no player makes in a frame

struct Sway {
    uint32_t player = 0;
    bones::V ahead{};
    float off[2] = {};  // left and up
    std::chrono::steady_clock::time_point last;
};
Sway g_sways[4];

}  // namespace

void game::SwayWeapon(uint32_t player) {
    const uint32_t controller = player ? R32(player + kController) : 0, hand = controller ? R32(controller + kHand) : 0;
    const int index = controller ? G<int8_t>(controller + kOwnView) : -1;
    if (!hand || index < 0 || index >= 4 || R32(kObjects + uint32_t(index) * 4) != player) return;
    Sway& s = g_sways[index];
    const uint32_t view = R32(kViews + uint32_t(index) * 4);
    if (!Opt().weapon_sway || !view) return void(s.player = 0);
    const auto now = std::chrono::steady_clock::now();
    const float step = std::min(std::chrono::duration<float>(now - s.last).count(), kLongest);
    const bones::M eyes = bones::Load(view + kViewWorld);
    if (s.player != player) s = {player, eyes.r[2]};
    if (step >= kLeast) {
        const bones::V turned = eyes.r[2] - s.ahead;
        for (int i = 0; i < 2; i++) {
            const float to = bones::Length(turned) > kJump ? 0 : std::clamp(-bones::Dot(turned, eyes.r[i]) / step * kTrails, -kMost, kMost);
            s.off[i] += (to - s.off[i]) * (1 - std::exp(-kFollows * step));
        }
        s.ahead = eyes.r[2];
        s.last = now;
    }
    const float more = game::SwayMore(uint32_t(index));
    for (uint32_t i = 0; i < 2; i++) G<float>(hand + kPlace + i * 4) += s.off[i] * more;
}

bool game::WeaponSwayOf(uint32_t view, float off[2]) {
    if (view >= 4 || !Opt().weapon_sway || !g_sways[view].player) return false;
    off[0] = g_sways[view].off[0], off[1] = g_sways[view].off[1];
    return true;
}
