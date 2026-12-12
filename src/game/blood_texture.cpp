#include "game/blood_texture.h"

#include <algorithm>
#include <vector>

#include "gpu/texture.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using game::Picture;
using kernel::G;
using kernel::R32;

// half the size, the grey weighed by alpha
Picture Halve(const Picture& in) {
    uint32_t w = std::max(in.width / 2, 1u), h = std::max(in.height / 2, 1u);
    Picture out{w, h, std::vector<uint8_t>(w * h), std::vector<uint8_t>(w * h)};
    for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) {
            uint32_t alpha = 0, grey = 0, plain = 0;
            for (uint32_t i = 0; i < 4; i++) {
                uint32_t t = std::min(y * 2 + i / 2, in.height - 1) * in.width + std::min(x * 2 + i % 2, in.width - 1);
                alpha += in.alpha[t];
                grey += in.alpha[t] * in.grey[t];
                plain += in.grey[t];
            }
            out.alpha[y * w + x] = uint8_t(alpha / 4);
            out.grey[y * w + x] = uint8_t(alpha ? grey / alpha : plain / 4);
        }
    }
    return out;
}

// where the console keeps a texel: the bits of x and y interleaved, x first, the longer side's last bits on top
uint32_t Swizzled(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    uint32_t out = 0;
    int bit = 0;
    for (uint32_t b = 1; b < w || b < h; b <<= 1) {
        if (b < w) out |= (x & b ? 1u : 0u) << bit++;
        if (b < h) out |= (y & b ? 1u : 0u) << bit++;
    }
    return out;
}

uint32_t Log2(uint32_t v) {
    uint32_t n = 0;
    while (v >>= 1) n++;
    return n;
}

enum : uint32_t { kA8L8 = 0x1A, kA4R4G4B4 = 0x04 };

void Fill(uint32_t texture, uint32_t format, Picture picture) {
    uint32_t at = mem::VirtualFromPhysical(R32(texture + 4));
    for (uint32_t left = Log2(std::max(picture.width, picture.height)) + 1; left; left--) {
        for (uint32_t y = 0; y < picture.height; y++) {
            for (uint32_t x = 0; x < picture.width; x++) {
                uint32_t i = y * picture.width + x;
                uint32_t alpha = picture.alpha[i], grey = picture.grey[i], texel = alpha << 8 | grey;
                // the red alone: the blood's green and blue are under one of its 16 steps
                if (format == kA4R4G4B4) texel = (alpha * 15 + 127) / 255 << 12 | (grey * 15 + 127) / 255 << 8;
                G<uint16_t>(at + Swizzled(x, y, picture.width, picture.height) * 2) = uint16_t(texel);
            }
        }
        at += picture.width * picture.height * 2;
        picture = Halve(picture);
    }
}

// a D3DTexture: Common, Data, Lock, Format, Size
uint32_t Make(uint32_t format, const Picture& picture) {
    constexpr uint32_t kOwnedTexture = 0x00040001;  // a texture, one reference
    constexpr uint32_t kTwoDimensions = 0x29;
    constexpr uint32_t kPageSize = 0x1000;
    uint32_t w = picture.width, h = picture.height;
    uint32_t levels = Log2(std::max(w, h)) + 1;
    uint32_t bytes = 0;
    for (uint32_t l = 0; l < levels; l++) bytes += std::max(w >> l, 1u) * std::max(h >> l, 1u) * 2;
    // not from the console's own 64 MB, which a level nearly fills: addresses past those are taken as they are
    uint32_t data = mem::AllocSystem(bytes, kPageSize);
    if (!data) return 0;
    uint32_t header = mem::AllocSystem(20);
    kernel::W32(header, kOwnedTexture);
    kernel::W32(header + 4, mem::PhysicalFromVirtual(data));
    kernel::W32(header + 8, 0);
    kernel::W32(header + 12, format << 8 | kTwoDimensions | levels << 16 | Log2(w) << 20 | Log2(h) << 24);
    kernel::W32(header + 16, 0);
    Fill(header, format, picture);
    return header;
}

}  // namespace

uint32_t game::MakeGreyTexture(Picture picture) { return Make(kA8L8, picture); }

uint32_t game::MakeBloodTexture(const Picture& picture) { return Make(kA4R4G4B4, picture); }

void game::FillBloodTexture(uint32_t texture, const Picture& picture) {
    Fill(texture, kA4R4G4B4, picture);
    gpu::MarkDirty(texture);
}
