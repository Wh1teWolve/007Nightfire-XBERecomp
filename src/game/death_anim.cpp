// Characters fall the moment they die. A character's actions change through its update (0x35CB0, from 0x31530): an
// action asked for waits in +0x454 until the last change's blend is over, that is until the layer fading out (+0x434)
// is gone, and the new action then blends in over 8 frames (0x33F20 gives the old layer that fade). At a death the
// killing shot's hit has just changed the action, so the fall waits a blend, then blends in slowly.
//
// For a dead character, the layer still fading out is let go before the update (it fades on by itself and, freed,
// no longer clears the slot, its +0x60), so the fall starts on that frame, and the layer the fall replaces fades out
// in kDeathBlend frames instead of 8.
#include <cstdint>

#include "game/match_poses.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kHealth = 0x90;        // float, in the character's data
constexpr uint32_t kFadingLayer = 0x434;  // the layer fading out, or 0
constexpr uint32_t kAsked = 0x454;        // the action waiting to start (word), or 0
constexpr uint32_t kAction = 0x466;       // the action playing (word)
constexpr uint32_t kLayerOwner = 0x60;    // the slot the layer clears when it is freed
constexpr uint32_t kLayerFade = 0xA4;     // frames of fade left
constexpr uint32_t kLayerFadeLength = 0xA8;
constexpr float kDeathBlend = 2.0f;

bool Dead(uint32_t data) { return data && G<float>(data + kHealth) <= 0.0f; }

// the rest of a layer's fade over at most kDeathBlend frames, from the weight it has now
void Quicken(uint32_t layer) {
    float& left = G<float>(layer + kLayerFade);
    float& length = G<float>(layer + kLayerFadeLength);
    if (length <= kDeathBlend) return;
    float weight = left > 0.0f ? left / length : 0.0f;
    length = kDeathBlend;
    left = weight * kDeathBlend;
}

}  // namespace

// the character's actions, cdecl (actor), the actor's +4 is the character's data
X86_EXTERN_FUNC(__imp__sub_00035CB0);
X86_FUNC(sub_00035CB0) {
    uint32_t actor = R32(ctx.esp + 4);
    uint32_t data = actor ? R32(actor + 4) : 0;
    if (!Dead(data)) {
        game::MatchSteps steps(actor);
        __imp__sub_00035CB0(ctx, base);
        steps.After(ctx);
        return;
    }
    uint16_t asked = G<uint16_t>(data + kAsked);
    uint32_t fading = R32(data + kFadingLayer);
    if (asked && asked != G<uint16_t>(data + kAction) && fading) {
        G<uint32_t>(fading + kLayerOwner) = 0;
        G<uint32_t>(data + kFadingLayer) = 0;
        Quicken(fading);
        fading = 0;
    }
    __imp__sub_00035CB0(ctx, base);
    uint32_t replaced = R32(data + kFadingLayer);
    if (replaced && replaced != fading) {
        // the action just changed: its old layer fades out quicker
        Quicken(replaced);
    }
}
