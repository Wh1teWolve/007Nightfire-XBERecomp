#include "common/save_keep.h"
#include "game/menu_images.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

#include "core/log.h"
#include "game/archive.h"
#include "game/blood_texture.h"

namespace {

constexpr char kMenuFile[] = "07000048.bin";

// a texture in the file: magic, hash, flags, width, height, its kind, and its texels from +0x58
constexpr uint32_t kTextureMagic = 0x0654584B;
constexpr uint32_t kTexels = 0x58;
constexpr uint32_t kPlain = 8;  // 32 bits a texel, BGRA, in the console's swizzled order
constexpr uint32_t kPacked = 0;  // DXT1
constexpr uint32_t kMostSide = 512;

// most are a round picture on a dark square, whose corners are cut off here: the ring's edge, of a side of 128
constexpr float kRound = 61.0f / 128.0f;

constexpr uint32_t kDarkPart = 72;  // of 256

struct Image {
    uint32_t w = 0;  // 0 for those the file has not got
    uint32_t h = 0;
    std::vector<uint32_t> bgra;
    game::KeyPicture shown[2] = {{0, 1, 1, 1, 1}, {0, 1, 1, 1, 1}};  // as it is, and dark
};
std::unordered_map<uint32_t, Image> g_images;
save::Keep g_keep{g_images};

std::vector<uint32_t> Unswizzle(const uint8_t* texels, uint32_t w, uint32_t h) {
    std::vector<uint32_t> bgra(size_t(w) * h);
    for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) {
            std::memcpy(&bgra[size_t(y) * w + x], texels + size_t(game::Swizzled(x, y, w, h)) * 4, 4);
        }
    }
    return bgra;
}

// DXT1's blocks of 4x4 texels: two colours of 5, 6 and 5 bits, and for each texel which of them or between them
std::vector<uint32_t> Unpack(const uint8_t* blocks, uint32_t w, uint32_t h) {
    std::vector<uint32_t> bgra(size_t(w) * h);
    for (uint32_t at = 0; at < w * h / 16; at++) {
        uint16_t ends[2];
        uint32_t picks;
        std::memcpy(ends, blocks + at * 8, 4);
        std::memcpy(&picks, blocks + at * 8 + 4, 4);
        uint32_t colours[4] = {};
        bool four = ends[0] > ends[1];
        for (int c = 0; c < 3; c++) {
            constexpr int kShift[] = {0, 5, 11}, kMost[] = {31, 63, 31};
            uint32_t a = uint32_t((ends[0] >> kShift[c] & kMost[c]) * 255 / kMost[c]);
            uint32_t b = uint32_t((ends[1] >> kShift[c] & kMost[c]) * 255 / kMost[c]);
            uint32_t v[4] = {a, b, four ? (2 * a + b) / 3 : (a + b) / 2, four ? (a + 2 * b) / 3 : 0};
            for (int k = 0; k < 4; k++) colours[k] |= v[k] << (8 * c);
        }
        for (int k = 0; k < (four ? 4 : 3); k++) colours[k] |= 0xFF000000;
        uint32_t left = at % (w / 4) * 4, top = at / (w / 4) * 4;
        for (uint32_t t = 0; t < 16; t++) {
            bgra[size_t(top + t / 4) * w + left + t % 4] = colours[picks >> (2 * t) & 3];
        }
    }
    return bgra;
}

void CutRound(std::vector<uint32_t>& bgra, uint32_t side) {
    float middle = float(side) / 2, radius = kRound * float(side);
    for (uint32_t i = 0; i < side * side; i++) {
        float off = std::hypot(float(i % side) + 0.5f - middle, float(i / side) + 0.5f - middle);
        float inside = std::clamp(radius + 0.5f - off, 0.0f, 1.0f);
        bgra[i] = (bgra[i] & 0xFFFFFF) | uint32_t(inside * 255.0f) << 24;
    }
}

Image Make(const uint8_t* texels, uint32_t kind, uint32_t w, uint32_t h) {
    std::vector<uint32_t> bgra = kind == kPlain ? Unswizzle(texels, w, h) : Unpack(texels, w, h);
    bool opaque = std::ranges::all_of(bgra, [](uint32_t c) { return c >> 24 == 0xFF; });
    if (opaque && w == h) CutRound(bgra, w);
    return {w, h, std::move(bgra)};
}

std::vector<uint32_t> Darkened(std::vector<uint32_t> bgra) {
    for (uint32_t& c : bgra) {
        uint32_t dark = c & 0xFF000000;
        for (int k = 0; k < 24; k += 8) dark |= (c >> k & 0xFF) * kDarkPart / 256 << k;
        c = dark;
    }
    return bgra;
}

}  // namespace

void game::LoadMenuImages(X86Context& ctx, const std::vector<uint32_t>& hashes) {
    std::vector<uint32_t> wanted;
    for (uint32_t hash : hashes) {
        if (g_images.emplace(hash, Image{}).second) wanted.push_back(hash);
    }
    if (wanted.empty()) return;
    ArchiveFile file;
    if (!FindInArchives(kMenuFile, file)) return LOGW("menu images: the menus' file was not found");
    // a texture can go on in the next chunk
    std::vector<uint8_t> bytes;
    size_t at = 0;
    auto take = [&](uint32_t data, uint32_t size) {
        const uint8_t* chunk = &kernel::G<uint8_t>(data);
        bytes.insert(bytes.end(), chunk, chunk + size);
        for (; at + kTexels <= bytes.size(); at += 4) {
            uint32_t head[6];
            std::memcpy(head, bytes.data() + at, sizeof head);
            if (head[0] != kTextureMagic || (head[5] != kPlain && head[5] != kPacked)) continue;
            auto it = std::ranges::find(wanted, head[1]);
            uint32_t w = head[3], h = head[4];
            if (it == wanted.end() || !w || !h || w > kMostSide || h > kMostSide) continue;
            size_t size = head[5] == kPlain ? size_t(w) * h * 4 : size_t(w) * h / 2;
            if (at + kTexels + size > bytes.size()) break;
            g_images[*it] = Make(bytes.data() + at + kTexels, head[5], w, h);
            wanted.erase(it);
        }
        bytes.erase(bytes.begin(), bytes.begin() + ptrdiff_t(at));
        at = 0;
        return wanted.empty();
    };
    UnpackChunks(ctx, file, [](uint32_t) { return true; }, take);
    for (uint32_t hash : wanted) LOGW("menu images: %08X is not in the menus' file", hash);
}

const game::KeyPicture* game::MenuImage(uint32_t hash, bool dark) {
    auto it = g_images.find(hash);
    if (it == g_images.end() || !it->second.w) return nullptr;
    Image& image = it->second;
    KeyPicture& shown = image.shown[dark];
    if (!shown.texture) shown = MakePicture(int(image.w), int(image.h), dark ? Darkened(image.bgra) : image.bgra);
    return shown.texture ? &shown : nullptr;
}

std::optional<game::MenuPixels> game::MenuImagePixels(uint32_t hash) {
    auto it = g_images.find(hash);
    if (it == g_images.end() || !it->second.w) return std::nullopt;
    return MenuPixels{it->second.w, it->second.h, it->second.bgra};
}

std::vector<uint32_t> game::RoundPixels(const std::vector<uint8_t>& dxt, uint32_t side) {
    if (!side || side % 4 || side > kMostSide || dxt.size() < size_t(side) * side / 2) return {};
    std::vector<uint32_t> bgra = Unpack(dxt.data(), side, side);
    CutRound(bgra, side);
    return bgra;
}
