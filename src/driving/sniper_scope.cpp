// The opening level's sniper scope is a 152 texel quarter of a ring, the marks of the zoom's
// dial and a small ring of 29 texels, all from one 256x256 sheet, so they came out soft at any resolution past the
// console's. Each is drawn here for the screen's own pixels and put in the place of its part of the sheet as it is
// queued; the long lines are the game's plain quads and sharp as they are. The rings' places were cut to a whole pixel
// of the console's frame from a middle that wavers around one, so they twitched by one against the lines; they go to the nearest.
#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

#include "driving/crosshair.h"
#include "driving/picture.h"
#include "driving/prompts.h"
#include "driving/vehicle_hud.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;
using driving::In;
using driving::kReferenceTo;
using driving::kRendererSheets;
using driving::Picture;

constexpr uint32_t kHud = 0x23F44C;  // pointer
// HUD: its images, pointers
constexpr uint32_t kDialMark = 0xA0;
constexpr uint32_t kRingQuarter = 0xA4;
constexpr uint32_t kMiddleRing = 0x288;
constexpr uint32_t kMiddle = 0x380;  // the scope's on the frame, x and y
// the HUD's renderer: the scale images are drawn at
constexpr uint32_t kRendererScale = 0x80;  // x and y
// image: its part of the sheet, floats of 1, its width on the frame, and the sheet's place in the renderer
constexpr uint32_t kImageLeft = 0x30;  // then its right, top and bottom
constexpr uint32_t kImageWidth = 0x40;  // then its height
constexpr uint32_t kImageSheet = 0x4C;
constexpr float kMiddleRoom = 1;  // texels: the game's middle ring is cut off by its image's sides, ours has room
constexpr float kImageInset = 1.0f / 512;  // 0x193E34: what the draw leaves out of each side
constexpr float kSheet = 256;
constexpr uint32_t kArguments = 4;  // the image draw's

struct Area {
    float x0, y0, x1, y1;  // texels of the sheet
};

std::map<std::pair<uint32_t, int>, Picture> g_made;  // by the image's place in the HUD and the screen's scale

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

float ShapeAt(uint32_t kind, float x, float y, float k) {
    if (kind == kRingQuarter) return RingAt(x, y, k);
    return kind == kMiddleRing ? MiddleAt(x, y, k) : MarkAt(x, y, k);
}

// the shape over its part of the sheet, k pixels a texel; under two of its texels to a pixel of the screen
Picture Make(uint32_t kind, const Area& area, float k) {
    return driving::MakePicture((area.x1 - area.x0) * k, (area.y1 - area.y0) * k, [&](float u, float v) {
        return ShapeAt(kind, std::lerp(area.x0, area.x1, u), std::lerp(area.y0, area.y1, v), k);
    });
}

}  // namespace

// an image's draw, thiscall (x, y, image, 0): the renderer in ecx. It queues a quad for each way the image is
// mirrored.
X86_EXTERN_FUNC(__imp__sub_000D69A0);
X86_FUNC(sub_000D69A0) {
    if (driving::DrawKeyPicture(ctx, base)) return;
    uint32_t renderer = ctx.ecx, hud = R32(kHud), image = R32(ctx.esp + 12);
    driving::NoteImage(renderer, image, G<int32_t>(ctx.esp + 4), G<int32_t>(ctx.esp + 8));
    if (driving::DrawCrosshair(ctx, renderer, image)) return kernel::Return(ctx, 0, kArguments);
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
    float k = std::fabs(size[0] * scale[0]) / (area.x1 - area.x0) * driving::ScreenScale();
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
    Picture& made = it->second;
    if (fresh) made = Make(kind, area, k);
    if (!made.reference) return __imp__sub_000D69A0(ctx, base);
    driving::ReferLike(made, sheet);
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
