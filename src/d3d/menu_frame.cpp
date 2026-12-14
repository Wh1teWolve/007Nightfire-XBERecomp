#include "d3d/menu_frame.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>

#include "common/resources.h"
#include "core/log.h"

namespace gpu::sharp {
namespace {

constexpr uint32_t kA8R8G8B8 = 0x06, kP8 = 0x0B;
constexpr uint32_t kWide = 512, kHigh = 256;  // the frame's texture on foot
constexpr uint32_t kTimes = 4;                // the file's picture is that many times as large
constexpr uint32_t kFileWide = kWide * kTimes, kFileHigh = kHigh * kTimes;

// Driving.xbe has the same frame a fifth wider in three sheets side by side, of 256 colours each, where shades show as
// bands and the sheets don't quite meet. The first two have nothing else; the last has icons right of the frame.
struct Sheet {
    uint64_t bytes;  // FNV-1a of them
    uint32_t from;   // texels of the frame left of it
    uint32_t wide;   // of it that are the frame
};
constexpr uint32_t kSide = 256;
constexpr Sheet kSheets[] = {{0xE579BA730AB0163Bull, 0, kSide}, {0x92817F5D23DF53E8ull, kSide, kSide},
                             {0x96C6096C3CB2BF53ull, 2 * kSide, 91}};
constexpr uint64_t kOnFoot = 0x0FF7A050D36DA1E8ull;
// the driving frame's place for one on foot, measured from the pictures: times this, then moved
constexpr float kAcross = 1.2013f, kRight = -6.068f, kDown = 1.0410f, kBelow = -6.250f;

uint64_t Fnv(const std::vector<uint8_t>& bytes) {
    uint64_t h = 0xCBF29CE484222325ull;
    for (uint8_t b : bytes) h = (h ^ b) * 0x100000001B3ull;
    return h;
}

// an uncompressed B8G8R8A8 file of that one size; empty without it
std::vector<uint32_t> ReadFile() {
    constexpr uint32_t kHeader = 32, kMagic = 0x20534444;  // words; "DDS "
    constexpr uint32_t kHeight = 3, kWidth = 4, kBits = 22, kRedMask = 23, kRed = 0xFF0000;
    std::ifstream in(game::Resource("textures/hd/pause-frame.dds"), std::ios::binary);
    std::array<uint32_t, kHeader> head{};
    std::vector<uint32_t> px(size_t(kFileWide) * kFileHigh);
    if (!in.read(reinterpret_cast<char*>(head.data()), sizeof(head))) return {};
    if (head[0] != kMagic || head[kWidth] != kFileWide || head[kHeight] != kFileHigh || head[kBits] != 32 ||
        head[kRedMask] != kRed || !in.read(reinterpret_cast<char*>(px.data()), std::streamsize(px.size() * 4))) {
        LOGE("sharp art: textures\\hd\\pause-frame.dds is not a %ux%u B8G8R8A8 file", kFileWide, kFileHigh);
        return {};
    }
    return px;
}

// between the file's texels, with clear ones' colours left out
uint32_t At(const std::vector<uint32_t>& px, float x, float y) {
    x = std::clamp(x - 0.5f, 0.0f, float(kFileWide - 2)), y = std::clamp(y - 0.5f, 0.0f, float(kFileHigh - 2));
    size_t i = size_t(x), j = size_t(y);
    float u = x - float(i), v = y - float(j), sum[4] = {};
    for (size_t k = 0; k < 4; k++) {
        uint32_t c = px[(j + k / 2) * kFileWide + i + k % 2];
        float part = (k % 2 ? u : 1 - u) * (k / 2 ? v : 1 - v) * float(c >> 24);
        for (int b = 0; b < 3; b++) sum[b] += float(c >> (8 * b) & 0xFF) * part;
        sum[3] += part;
    }
    if (sum[3] <= 0) return 0;
    uint32_t out = uint32_t(std::lround(sum[3])) << 24;
    for (int b = 0; b < 3; b++) out |= uint32_t(std::lround(sum[b] / sum[3])) << (8 * b);
    return out;
}

}  // namespace

bool FrameSize(const TextureDesc& d) { return d.format == kA8R8G8B8 && d.width == kWide && d.height == kHigh; }

bool DrawFrame(const TextureDesc& d, const std::vector<uint8_t>& guest, uint32_t scale, std::vector<uint32_t>& picture) {
    bool foot = FrameSize(d);
    if (!foot && (d.format != kP8 || d.width != kSide || d.height != kSide)) return false;
    uint64_t bytes = Fnv(guest);
    const Sheet* sheet = std::find_if(std::begin(kSheets), std::end(kSheets), [&](const Sheet& s) { return s.bytes == bytes; });
    if (foot ? bytes != kOnFoot : sheet == std::end(kSheets)) return false;
    std::vector<uint32_t> px = ReadFile();
    if (px.empty()) return false;
    uint32_t wide = (foot ? kWide : sheet->wide) * scale;
    for (uint32_t y = 0; y < d.height * scale; y++) {
        for (uint32_t x = 0; x < wide; x++) {
            float u = (float(x) + 0.5f) / float(scale), v = (float(y) + 0.5f) / float(scale);
            if (!foot) u = (u + float(sheet->from) - kRight) / kAcross, v = (v - kBelow) / kDown;
            picture[size_t(y) * d.width * scale + x] = At(px, u * kTimes, v * kTimes);
        }
    }
    LOGR("sharp art: the menus' frame is drawn from pause-frame.dds");
    return true;
}

}  // namespace gpu::sharp
