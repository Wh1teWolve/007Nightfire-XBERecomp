// The opening level's sniper scope is a 152 texel quarter of a ring, the marks of the zoom's
// dial and a small ring of 29 texels, all from one 256x256 sheet, so they came out soft at any resolution past the
// console's. Each is drawn here for the screen's own pixels and put in the place of its part of the sheet as it is
// queued; the long lines are the game's plain quads and sharp as they are. The rings' places were cut to a whole pixel
// of the console's frame from a middle that wavers around one, so they twitched by one against the lines; they go to the nearest.
#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <utility>

#include "app/app.h"
#include "common/options.h"
#include "driving/prompts.h"
#include "gpu/fsr.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kHud = 0x23F44C;  // pointer
// HUD: its images, pointers
constexpr uint32_t kDialMark = 0xA0;
constexpr uint32_t kRingQuarter = 0xA4;
constexpr uint32_t kMiddleRing = 0x288;
constexpr uint32_t kMiddle = 0x380;  // the scope's on the frame, x and y
// the HUD's renderer: its sheets' texture references, and the scale images are drawn at
constexpr uint32_t kRendererSheets = 0x10;
constexpr uint32_t kRendererScale = 0x80;  // x and y
// image: its part of the sheet, floats of 1, its width on the frame, and the sheet's place in the renderer
constexpr uint32_t kImageLeft = 0x30;  // then its right, top and bottom
constexpr uint32_t kImageWidth = 0x40;  // then its height
constexpr uint32_t kImageSheet = 0x4C;
constexpr float kMiddleRoom = 1;  // texels: the game's middle ring is cut off by its image's sides, ours has room
constexpr float kImageInset = 1.0f / 512;  // 0x193E34: what the draw leaves out of each side
constexpr float kSheet = 256;
constexpr float kFrameHeight = 480;

// texture reference: what it refers to, which has the D3DTexture
constexpr uint32_t kReferenceSize = 0x4C;
constexpr uint32_t kReferenceSelf = 0x48;  // pointer to itself
constexpr uint32_t kReferenceTo = 0x40;
constexpr uint32_t kReferencePalette = 0x38;
constexpr uint32_t kSharedSize = 0x34;
constexpr uint32_t kSharedTexture = 0x28;

struct Area {
    float x0, y0, x1, y1;  // texels of the sheet
};

// a picture made: the reference to draw it by
struct Made {
    uint32_t reference = 0;
    uint32_t texture = 0;
    uint32_t w = 0, h = 0;
};
std::map<std::pair<uint32_t, int>, Made> g_made;  // by the image's place in the HUD and the screen's scale

// how much of a pixel is within a shape whose edge passes its middle at distance 0 and is in by d pixels
float In(float d) { return std::clamp(d + 0.5f, 0.0f, 1.0f); }

// The alpha at a place on the sheet, k pixels a texel: the game's shapes, measured off it.
float RingAt(float x, float y, float k) {
    float r = std::hypot(x, y);
    float outer = In((151.5f - r) * k);
    float bright = outer * In((r - 150.2f) * k);
    float dim = outer * In((r - 148.9f) * k);
    return std::lerp(0.25f * dim, 0.565f, bright);
}

float MiddleAt(float x, float y, float k) {
    float dx = std::fabs(x - 175.5f), dy = std::fabs(y - 240.5f);
    float r = std::hypot(dx, dy);
    float ring = 0.8f * In((14.65f - r) * k) * In((r - 13.2f) * k) * In((std::min(dx, dy) - 1.5f) * k);
    float cross = In((0.5f - std::min(dx, dy)) * k) * In((2.5f - std::max(dx, dy)) * k);
    return std::max(ring, cross);
}

float MarkAt(float x, float y, float k) {
    // clockwise
    static constexpr float kCorners[4][2] = {{213.7f, 137.1f}, {220.1f, 138.0f}, {219.1f, 151.9f}, {213.1f, 151.9f}};
    float in = 1;
    for (int i = 0; i < 4; i++) {
        const float *a = kCorners[i], *b = kCorners[(i + 1) % 4];
        float ex = b[0] - a[0], ey = b[1] - a[1];
        in *= In((ex * (y - a[1]) - ey * (x - a[0])) / std::hypot(ex, ey) * k);
    }
    return in;
}

float AlphaAt(uint32_t kind, float x, float y, float k) {
    if (kind == kRingQuarter) return RingAt(x, y, k);
    return kind == kMiddleRing ? MiddleAt(x, y, k) : MarkAt(x, y, k);
}

// where the console keeps a texel: the bits of x and y interleaved, the longer side's last ones on top
uint32_t Swizzled(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    uint32_t out = 0;
    int bit = 0;
    for (uint32_t b = 1; b < w || b < h; b <<= 1) {
        if (b < w) out |= (x & b ? 1u : 0u) << bit++;
        if (b < h) out |= (y & b ? 1u : 0u) << bit++;
    }
    return out;
}

// white, with the shape in its alpha; under two of its texels to a pixel of the screen, so that it needs no levels
Made Make(uint32_t kind, const Area& area, float k) {
    constexpr uint32_t kOwnedTexture = 0x00040001;  // a texture, one reference
    constexpr uint32_t kA8R8G8B8 = 0x06;
    constexpr uint32_t kTwoDimensions = 0x29;
    constexpr uint32_t kLargest = 4096;
    auto side = [&](float texels) { return std::clamp(std::bit_ceil(uint32_t(std::ceil(texels * k))), 8u, kLargest); };
    Made made;
    made.w = side(area.x1 - area.x0), made.h = side(area.y1 - area.y0);
    uint32_t texels = mem::AllocSystem(made.w * made.h * 4, 0x1000);
    made.texture = mem::AllocSystem(20);
    made.reference = mem::AllocSystem(kReferenceSize + kSharedSize);
    if (!texels || !made.texture || !made.reference) return {};
    uint32_t* out = &G<uint32_t>(texels);
    for (uint32_t y = 0; y < made.h; y++) {
        float v = std::lerp(area.y0, area.y1, (float(y) + 0.5f) / float(made.h));
        for (uint32_t x = 0; x < made.w; x++) {
            float u = std::lerp(area.x0, area.x1, (float(x) + 0.5f) / float(made.w));
            uint32_t alpha = uint32_t(std::lround(AlphaAt(kind, u, v, k) * 255));
            out[Swizzled(x, y, made.w, made.h)] = alpha << 24 | 0xFFFFFF;
        }
    }
    W32(made.texture, kOwnedTexture);
    W32(made.texture + 4, mem::PhysicalFromVirtual(texels));
    W32(made.texture + 8, 0);
    uint32_t sizes = uint32_t(std::countr_zero(made.w)) << 20 | uint32_t(std::countr_zero(made.h)) << 24;
    W32(made.texture + 12, kA8R8G8B8 << 8 | kTwoDimensions | 1 << 16 | sizes);
    W32(made.texture + 16, 0);
    return made;
}

// the game's reference to the sheet, to our texture in its place
void Refer(const Made& made, uint32_t sheet) {
    uint32_t shared = made.reference + kReferenceSize;
    for (uint32_t i = 0; i < kReferenceSize; i += 4) W32(made.reference + i, R32(sheet + i));
    for (uint32_t i = 0; i < kSharedSize; i += 4) W32(shared + i, R32(R32(sheet + kReferenceTo) + i));
    W32(made.reference + kReferenceSelf, made.reference);
    W32(made.reference + kReferenceTo, shared);
    W32(made.reference + kReferencePalette, 0);
    W32(shared + kSharedTexture, made.texture);
}

// pixels of the target the HUD draws on to a pixel of its frame
float ScreenScale() {
    float scale = app::RenderScale(uint32_t(kFrameHeight));
    // with FSR the scene alone is smaller
    if (game::Opt().fsr && fsr::Upscaling()) scale *= 100.0f / float(app::Get().render_percent);
    return scale;
}

}  // namespace

// an image's draw, thiscall (x, y, image, 0): the renderer in ecx. It queues a quad for each way the image is
// mirrored.
X86_EXTERN_FUNC(__imp__sub_000D69A0);
X86_FUNC(sub_000D69A0) {
    if (driving::DrawKeyPicture(ctx, base)) return;
    uint32_t renderer = ctx.ecx, hud = R32(kHud), image = R32(ctx.esp + 12);
    uint32_t kind = 0;
    for (uint32_t k : {kDialMark, kRingQuarter, kMiddleRing}) {
        if (hud && image && R32(hud + k) == image) kind = k;
    }
    if (!kind) return __imp__sub_000D69A0(ctx, base);
    float* sides = &G<float>(image + kImageLeft);  // left, right, top, bottom
    uint32_t slot = renderer + kRendererSheets + R32(image + kImageSheet) * 4;
    uint32_t sheet = R32(slot);
    Area area{(sides[0] + kImageInset) * kSheet, (sides[2] + kImageInset) * kSheet, (sides[1] - kImageInset) * kSheet,
              (sides[3] - kImageInset) * kSheet};
    float* size = &G<float>(image + kImageWidth);
    float scale[2] = {G<float>(renderer + kRendererScale), G<float>(renderer + kRendererScale + 4)};
    float k = std::fabs(size[0] * scale[0]) / (area.x1 - area.x0) * ScreenScale();
    if (!sheet || !R32(sheet + kReferenceTo) || area.x1 <= area.x0 || area.y1 <= area.y0 || !(k > 0)) {
        return __imp__sub_000D69A0(ctx, base);
    }
    float was_size[2] = {size[0], size[1]};
    int32_t* place = &G<int32_t>(ctx.esp + 4);
    bool room = kind == kMiddleRing;
    for (int i = 0; i < 2 && kind != kDialMark; i++) {
        float middle = G<float>(hud + kMiddle + i * 4);
        float at = float(place[i]) + (room ? size[i] * scale[i] / 2 : 0);
        if (at == std::trunc(middle)) place[i] += int32_t(std::floor(middle + 0.5f) - std::trunc(middle));
    }
    if (room) {
        float grow_x = kMiddleRoom * (area.x1 - area.x0) / size[0], grow_y = kMiddleRoom * (area.y1 - area.y0) / size[1];
        area = {area.x0 - grow_x, area.y0 - grow_y, area.x1 + grow_x, area.y1 + grow_y};
    }
    auto [it, fresh] = g_made.try_emplace({kind, int(std::lround(k * 64))});
    Made& made = it->second;
    if (fresh) made = Make(kind, area, k);
    if (!made.reference) return __imp__sub_000D69A0(ctx, base);
    Refer(made, sheet);
    float was[4];
    std::copy_n(sides, 4, was);
    // all of ours, to the middle of its outer texels
    float inset_x = 0.5f / float(made.w) - kImageInset, inset_y = 0.5f / float(made.h) - kImageInset;
    sides[0] = inset_x, sides[1] = 1 - inset_x;
    sides[2] = inset_y, sides[3] = 1 - inset_y;
    if (room) {
        for (int i = 0; i < 2; i++) {
            size[i] += 2 * kMiddleRoom;
            place[i] -= int32_t(std::lround(kMiddleRoom * scale[i]));
        }
    }
    W32(slot, made.reference);
    __imp__sub_000D69A0(ctx, base);
    W32(slot, sheet);
    std::copy_n(was, 4, sides);
    std::copy_n(was_size, 2, size);
}
