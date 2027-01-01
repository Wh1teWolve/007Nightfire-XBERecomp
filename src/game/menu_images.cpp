#include "common/save_keep.h"
#include "game/menu_images.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

#include "common/achievements.h"
#include "core/log.h"
#include "game/archive.h"
#include "game/blood_texture.h"
#include "game/bomb_badge.h"
#include "game/xray.h"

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

// The bomb over the empty ring, as the Dossier's gadgets are over theirs. The ring has a small sign at the lower left, which
// the medals' wide numbers leave less to see of: the lower right is there instead, turned round.
void MakeBombBadge() {
    const auto ring = g_images.find(game::kRing);
    if (ring == g_images.end() || !ring->second.w) return;
    Image made{ring->second.w, ring->second.h, ring->second.bgra};
    constexpr float kWithinRim = 0.43f;  // of its side, from the middle
    for (uint32_t i = 0; i < made.w * made.h; i++) {
        const uint32_t x = i % made.w * bomb_badge::kSide / made.w, y = i / made.w * bomb_badge::kSide / made.h;
        const uint32_t over = bomb_badge::kColours[y * bomb_badge::kSide + x], part = over >> 24;
        const float right = (float(i % made.w) + 0.5f) / float(made.w) - 0.5f, down = (float(i / made.w) + 0.5f) / float(made.h) - 0.5f;
        const bool sign = right < 0 && down > 0 && std::hypot(right, down) < kWithinRim;
        const uint32_t under = ring->second.bgra[sign ? i / made.w * made.w + made.w - 1 - i % made.w : i];
        uint32_t mixed = under & 0xFF000000;
        for (int k = 0; k < 24; k += 8) mixed |= ((over >> k & 0xFF) * part + (under >> k & 0xFF) * (255 - part)) / 255 << k;
        made.bgra[i] = mixed;
    }
    g_images[game::kBombBadge] = std::move(made);
}

}  // namespace

void game::LoadMenuImages(X86Context& ctx, const std::vector<uint32_t>& hashes) {
    std::vector<uint32_t> wanted;
    const bool bomb = std::ranges::find(hashes, kBombBadge) != hashes.end() && !g_images.contains(kBombBadge);
    if (bomb && g_images.emplace(kRing, Image{}).second) wanted.push_back(kRing);
    const struct Last {
        bool made;
        ~Last() { if (made) MakeBombBadge(); }
    } last{bomb};
    for (uint32_t hash : hashes) {
        if (hash == kBombBadge) continue;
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

namespace {

// null without either of the two
Image* Ringed(uint32_t hash, float part) {
    static std::unordered_map<uint32_t, Image> ringed;
    auto it = ringed.find(hash);
    if (it == ringed.end()) {
        auto ring = g_images.find(game::kRing), inner = g_images.find(hash);
        if (ring == g_images.end() || !ring->second.w || inner == g_images.end() || !inner->second.w) return nullptr;
        const Image& r = ring->second;
        const Image& in = inner->second;
        Image made{r.w, r.h, r.bgra};
        // set in the middle, its width the part of the ring's, as tall as that keeps it; nearest of four, weighed
        float wide = float(r.w) * part, high = wide * float(in.h) / float(in.w);
        float left = (float(r.w) - wide) / 2, top = (float(r.h) - high) / 2;
        for (uint32_t y = 0; y < r.h; y++) {
            for (uint32_t x = 0; x < r.w; x++) {
                float u = (float(x) + 0.5f - left) / wide * float(in.w) - 0.5f, v = (float(y) + 0.5f - top) / high * float(in.h) - 0.5f;
                if (u < -0.5f || v < -0.5f || u > float(in.w) - 0.5f || v > float(in.h) - 0.5f) continue;
                int x0 = std::clamp(int(std::floor(u)), 0, int(in.w) - 1), y0 = std::clamp(int(std::floor(v)), 0, int(in.h) - 1);
                int x1 = std::min(x0 + 1, int(in.w) - 1), y1 = std::min(y0 + 1, int(in.h) - 1);
                float fx = std::clamp(u - float(x0), 0.0f, 1.0f), fy = std::clamp(v - float(y0), 0.0f, 1.0f);
                float sum[4] = {};
                auto add = [&](int px, int py, float weight) {
                    uint32_t c = in.bgra[size_t(py) * in.w + uint32_t(px)];
                    float a = float(c >> 24) / 255.0f * weight;
                    for (int k = 0; k < 3; k++) sum[k] += float(c >> (8 * k) & 0xFF) * a;
                    sum[3] += a;
                };
                add(x0, y0, (1 - fx) * (1 - fy));
                add(x1, y0, fx * (1 - fy));
                add(x0, y1, (1 - fx) * fy);
                add(x1, y1, fx * fy);
                if (sum[3] <= 0) continue;
                uint32_t& out = made.bgra[size_t(y) * r.w + x];
                uint32_t blended = out & 0xFF000000;
                for (int k = 0; k < 3; k++) {
                    float over = sum[k] / sum[3], under = float(out >> (8 * k) & 0xFF);
                    blended |= uint32_t(std::lround(over * sum[3] + under * (1 - sum[3]))) << (8 * k);
                }
                out = blended;
            }
        }
        it = ringed.emplace(hash, std::move(made)).first;
    }
    return &it->second;
}

}  // namespace

const game::KeyPicture* game::RingedMenuImage(uint32_t hash, float part, bool dark) {
    Image* image = Ringed(hash, part);
    if (!image) return MenuImage(hash, dark);
    KeyPicture& shown = image->shown[dark];
    if (!shown.texture) shown = MakePicture(int(image->w), int(image->h), dark ? Darkened(image->bgra) : image->bgra);
    return shown.texture ? &shown : nullptr;
}

std::optional<game::MenuPixels> game::RingedImagePixels(uint32_t hash, float part) {
    const Image* image = Ringed(hash, part);
    if (!image) return MenuImagePixels(hash);
    return MenuPixels{image->w, image->h, image->bgra};
}

std::optional<game::MenuPixels> game::MenuImagePixels(uint32_t hash) {
    auto it = g_images.find(hash);
    if (it == g_images.end() || !it->second.w) return std::nullopt;
    return MenuPixels{it->second.w, it->second.h, it->second.bgra};
}

std::vector<uint32_t> game::RoundPixels(const char* name, uint32_t& side) {
    uint32_t height = 0;
    std::vector<uint32_t> bgra = ReadXrayPixels(name, side, height);
    if (bgra.empty()) {
        XrayPicture read = ReadXrayPicture(name);
        side = read.width, height = read.height;
        if (read.plain || !side || side % 4 || side > kMostSide || side != height || read.dxt.size() < size_t(side) * side / 2) return {};
        bgra = Unpack(read.dxt.data(), side, side);
    }
    if (side != height || side > kMostSide) return {};
    CutRound(bgra, side);
    return bgra;
}

std::optional<std::vector<uint32_t>> game::MedalBadgePixels(int medal, int side, bool dark) {
    // the rim's colour, and the 007's rows within its 256 x 128
    constexpr float kRims[4][3] = {{0.78f, 0.52f, 0.28f}, {0.80f, 0.81f, 0.83f}, {0.94f, 0.78f, 0.35f}, {0.72f, 0.82f, 0.88f}};
    constexpr int kLogoTop = 22, kLogoBottom = 105;
    auto it = g_images.find(kMedalImages[std::clamp(medal, 0, 3)]);
    if (medal < 0 || medal > 3 || side < 8 || it == g_images.end() || !it->second.w) return std::nullopt;
    const Image& logo = it->second;
    std::vector<uint32_t> out(size_t(side) * size_t(side), 0);
    float c = side / 2.0f, r = side * 0.48f, rim = side * 0.075f;
    // the 007 across 80% of the disc, its texels averaged down into each of ours
    float wide = side * 0.80f, scale = float(logo.w) / wide, high = float(kLogoBottom - kLogoTop) / scale;
    float left = c - wide / 2, top = c - high / 2;
    const float* tint = kRims[medal];
    for (int y = 0; y < side; y++) {
        for (int x = 0; x < side; x++) {
            float d = std::hypot(x + 0.5f - c, y + 0.5f - c);
            float in = std::clamp(r - d + 0.5f, 0.0f, 1.0f);
            if (in <= 0) continue;
            float t = (y + 0.5f) / side;
            float col[3] = {0.11f - 0.05f * t, 0.05f - 0.025f * t, 0.025f - 0.012f * t};
            float edge = std::clamp(d - (r - rim) + 0.5f, 0.0f, 1.0f);  // the ring, lit from above
            for (int k = 0; k < 3; k++) col[k] += (tint[k] * (1.15f - 0.45f * t) - col[k]) * edge;
            float u0 = (x - left) * scale, v0 = (y - top) * scale + kLogoTop;
            if (u0 > -scale && u0 < logo.w && v0 > kLogoTop - scale && v0 < kLogoBottom) {
                float sum[4] = {};
                int n = 0;
                for (int v = int(std::floor(v0)); v < int(std::ceil(v0 + scale)); v++)
                    for (int u = int(std::floor(u0)); u < int(std::ceil(u0 + scale)); u++, n++) {
                        if (u < 0 || v < kLogoTop || u >= int(logo.w) || v >= kLogoBottom) continue;
                        uint32_t p = logo.bgra[size_t(v) * logo.w + size_t(u)];
                        float a = float(p >> 24) / 255;
                        for (int k = 0; k < 3; k++) sum[k] += float(p >> (16 - 8 * k) & 0xFF) / 255 * a;
                        sum[3] += a;
                    }
                if (n && sum[3] > 0) {
                    float a = sum[3] / float(n);
                    for (int k = 0; k < 3; k++) col[k] += (sum[k] / sum[3] - col[k]) * a;
                }
            }
            float k = dark ? 0.35f : 1.0f;
            auto ch = [&](float v) { return uint32_t(std::clamp(v * k, 0.0f, 1.0f) * 255 + 0.5f); };
            out[size_t(y) * size_t(side) + size_t(x)] = uint32_t(in * 255 + 0.5f) << 24 | ch(col[0]) << 16 | ch(col[1]) << 8 | ch(col[2]);
        }
    }
    return out;
}

const game::KeyPicture* game::MedalBadge(int medal, bool dark) {
    constexpr int kSide = 128;
    static KeyPicture made[4][2] = {};
    if (medal < 0 || medal > 3) return nullptr;
    KeyPicture& shown = made[medal][dark];
    if (!shown.texture) {
        auto pixels = MedalBadgePixels(medal, kSide, dark);
        if (!pixels) return nullptr;
        shown = MakePicture(kSide, kSide, std::move(*pixels));
    }
    return shown.texture ? &shown : nullptr;
}
