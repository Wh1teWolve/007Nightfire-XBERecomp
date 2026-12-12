#include "d3d/picture.h"

#include <algorithm>
#include <cstring>

namespace gpu {

namespace {

struct Rgb {
    uint8_t c[3];
};

Rgb Unpack565(uint32_t v) {
    return {{uint8_t((v & 31) * 255 / 31), uint8_t((v >> 5 & 63) * 255 / 63), uint8_t((v >> 11 & 31) * 255 / 31)}};
}

constexpr uint32_t kBlockSide = 4;
constexpr uint32_t kBlockTexels = kBlockSide * kBlockSide;

// a BC1 colour block's, or BC2's and BC3's second half's
void DecodeColours(const uint8_t* b, bool bc1, uint32_t (&out)[kBlockTexels]) {
    uint32_t c0 = uint32_t(b[0] | b[1] << 8);
    uint32_t c1 = uint32_t(b[2] | b[3] << 8);
    Rgb ends[2] = {Unpack565(c0), Unpack565(c1)};
    bool four = !bc1 || c0 > c1;
    uint32_t colours[4] = {};
    for (uint32_t i = 0; i < 3; i++) {
        uint32_t x = ends[0].c[i];
        uint32_t y = ends[1].c[i];
        uint32_t v[4] = {x, y, four ? (2 * x + y) / 3 : (x + y) / 2, four ? (x + 2 * y) / 3 : 0};
        for (uint32_t k = 0; k < 4; k++) colours[k] |= v[k] << (8 * i);
    }
    for (uint32_t k = 0; k < 4; k++) {
        if (four || k < 3) colours[k] |= 0xFF000000;
    }
    uint32_t index = uint32_t(b[4]) | uint32_t(b[5]) << 8 | uint32_t(b[6]) << 16 | uint32_t(b[7]) << 24;
    for (uint32_t t = 0; t < kBlockTexels; t++) out[t] = colours[index >> (2 * t) & 3];
}

void DecodeAlphaBc2(const uint8_t* b, uint8_t (&out)[kBlockTexels]) {
    for (uint32_t t = 0; t < kBlockTexels; t++) out[t] = uint8_t((b[t / 2] >> (t % 2 * 4) & 15) * 17);
}

void DecodeAlphaBc3(const uint8_t* b, uint8_t (&out)[kBlockTexels]) {
    uint32_t a[8] = {b[0], b[1]};
    bool eight = b[0] > b[1];
    uint32_t steps = eight ? 7 : 5;
    for (uint32_t i = 1; i < steps; i++) a[i + 1] = ((steps - i) * b[0] + i * b[1]) / steps;
    if (!eight) a[7] = 255;
    uint64_t bits = 0;
    for (uint32_t i = 0; i < 6; i++) bits |= uint64_t(b[2 + i]) << (8 * i);
    for (uint32_t t = 0; t < kBlockTexels; t++) out[t] = uint8_t(a[bits >> (3 * t) & 7]);
}

void DecodeBlocks(Host host, const std::vector<uint8_t>& in, uint32_t pitch, Picture& p) {
    uint32_t size = host == Host::BC1 ? 8 : 16;
    for (uint32_t y = 0; y < p.h; y += kBlockSide) {
        for (uint32_t x = 0; x < p.w; x += kBlockSide) {
            size_t at = size_t(y / kBlockSide) * pitch + size_t(x / kBlockSide) * size;
            if (at + size > in.size()) continue;
            const uint8_t* b = &in[at];
            uint32_t texels[kBlockTexels];
            DecodeColours(b + size - 8, host == Host::BC1, texels);
            uint8_t alpha[kBlockTexels];
            if (host == Host::BC2) DecodeAlphaBc2(b, alpha);
            if (host == Host::BC3) DecodeAlphaBc3(b, alpha);
            for (uint32_t t = 0; t < kBlockTexels; t++) {
                if (host != Host::BC1) texels[t] = (texels[t] & 0xFFFFFF) | uint32_t(alpha[t]) << 24;
                uint32_t tx = x + t % kBlockSide;
                uint32_t ty = y + t / kBlockSide;
                if (tx < p.w && ty < p.h) p.px[size_t(ty) * p.w + tx] = texels[t];
            }
        }
    }
}

}  // namespace

bool DecodePicture(const TextureDesc& d, const uint8_t* guest, const uint32_t* palette, Picture& p) {
    const FormatInfo& fi = Format(d.format);
    std::vector<uint8_t> px;
    uint32_t pitch = 0;
    DecodeLevel(d, 0, 0, guest, palette, px, pitch);
    p.w = d.width;
    p.h = d.height;
    p.px.assign(size_t(p.w) * p.h, 0);
    if (fi.compressed) {
        DecodeBlocks(fi.host, px, pitch, p);
        return true;
    }
    if (pitch < p.w * 4 || px.size() < size_t(pitch) * p.h) return false;
    for (uint32_t y = 0; y < p.h; y++) std::memcpy(&p.px[size_t(y) * p.w], &px[size_t(y) * pitch], size_t(p.w) * 4);
    return true;
}

}  // namespace gpu
