// The driving missions' crosshair is a cross of 16 texels stretched over the screen, at a place cut to a whole pixel of
// the console's frame. It is drawn here as the one on foot is, from the same options, where the game aims it. Zoomed in,
// the game shows instead a picture of 29 texels (crossZoom): free aim's sight on foot, a faint ring of radius 13 round a
// small cross, long arms through it. That one is drawn as on foot too, its ring and long arms at the game's own size.
#include "driving/crosshair.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <tuple>

#include "common/aspect.h"
#include "common/crosshair.h"
#include "common/guest_call.h"
#include "common/options.h"
#include "driving/picture.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using driving::Picture;
using game::Bits;
using kernel::G;
using kernel::R32;

constexpr uint32_t kHud = 0x23F44C;  // pointer
constexpr uint32_t kCross = 0x280;   // its image "crossNorm"
constexpr uint32_t kZoomCross = 0x284;  // and zoomed in, "crossZoom"
constexpr float kZoomTexels = 29;       // crossZoom's side: one texel of it is one of the cross on foot
constexpr uint32_t kAim = 0x380;     // where it is aimed, x and y
constexpr uint32_t kFrameScale = 0x45C;  // what the HUD's frame is drawn at, x and y, then how far it is moved
constexpr uint32_t kFrameMoved = 0x464;
constexpr uint32_t kImageWidth = 0x40;
constexpr uint32_t kRendererColour = 0x50;
constexpr float kFrameMiddle = 320;
constexpr float kWideFrame = 4.0f / 3;  // how much wider the frame's pixels are shown on a wide screen

struct CrossPictures {
    int side = 0;  // the cross's; the stroke's is two more
    Picture cross, stroke;
};

// one texel to a pixel, from the picture's first
template <class At>
Picture MakeExact(int side, At at) {
    float w = float(std::max(std::bit_ceil(uint32_t(side)), 8u));
    return driving::MakePicture(w, w, [&](float u, float v) {
        int x = int(u * w), y = int(v * w);
        return x < side && y < side ? at(x, y) : 0.0f;
    });
}

// for this many pixels to a texel of the one on foot; with free aim's ring and long arms, ring_scale for theirs
const CrossPictures& Pictures(float scale, bool ring = false, float ring_scale = 0) {
    static std::map<std::tuple<int, int, uint32_t, uint32_t>, CrossPictures> made;
    const game::Options& options = game::Opt();
    uint32_t type = options.crosshair_type, width = options.crosshair_width;
    int ring_key = ring ? 1 + int(std::lround(ring_scale * 100)) : 0;
    auto [it, fresh] = made.try_emplace({int(std::lround(scale * 100)), ring_key, type, width});
    CrossPictures& p = it->second;
    game::CrossShape shape = game::ShapeCross(scale, ring, type, width, ring_scale);
    if (fresh) p.side = shape.side;
    auto at = [shape](int x, int y) {
        return x < 0 || y < 0 || x >= shape.side || y >= shape.side ? 0.0f : game::CrossAlpha(shape, x, y);
    };
    if (!p.cross.reference) p.cross = MakeExact(p.side, at);
    if (options.crosshair_stroke && !p.stroke.reference) {
        bool square = shape.Square();
        p.stroke = MakeExact(p.side + 2, [&](int x, int y) { return game::StrokeAlpha(at, x - 1, y - 1, square); });
    }
    return p;
}

}  // namespace

bool driving::DrawCrosshair(X86Context& ctx, uint32_t renderer, uint32_t image) {
    constexpr uint32_t kFlush = 0xD6DA0;  // thiscall on the renderer: what is queued, then the state for more
    constexpr uint32_t kQuad = 0x75F60;   // cdecl (x, y, w, h, colour, the texture's corners, its reference)
    uint32_t hud = R32(kHud);
    bool zoomed = hud && image && R32(hud + kZoomCross) == image;
    if (!hud || !image || (R32(hud + kCross) != image && !zoomed)) return false;
    uint32_t sheet = R32(renderer + kRendererSheets);
    if (!sheet || !R32(sheet + kReferenceTo)) return false;
    // pixels of the screen to one of the HUD's, and from the screen's middle and top to the HUD's corner
    float screen = ScreenScale(), across = screen * (game::Wide() ? kWideFrame : 1.0f);
    float px = across * G<float>(hud + kFrameScale), py = screen * G<float>(hud + kFrameScale + 4);
    float from_x = (G<float>(hud + kFrameMoved) - kFrameMiddle) * across, from_y = G<float>(hud + kFrameMoved + 4) * screen;
    if (!(px > 0) || !(py > 0)) return false;
    float scale = G<float>(image + kImageWidth) / 2 * py / game::kCrossArmEnd * game::CrosshairSize();
    float ring_scale = 0;
    if (zoomed) {  // the middle cross is the player's, at the crosshair's size; the ring and long arms are the game's
        ring_scale = G<float>(image + kImageWidth) / kZoomTexels * py;
        scale = ring_scale * game::CrosshairSize();
    }
    const CrossPictures& made = Pictures(scale, zoomed, ring_scale);
    if (!made.cross.reference) return false;

    // aimed at the screen's middle, an odd side lies between two pixels, and the aim wavers by a rounding error
    constexpr float kWaver = 1.0f / 16;
    float half = float(made.side) / 2 - kWaver;
    float left = std::round(G<float>(hud + kAim) * px + from_x - half);
    float top = std::round(G<float>(hud + kAim + 4) * py + from_y - half);
    static const uint32_t corners = mem::AllocSystem(32);
    auto draw = [&](const Picture& picture, float x, float y, int side, uint32_t colour) {
        ReferLike(picture, sheet);
        const float texture[] = {0, 0, 1, 0, float(side) / float(picture.w), float(side) / float(picture.h), 1, 0};
        std::memcpy(kernel::HostPtr(corners), texture, sizeof texture);
        kernel::CallGuest(ctx, kQuad, {Bits((x - from_x) / px), Bits((y - from_y) / py), Bits(float(side) / px),
                                       Bits(float(side) / py), colour, corners, picture.reference});
    };
    uint32_t colour = R32(renderer + kRendererColour), chosen;
    if (game::CrosshairColour(chosen)) colour = 0xFF000000 | chosen;
    game::CallThis(ctx, kFlush, renderer);
    if (game::Opt().crosshair_stroke && made.stroke.reference) {
        draw(made.stroke, left - 1, top - 1, made.side + 2, 0xFF000000 | game::CrosshairStrokeColour());
    }
    draw(made.cross, left, top, made.side, colour);
    game::CallThis(ctx, kFlush, renderer);
    return true;
}
