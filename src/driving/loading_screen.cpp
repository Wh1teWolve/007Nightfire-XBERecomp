#include "driving/loading_screen.h"

#include "common/aspect.h"
#include "xdk/hle.h"

// The loading screen (0xE28A0, a timer callback while a mission loads) draws its picture's pieces and its dots as
// sprites on the 640x480 frame (0x75F60), which a widescreen output stretches. They keep their 4:3 shape in the
// middle of the frame instead. The game has the pictures a second time, squeezed for a widescreen television, and
// takes those (0x599F0) when the output is wide: in the 4:3 middle the plain ones have the right shape.
namespace {

using kernel::G;

constexpr float kFrameMiddle = 320.0f;
// the sprite's arguments, cdecl (x, y, width, height, ...)
constexpr uint32_t kSpriteX = 4;
constexpr uint32_t kSpriteWidth = 0xC;

constexpr uint32_t kDisplay = 0x1EBFF4;  // pointer
constexpr uint32_t kWide = 0x4C;         // byte

bool g_loading = false;

}  // namespace

bool driving::LoadingScreen() { return g_loading; }

// the loading screen's frame
X86_EXTERN_FUNC(__imp__sub_000E28A0);
X86_FUNC(sub_000E28A0) {
    g_loading = true;
    __imp__sub_000E28A0(ctx, base);
    g_loading = false;
}

// a sprite
X86_EXTERN_FUNC(__imp__sub_00075F60);
X86_FUNC(sub_00075F60) {
    if (g_loading && game::Wide()) {
        float share = game::NarrowShare();
        float& x = G<float>(ctx.esp + kSpriteX);
        x = kFrameMiddle + (x - kFrameMiddle) * share;
        G<float>(ctx.esp + kSpriteWidth) *= share;
    }
    __imp__sub_00075F60(ctx, base);
}

// picks the mission's picture
X86_EXTERN_FUNC(__imp__sub_000599F0);
X86_FUNC(sub_000599F0) {
    uint32_t display = kernel::R32(kDisplay);
    if (!display) return __imp__sub_000599F0(ctx, base);
    uint8_t wide = G<uint8_t>(display + kWide);
    G<uint8_t>(display + kWide) = 0;
    __imp__sub_000599F0(ctx, base);
    G<uint8_t>(display + kWide) = wide;
}
