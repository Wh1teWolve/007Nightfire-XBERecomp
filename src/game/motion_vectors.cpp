// The scene TAA, FSR, SMAA and bloom take: 0xDD950 sets a view's projection, camera and viewport before each of its passes,
// and the frame's views (0xDAC20) draw the world through the players' views and the cutscene camera before any 2D layer
// (0xD9410) of theirs. The scene ends at the first 2D layer, else once the frame's views are drawn.
#include <algorithm>
#include <cmath>

#include "common/options.h"
#include "d3d/d3d8.h"
#include "game/explosions.h"
#include "game/match_end.h"
#include "game/overview_camera.h"
#include "game/photo_mode.h"
#include "game/scope_light.h"
#include "game/scope_pictures.h"
#include "game/spectate.h"
#include "game/space_suit.h"
#include "game/xray.h"
#include "game/pc_sight.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kViews = 0x1F661C;
constexpr uint32_t kWorldViews = 5;         // the players, then the cutscene camera
constexpr uint32_t kViewDrawsWorld = 0x29;  // byte, as 0xDAC20 tests it
// as 0xDD950 leaves them: 0xE3AA0's projection and scale, 0xE4E80's world to camera
constexpr uint32_t kProjection = 0x2FF0EC;
constexpr uint32_t kProjectionScale = 0x2FF26C;  // the draws' projection is this times it
constexpr uint32_t kCamera = 0x2FF1AC;
constexpr uint32_t kMatrixFloats = 16;

bool g_open = false;

// the view's slot, kWorldViews when it draws no world
uint32_t WorldView(uint32_t view) {
    for (uint32_t i = 0; i < kWorldViews; i++) {
        if (R32(kViews + i * 4) != view) continue;
        return G<uint8_t>(view + kViewDrawsWorld) ? i : kWorldViews;
    }
    return kWorldViews;
}

void SendView(uint32_t id) {
    gpu::SceneView v{};
    for (uint32_t i = 0; i < kMatrixFloats; i++) {
        v.projection[i] = G<float>(kProjection + i * 4);
        v.camera[i] = G<float>(kCamera + i * 4);
    }
    v.clip_scale = G<float>(kProjectionScale);
    v.id = id;
    if (game::Opt().scope_glass) v.lamp = game::ScopeLight(id);
    g_open = true;
    d3d::SceneBegin(v);
}

}  // namespace

namespace game {

void EndScene() {
    if (g_open) d3d::SceneEnd();
    g_open = false;
    d3d::VisionApply();
}

}  // namespace game

// a view's projection, camera and viewport for its passes (view, 1), cdecl
X86_EXTERN_FUNC(__imp__sub_000DD950);
X86_FUNC(sub_000DD950) {
    uint32_t view = R32(ctx.esp + 4);
    game::SeeFrom(view);
    std::array<float, 15> unshaken;
    bool shaken = game::ShakeCamera(view, unshaken);  // the picture only: aim and sound stay put
    __imp__sub_000DD950(ctx, base);
    if (shaken) game::UnshakeCamera(view, unshaken);
    if (gpu::VisionKind kind = game::VisionOf(view); kind && WorldView(view) < kWorldViews) {
        constexpr uint32_t kAhead = 8;  // the camera's third row
        float x = G<float>(kCamera + kAhead * 4), y = G<float>(kCamera + (kAhead + 1) * 4);
        float z = G<float>(kCamera + (kAhead + 2) * 4);
        d3d::VisionView(kind, std::atan2(x, z), std::asin(std::clamp(y, -1.0f, 1.0f)));
    } else if (float grown = game::ZoomSmear(view); !kind && grown != 1) {
        d3d::VisionView(gpu::kZooming, grown, 0);
    }
    if (!game::SendsScene()) return;
    uint32_t id = WorldView(view);
    if (id < kWorldViews) SendView(id);
}

// the frame's views, each through its passes
X86_EXTERN_FUNC(__imp__sub_000DAC20);
X86_FUNC(sub_000DAC20) {
    game::PhotoBeforeViews(ctx);
    game::SpectateBeforeViews(ctx);
    game::OverviewBeforeViews(ctx);
    // the free camera and the one at a match's end get where rooms are not drawn: the HUD last there would stay, and
    // bloom grow on it
    if (game::PhotoActive() || game::OverviewOn() || game::MatchEndCamera()) d3d::ClearPicture();
    __imp__sub_000DAC20(ctx, base);
    game::OverviewAfterViews();
    game::SpectateAfterViews();
    game::PhotoAfterViews();
    game::DrawVisor();
    game::EndScene();
}
