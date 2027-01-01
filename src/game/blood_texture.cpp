#include "game/blood_texture.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "gpu/texture.h"
#include "kernel/snapshot.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

uint32_t game::Swizzled(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    uint32_t out = 0;
    int bit = 0;
    for (uint32_t b = 1; b < w || b < h; b <<= 1) {
        if (b < w) out |= (x & b ? 1u : 0u) << bit++;
        if (b < h) out |= (y & b ? 1u : 0u) << bit++;
    }
    return out;
}

namespace {

using game::Picture;
using kernel::G;
using kernel::R32;

uint32_t Log2(uint32_t v) {
    uint32_t n = 0;
    while (v >>= 1) n++;
    return n;
}

enum : uint32_t { kA8L8 = 0x1A, kA4R4G4B4 = 0x04, kDxt5 = 0x0F };

// the part of in that rect covers, at half the size in out, the grey weighed by alpha; rect becomes out's
void Halve(const Picture& in, Picture& out, game::Rect& rect) {
    rect = {rect.x0 / 2, rect.y0 / 2, std::min(rect.x1 / 2, out.width - 1), std::min(rect.y1 / 2, out.height - 1)};
    for (uint32_t y = rect.y0; y <= rect.y1; y++) {
        for (uint32_t x = rect.x0; x <= rect.x1; x++) {
            uint32_t alpha = 0, grey = 0, plain = 0;
            for (uint32_t i = 0; i < 4; i++) {
                uint32_t t = std::min(y * 2 + i / 2, in.height - 1) * in.width + std::min(x * 2 + i % 2, in.width - 1);
                alpha += in.alpha[t];
                grey += in.alpha[t] * in.grey[t];
                plain += in.grey[t];
            }
            out.alpha[y * out.width + x] = uint8_t(alpha / 4);
            out.grey[y * out.width + x] = uint8_t(alpha ? grey / alpha : plain / 4);
        }
    }
}

void Fill(uint32_t texture, uint32_t format, std::vector<Picture>& levels, game::Rect rect) {
    uint32_t at = mem::VirtualFromPhysical(R32(texture + 4));
    std::vector<uint32_t> across;
    for (size_t l = 0; l < levels.size(); l++) {
        if (l) Halve(levels[l - 1], levels[l], rect);
        const Picture& p = levels[l];
        across.resize(p.width);
        for (uint32_t x = rect.x0; x <= rect.x1; x++) across[x] = game::Swizzled(x, 0, p.width, p.height);
        uint16_t* texels = &G<uint16_t>(at);
        for (uint32_t y = rect.y0; y <= rect.y1; y++) {
            uint32_t down = game::Swizzled(0, y, p.width, p.height);
            for (uint32_t x = rect.x0; x <= rect.x1; x++) {
                uint32_t i = y * p.width + x;
                uint32_t alpha = p.alpha[i], grey = p.grey[i], texel = alpha << 8 | grey;
                // wine: red and a little blue, the green is under one of its 16 steps
                if (format == kA4R4G4B4) texel = (alpha * 15 + 127) / 255 << 12 | (grey * 15 + 127) / 255 << 8 | (grey * 3 + 127) / 255;
                texels[across[x] | down] = uint16_t(texel);
            }
        }
        at += p.width * p.height * 2;
    }
}

// a D3DTexture: Common, Data, Lock, Format, Size
uint32_t Make(uint32_t format, uint32_t w, uint32_t h, uint32_t levels, uint32_t bytes) {
    constexpr uint32_t kOwnedTexture = 0x00040001;  // a texture, one reference
    constexpr uint32_t kTwoDimensions = 0x29;
    constexpr uint32_t kPageSize = 0x1000;
    // not from the console's own 64 MB, which a level nearly fills: addresses past those are taken as they are
    uint32_t data = mem::AllocSystem(bytes, kPageSize);
    if (!data) return 0;
    uint32_t header = mem::AllocSystem(20);
    kernel::W32(header, kOwnedTexture);
    kernel::W32(header + 4, mem::PhysicalFromVirtual(data));
    kernel::W32(header + 8, 0);
    kernel::W32(header + 12, format << 8 | kTwoDimensions | levels << 16 | Log2(w) << 20 | Log2(h) << 24);
    kernel::W32(header + 16, 0);
    return header;
}

// of two bytes a texel, with every smaller level
uint32_t Make(uint32_t format, uint32_t w, uint32_t h) {
    uint32_t levels = Log2(std::max(w, h)) + 1;
    uint32_t bytes = 0;
    for (uint32_t l = 0; l < levels; l++) bytes += std::max(w >> l, 1u) * std::max(h >> l, 1u) * 2;
    return Make(format, w, h, levels, bytes);
}

uint32_t Unsaved(uint32_t texture) { return game::KeepOutOfSaves(texture); }

}  // namespace

uint32_t game::KeepOutOfSaves(uint32_t texture) {
    if (texture) mem::LeaveOutOfSaves(mem::VirtualFromPhysical(R32(texture + 4)));
    return texture;
}

std::vector<Picture> game::Levels(Picture picture) {
    std::vector<Picture> out;
    uint32_t w = picture.width, h = picture.height;
    out.push_back(std::move(picture));
    while (w > 1 || h > 1) {
        w = std::max(w / 2, 1u), h = std::max(h / 2, 1u);
        out.push_back({w, h, std::vector<uint8_t>(w * h), std::vector<uint8_t>(w * h)});
    }
    return out;
}

uint32_t game::MakeGreyTexture(Picture picture) {
    uint32_t w = picture.width, h = picture.height;
    uint32_t texture = Make(kA8L8, w, h);
    std::vector<Picture> levels = Levels(std::move(picture));
    if (texture) Fill(texture, kA8L8, levels, {0, 0, w - 1, h - 1});
    return texture;
}

void game::FillGreyTexture(uint32_t texture, Picture picture) {
    Rect all{0, 0, picture.width - 1, picture.height - 1};
    std::vector<Picture> levels = Levels(std::move(picture));
    Fill(texture, kA8L8, levels, all);
    gpu::MarkDirty(texture);
}

uint32_t game::CopyTexture(uint32_t texture, const std::function<uint32_t(uint32_t)>& change) {
    constexpr uint32_t kA8R8G8B8 = 0x06;
    uint32_t format = R32(texture + 12);
    if ((format >> 8 & 0xFF) != kA8R8G8B8) return 0;
    uint32_t w = 1u << (format >> 20 & 0xF), h = 1u << (format >> 24 & 0xF);
    uint32_t copy = Unsaved(Make(kA8R8G8B8, w, h, 1, w * h * 4));
    if (!copy) return 0;
    uint32_t from = mem::VirtualFromPhysical(R32(texture + 4)), to = mem::VirtualFromPhysical(R32(copy + 4));
    for (uint32_t i = 0; i < w * h * 4; i += 4) kernel::W32(to + i, change(R32(from + i)));
    return copy;
}

uint32_t game::MakeDxt5Texture(uint32_t width, uint32_t height, uint32_t levels, const void* blocks, uint32_t bytes) {
    uint32_t texture = Unsaved(Make(kDxt5, width, height, levels, bytes));
    if (texture) std::memcpy(&G<uint8_t>(mem::VirtualFromPhysical(R32(texture + 4))), blocks, bytes);
    return texture;
}

uint32_t game::MakeColourTexture(uint32_t width, uint32_t height) {
    constexpr uint32_t kA8R8G8B8 = 0x06;
    return Make(kA8R8G8B8, width, height, 1, width * height * 4);
}

uint32_t game::MakeBloodTexture(uint32_t width, uint32_t height) { return Make(kA4R4G4B4, width, height); }

void game::FillBloodTexture(uint32_t texture, std::vector<Picture>& levels, const Rect& changed) {
    Fill(texture, kA4R4G4B4, levels, changed);
    gpu::MarkDirty(texture);
}
