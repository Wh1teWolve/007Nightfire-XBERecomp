#include <cstdio>

#include "common/options.h"
#include "game/frame_draw.h"
#include "game/spatial_sound.h"
#include "game/unlock_notice.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// The frame rate, top left, in the menus' font, and an achievement's notice: drawn just before the game presents the
// frame.
namespace {

using kernel::G;

constexpr uint32_t kFrameOpen = 0x2C5754;  // byte: a frame 0xE43A0 presents
// byte: a level is loading, 0xBFA60 to 0xDFF90; each file read (0xDC990) presents spinner frames (0xDC8A0), and
// the counter's text there read through a null pointer
constexpr uint32_t kLoading = 0x2ADF50;

constexpr float kMargin = 8;  // as the other recomps, on the frame 480 high
constexpr float kFpsSize = 12;  // SCDA's counter: 12 high, its baseline 8 + 12 down
constexpr uint32_t kWhite = 0xFFFFFFFF;
constexpr uint32_t kBlack = 0x000000FF;

void DrawFps(X86Context& ctx) {
    char line[32];
    std::snprintf(line, sizeof(line), "FPS: %.1f", double(game::g_fps.load()));
    game::frame::Text(ctx, line, kMargin, kMargin + kFpsSize, kFpsSize, kWhite, kBlack);
}

}  // namespace

// the game's end of a frame
X86_EXTERN_FUNC(__imp__sub_000E43A0);
X86_FUNC(sub_000E43A0) {
    // also called with no frame open, by the loading loop: these wait for the frame that presents
    if (G<uint8_t>(kFrameOpen) && !G<uint8_t>(kLoading)) {
        game::SpatialSoundFrame(ctx);
        bool counter = game::Opt().fps_counter, notice = game::UnlockNoticeUp();
        if (counter || notice) {
            game::frame::Begin(ctx);
            if (counter) DrawFps(ctx);
            if (notice) game::DrawUnlockNotice(ctx);
            game::frame::End(ctx);
        }
    }
    __imp__sub_000E43A0(ctx, base);
}
