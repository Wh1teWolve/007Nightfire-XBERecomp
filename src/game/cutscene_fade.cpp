#include "game/cutscene_fade.h"

#include <algorithm>

#include "common/save_keep.h"
#include "game/fpsfixes/step.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// An in-game cutscene fades to black as it ends. The game starts that fade 20 frames before the end (0xC37CF) but
// makes it 40 frames long, so the picture was only half dark when play came back. What a cutscene changes for the next
// part, figures put in place, scenery swapped, Bond moved, happens in its last few frames and could be seen: at the
// end of Double Cross's first long cutscene a figure is swapped two frames before the end. The fade keeps its start and
// now reaches black with five frames left, and the black stays until the cutscene's camera is gone.
namespace {

using kernel::G;
using kernel::R32;

constexpr float kFadeStarts = 20;  // frames of 60 a second before the end, the game's
constexpr float kFadeLength = 15;
constexpr uint32_t kLetGo = 6;  // frames after the cutscene's last step; its camera is gone by then

// cutscene
constexpr uint32_t kAt = 0x98;  // float
constexpr uint32_t kLength = 0xAA8;  // ushort, frames

// the camera cutscenes are seen through, and its fade (set by 0x243B0, a frame's step of it 0x24FD0)
constexpr uint32_t kCamera = 0x1F662C;
constexpr uint32_t kDark = 0x1F8;  // float, 1 is black; past 1 the fade is done and is taken off
constexpr uint32_t kFadeRate = 0x1FC;  // float, added to it each frame of 60 a second
constexpr uint32_t kForced = 0x204;  // byte: a skipped cutscene's own fade
constexpr uint32_t kFadeState = 0x205;  // byte
constexpr uint8_t kRunning = 1;
constexpr float kGameRate = 1 / 40.0f;  // of the fade that ends a cutscene

struct Fade {
    uint32_t cutscene = 0;  // whose end is fading out
    uint32_t frame = 0;  // the game's frame of its last step
};
Fade g_fade;
save::Keep g_keep{g_fade};

}  // namespace

bool game::CutsceneCameraFades() {
    uint32_t camera = R32(kCamera);
    return camera && G<uint8_t>(camera + kFadeState) == kRunning;
}

void game::FadeCutscene(uint32_t cutscene, bool was_fading) {
    uint32_t camera = R32(kCamera);
    if (!camera) return;
    bool ours = g_fade.cutscene == cutscene;
    if (!CutsceneCameraFades() || G<uint8_t>(camera + kForced)) {  // none, or the player skips the cutscene
        if (ours) g_fade = {};
        return;
    }
    float left = float(kernel::R16(cutscene + kLength)) - G<float>(cutscene + kAt);
    if (!ours) {
        float rate = G<float>(camera + kFadeRate);
        if (was_fading || left >= kFadeStarts || rate < kGameRate * 0.99f || rate > kGameRate * 1.01f) return;
        g_fade.cutscene = cutscene;
    } else if (left >= kFadeStarts) {  // it went back to play on, or is another one at the same address
        g_fade = {};
        G<uint8_t>(camera + kFadeState) = 0;
        return;
    }
    g_fade.frame = R32(kFrameCount);
    G<float>(camera + kDark) = std::clamp((kFadeStarts - left) / kFadeLength, 0.0f, 1.0f);
    G<float>(camera + kFadeRate) = 0;
}

void game::UpdateCutsceneFade() {
    if (!g_fade.cutscene || R32(kFrameCount) - g_fade.frame <= kLetGo) return;
    g_fade = {};
    uint32_t camera = R32(kCamera);
    // another fade has a rate of its own
    if (camera && CutsceneCameraFades() && G<float>(camera + kFadeRate) == 0) G<float>(camera + kFadeRate) = 1;
}
