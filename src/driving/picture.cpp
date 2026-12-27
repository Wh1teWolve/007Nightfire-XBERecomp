#include "driving/picture.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include "app/app.h"
#include "common/options.h"
#include "gpu/fsr.h"
#include "kernel/memory.h"
#include "kernel/snapshot.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr float kFrameHeight = 480;

// texture reference: what it refers to, which has the D3DTexture
constexpr uint32_t kReferenceSize = 0x4C;
constexpr uint32_t kReferenceSelf = 0x48;  // pointer to itself
constexpr uint32_t kReferencePalette = 0x38;
constexpr uint32_t kSharedSize = 0x34;
constexpr uint32_t kSharedTexture = 0x28;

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

}  // namespace

float driving::In(float d) { return std::clamp(d + 0.5f, 0.0f, 1.0f); }

namespace {

constexpr uint32_t kLargest = 4096;

// texel (x, y) gives each its colour
template <class Texel>
driving::Picture Make(uint32_t w, uint32_t h, const Texel& texel) {
    constexpr uint32_t kOwnedTexture = 0x00040001;  // a texture, one reference
    constexpr uint32_t kA8R8G8B8 = 0x06;
    constexpr uint32_t kTwoDimensions = 0x29;
    driving::Picture made;
    made.w = w, made.h = h;
    uint32_t texels = mem::AllocSystem(made.w * made.h * 4, 0x1000);
    made.texture = mem::AllocSystem(20);
    made.reference = mem::AllocSystem(kReferenceSize + kSharedSize);
    if (!texels || !made.texture || !made.reference) return {};
    mem::LeaveOutOfSaves(texels);  // only our drawing reads them
    uint32_t* out = &G<uint32_t>(texels);
    for (uint32_t y = 0; y < made.h; y++)
        for (uint32_t x = 0; x < made.w; x++) out[Swizzled(x, y, made.w, made.h)] = texel(x, y);
    W32(made.texture, kOwnedTexture);
    W32(made.texture + 4, mem::PhysicalFromVirtual(texels));
    W32(made.texture + 8, 0);
    uint32_t sizes = uint32_t(std::countr_zero(made.w)) << 20 | uint32_t(std::countr_zero(made.h)) << 24;
    W32(made.texture + 12, kA8R8G8B8 << 8 | kTwoDimensions | 1 << 16 | sizes);
    W32(made.texture + 16, 0);
    return made;
}

}  // namespace

driving::Picture driving::MakePicture(float w, float h, const AlphaAt& alpha) {
    auto side = [&](float texels) { return std::clamp(std::bit_ceil(uint32_t(std::ceil(texels))), 8u, kLargest); };
    const uint32_t wide = side(w), high = side(h);
    return Make(wide, high, [&](uint32_t x, uint32_t y) {
        float a = alpha((float(x) + 0.5f) / float(wide), (float(y) + 0.5f) / float(high));
        return uint32_t(std::lround(std::clamp(a, 0.0f, 1.0f) * 255)) << 24 | 0xFFFFFF;
    });
}

driving::Picture driving::MakeColourPicture(uint32_t w, uint32_t h, const uint32_t* argb) {
    if (!std::has_single_bit(w) || !std::has_single_bit(h) || std::max(w, h) > kLargest) return {};
    return Make(w, h, [&](uint32_t x, uint32_t y) { return argb[size_t(y) * w + x]; });
}

void driving::ReferLike(const Picture& picture, uint32_t sheet) {
    uint32_t shared = picture.reference + kReferenceSize;
    for (uint32_t i = 0; i < kReferenceSize; i += 4) W32(picture.reference + i, R32(sheet + i));
    for (uint32_t i = 0; i < kSharedSize; i += 4) W32(shared + i, R32(R32(sheet + kReferenceTo) + i));
    W32(picture.reference + kReferenceSelf, picture.reference);
    W32(picture.reference + kReferenceTo, shared);
    W32(picture.reference + kReferencePalette, 0);
    W32(shared + kSharedTexture, picture.texture);
}

float driving::ScreenScale() {
    float scale = app::RenderScale(uint32_t(kFrameHeight));
    // with FSR the scene alone is smaller
    if (game::Opt().fsr && fsr::Upscaling()) scale *= 100.0f / float(app::Get().render_percent);
    return scale;
}
