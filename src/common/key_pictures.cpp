#include "common/key_pictures.h"

#include <bit>
#include <unordered_map>
#include <utility>
#include <vector>

#include "kernel/memory.h"
#include "kernel/snapshot.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::W32;

constexpr uint32_t kA8R8G8B8 = 0x06;

uint32_t Swizzled(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    uint32_t out = 0;
    int bit = 0;
    for (uint32_t b = 1; b < w || b < h; b <<= 1) {
        if (b < w) out |= (x & b ? 1u : 0u) << bit++;
        if (b < h) out |= (y & b ? 1u : 0u) << bit++;
    }
    return out;
}

struct Level {
    uint32_t width;
    uint32_t height;
    std::vector<uint32_t> bgra;
    uint32_t At(uint32_t x, uint32_t y) const {
        return bgra[size_t(std::min(y, height - 1)) * width + std::min(x, width - 1)];
    }
};

// half the size, the colours weighed by their alpha
Level Halve(const Level& in) {
    Level out{std::max(in.width / 2, 1u), std::max(in.height / 2, 1u), {}};
    for (uint32_t y = 0; y < out.height; y++) {
        for (uint32_t x = 0; x < out.width; x++) {
            uint32_t sum[4] = {};
            uint32_t plain[4] = {};
            for (uint32_t i = 0; i < 4; i++) {
                uint32_t c = in.At(x * 2 + i % 2, y * 2 + i / 2);
                uint32_t alpha = c >> 24;
                sum[3] += alpha;
                for (int k = 0; k < 3; k++) sum[k] += (c >> (k * 8) & 0xFF) * alpha, plain[k] += c >> (k * 8) & 0xFF;
            }
            uint32_t c = sum[3] / 4 << 24;
            for (int k = 0; k < 3; k++) c |= (sum[3] ? sum[k] / sum[3] : plain[k] / 4) << (k * 8);
            out.bgra.push_back(c);
        }
    }
    return out;
}

// a D3DTexture: Common, Data, Lock, Format, Size
uint32_t MakeTexture(Level level) {
    constexpr uint32_t kOwnedTexture = 0x00040001;  // a texture, one reference
    constexpr uint32_t kTwoDimensions = 0x29;
    constexpr uint32_t kPageSize = 0x1000;
    uint32_t w = level.width;
    uint32_t h = level.height;
    uint32_t levels = uint32_t(std::bit_width(std::max(w, h)));
    uint32_t bytes = 0;
    for (uint32_t l = 0; l < levels; l++) bytes += std::max(w >> l, 1u) * std::max(h >> l, 1u) * 4;
    // past the console's own 64 MB, which a level nearly fills
    uint32_t data = mem::AllocSystem(bytes, kPageSize);
    uint32_t header = data ? mem::AllocSystem(20) : 0;
    if (!header) return 0;
    mem::LeaveOutOfSaves(data);  // only our drawing reads the texels
    uint32_t log_w = uint32_t(std::bit_width(w)) - 1;
    uint32_t log_h = uint32_t(std::bit_width(h)) - 1;
    W32(header, kOwnedTexture);
    W32(header + 4, mem::PhysicalFromVirtual(data));
    W32(header + 8, 0);
    W32(header + 12, kA8R8G8B8 << 8 | kTwoDimensions | levels << 16 | log_w << 20 | log_h << 24);
    W32(header + 16, 0);
    for (uint32_t l = 0; l < levels; l++) {
        if (l) level = Halve(level);
        for (uint32_t y = 0; y < level.height; y++) {
            for (uint32_t x = 0; x < level.width; x++) {
                W32(data + Swizzled(x, y, level.width, level.height) * 4, level.At(x, y));
            }
        }
        data += level.width * level.height * 4;
    }
    return header;
}

game::KeyPicture Make(const std::string& key) {
    gpu::key_art::Image image = gpu::key_art::Draw(key);
    uint32_t w = std::bit_ceil(uint32_t(image.width));
    uint32_t h = std::bit_ceil(uint32_t(image.height));
    uint32_t clear = image.bgra[0] & 0xFFFFFF;
    Level level{w, h, std::vector<uint32_t>(size_t(w) * h, clear)};
    for (int y = 0; y < image.height; y++) {
        for (int x = 0; x < image.width; x++) {
            level.bgra[size_t(y) * w + size_t(x)] = image.bgra[size_t(y) * size_t(image.width) + size_t(x)];
        }
    }
    return {MakeTexture(std::move(level)), image.width, image.height, int(w), int(h)};
}

}  // namespace

game::KeyPicture game::MakePicture(int width, int height, std::vector<uint32_t> bgra) {
    Level level{uint32_t(width), uint32_t(height), std::move(bgra)};
    return {MakeTexture(std::move(level)), width, height, width, height};
}

const game::KeyPicture& game::KeyPictureOf(const std::string& key) {
    static std::unordered_map<std::string, KeyPicture> pictures;
    auto it = pictures.find(key);
    if (it == pictures.end()) it = pictures.emplace(key, Make(key)).first;
    return it->second;
}
