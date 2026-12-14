// The game's own icon. An Xbox game has two pictures in its xbe: $$XTIMAGE, 128 x 128, which the dashboard shows for
// the game, and $$XSIMAGE, 64 x 64, for its saves. Nightfire's are round, on black. They are read from the player's
// files at each start, and none of them is in this project.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string_view>
#include <utility>

#include "app/game_icon.h"

namespace app {

namespace {

struct Picture {
    int side = 0;
    std::vector<uint32_t> px;  // B8G8R8A8
};

Picture g_title, g_save;

struct Reader {
    const std::vector<uint8_t>& bytes;
    uint32_t R32(size_t at) const {
        uint32_t v = 0;
        if (at + 4 <= bytes.size()) std::memcpy(&v, &bytes[at], 4);
        return v;
    }
};

// where a section's bytes are in the file, 0 without it
size_t Section(const Reader& xbe, std::string_view name) {
    constexpr size_t kBase = 0x104, kCount = 0x11C, kHeaders = 0x120, kHeaderSize = 0x38, kFileAt = 12, kName = 20;
    constexpr uint32_t kMostSections = 256;
    uint32_t base = xbe.R32(kBase), count = std::min(xbe.R32(kCount), kMostSections);
    for (uint32_t i = 0; i < count; i++) {
        size_t header = size_t(xbe.R32(kHeaders) - base) + i * kHeaderSize;
        size_t at = xbe.R32(header + kName) - base;
        if (at + name.size() >= xbe.bytes.size()) continue;
        if (!std::memcmp(&xbe.bytes[at], name.data(), name.size()) && !xbe.bytes[at + name.size()]) return xbe.R32(header + kFileAt);
    }
    return 0;
}

uint32_t Mix(uint32_t a, uint32_t b, uint32_t of_a, uint32_t of_b) {
    uint32_t out = 0xFF000000;
    for (int c = 0; c < 24; c += 8) out |= ((a >> c & 0xFF) * of_a + (b >> c & 0xFF) * of_b) / (of_a + of_b) << c;
    return out;
}

uint32_t From565(uint32_t c) {
    uint32_t r = c >> 11, g = c >> 5 & 63, b = c & 31;
    return 0xFF000000 | (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
}

// a packed resource (XPR0) of one BC1 picture
Picture Unpack(const Reader& xbe, size_t at) {
    constexpr uint32_t kMagic = 0x30525058, kBc1 = 0x0C;
    constexpr size_t kHeaderSize = 8, kFormat = 24;
    if (!at || xbe.R32(at) != kMagic) return {};
    uint32_t format = xbe.R32(at + kFormat), wide = format >> 20 & 15, high = format >> 24 & 15;
    if ((format >> 8 & 0xFF) != kBc1 || wide != high || wide < 4 || wide > 8) return {};
    int side = 1 << wide;
    size_t data = at + xbe.R32(at + kHeaderSize);
    if (data + size_t(side) * side / 2 > xbe.bytes.size()) return {};
    Picture out{side, std::vector<uint32_t>(size_t(side) * side)};
    for (int by = 0; by < side; by += 4)
        for (int bx = 0; bx < side; bx += 4, data += 8) {
            uint32_t ends = xbe.R32(data), picks = xbe.R32(data + 4), c0 = ends & 0xFFFF, c1 = ends >> 16;
            uint32_t a = From565(c0), b = From565(c1);
            uint32_t colours[4] = {a, b, c0 > c1 ? Mix(a, b, 2, 1) : Mix(a, b, 1, 1), c0 > c1 ? Mix(a, b, 1, 2) : 0xFF000000};
            for (int i = 0; i < 16; i++) out.px[size_t(by + i / 4) * side + bx + i % 4] = colours[picks >> (2 * i) & 3];
        }
    return out;
}

// the picture's circle at another size, with nothing round it
std::vector<uint32_t> Round(const Picture& p, int side) {
    constexpr int kSamples = 8;  // across a pixel
    std::vector<uint32_t> out(size_t(side) * side);
    float step = float(p.side) / float(side * kSamples), middle = float(p.side) / 2;
    auto texel = [&](int x, int y) { return p.px[size_t(std::clamp(y, 0, p.side - 1)) * p.side + std::clamp(x, 0, p.side - 1)]; };
    for (int y = 0; y < side; y++)
        for (int x = 0; x < side; x++) {
            float sum[3] = {}, in = 0;
            for (int i = 0; i < kSamples * kSamples; i++) {
                float u = (float(x * kSamples + i % kSamples) + 0.5f) * step, v = (float(y * kSamples + i / kSamples) + 0.5f) * step;
                if (std::hypot(u - middle, v - middle) > middle - 0.5f) continue;
                in++;
                float fx = std::floor(u - 0.5f), fy = std::floor(v - 0.5f), tx = u - 0.5f - fx, ty = v - 0.5f - fy;
                for (int k = 0; k < 4; k++) {
                    uint32_t t = texel(int(fx) + (k & 1), int(fy) + (k >> 1));
                    float share = (k & 1 ? tx : 1 - tx) * (k >> 1 ? ty : 1 - ty);
                    for (int c = 0; c < 3; c++) sum[c] += share * float(t >> (8 * c) & 0xFF);
                }
            }
            if (!in) continue;
            uint32_t px = uint32_t(in * 255 / (kSamples * kSamples) + 0.5f) << 24;
            for (int c = 0; c < 3; c++) px |= uint32_t(sum[c] / in + 0.5f) << (8 * c);
            out[size_t(y) * side + x] = px;
        }
    return out;
}

HICON MakeIcon(int side) {
    constexpr int kWordsShow = 40;  // the smallest at which the title's words can be read
    const Picture& p = g_save.side && (side < kWordsShow || !g_title.side) ? g_save : g_title;
    if (!p.side || side <= 0) return nullptr;
    std::vector<uint32_t> px = Round(p, side);
    std::vector<uint8_t> mask(size_t((side + 15) / 16 * 2) * side);
    ICONINFO info{TRUE, 0, 0, CreateBitmap(side, side, 1, 1, mask.data()), CreateBitmap(side, side, 1, 32, px.data())};
    HICON icon = CreateIconIndirect(&info);
    DeleteObject(info.hbmMask);
    DeleteObject(info.hbmColor);
    return icon;
}

}  // namespace

void KeepGameIcon(const std::vector<uint8_t>& bytes) {
    Reader xbe{bytes};
    g_title = Unpack(xbe, Section(xbe, "$$XTIMAGE"));
    g_save = Unpack(xbe, Section(xbe, "$$XSIMAGE"));
}

void ShowGameIcon(void* hwnd) {
    for (auto [kind, across] : {std::pair{ICON_BIG, SM_CXICON}, std::pair{ICON_SMALL, SM_CXSMICON}})
        if (HICON icon = MakeIcon(GetSystemMetrics(across))) SendMessageW(static_cast<HWND>(hwnd), WM_SETICON, WPARAM(kind), LPARAM(icon));
}

}  // namespace app
