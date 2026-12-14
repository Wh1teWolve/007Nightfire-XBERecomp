#include "d3d/sharp_art.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <span>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "app/app.h"
#include "common/options.h"
#include "core/log.h"
#include "d3d/button_art.h"
#include "d3d/icon_art.h"
#include "d3d/menu_font.h"
#include "d3d/menu_frame.h"
#include "gpu/shaders.h"

namespace gpu::sharp {

namespace {

using texturedumper::Image;
using texturedumper::Lookup;

constexpr uint32_t kLinA8 = 0x1F;  // D3DFMT_LIN_A8, Driving.xbe's fonts
constexpr uint32_t kA8R8G8B8 = 0x06;
constexpr uint32_t kFontWidth = 512;  // default.xbe's font
constexpr uint32_t kFontHeight = 64;
constexpr uint32_t kZAlways = 0x207;
constexpr uint32_t kSmallest = 8;
constexpr uint32_t kLargest = 512;
constexpr uint64_t kStillFrames = 4;  // a texture rewritten every frame, as a film's, gets no copy
constexpr uint32_t kFontScale = 8;
constexpr uint32_t kPictureScale = 4;
constexpr uint32_t kSmallScale = 8;  // of pictures up to kSmallSide
constexpr uint32_t kSmallSide = 128;
constexpr uint32_t kLargeScale = 2;  // of pictures past kLargeSide
constexpr uint32_t kLargeSide = 256;
constexpr size_t kBudget = size_t(512) << 20;  // the copies' bytes, each kept for the run
constexpr uint64_t kSalt = 0x5A4155A7C0B1E57ull;  // apart from the texture pack's keys
constexpr float kFirmness = 2.2f;  // a font's edge: its slope around half covered, times this

struct Job {
    uint64_t key;
    TextureDesc d;
    std::vector<uint8_t> bytes;
    std::vector<uint32_t> palette;  // 256 colours, or none
    bool enlarge;
    bool buttons;
    bool menus;
};
std::atomic<bool> g_menus;

struct Work {
    std::once_flag started;
    std::mutex lock;
    std::condition_variable wake;
    std::deque<Job> jobs;
    std::unordered_map<uint64_t, std::optional<Image>> made;  // by key; empty while its job waits or runs
    size_t used = 0;
};
Work g;

// Pictures in B8G8R8A8, rows tightly packed

struct Picture {
    uint32_t w = 0;
    uint32_t h = 0;
    std::vector<uint32_t> px;
};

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

bool Decode(const Job& job, Picture& p) {
    const FormatInfo& fi = Format(job.d.format);
    std::vector<uint8_t> px;
    uint32_t pitch = 0;
    DecodeLevel(job.d, 0, 0, job.bytes.data(), job.palette.empty() ? nullptr : job.palette.data(), px, pitch);
    p.w = job.d.width;
    p.h = job.d.height;
    p.px.assign(size_t(p.w) * p.h, 0);
    if (fi.compressed) {
        DecodeBlocks(fi.host, px, pitch, p);
        return true;
    }
    if (pitch < p.w * 4 || px.size() < size_t(pitch) * p.h) return false;
    for (uint32_t y = 0; y < p.h; y++) std::memcpy(&p.px[size_t(y) * p.w], &px[size_t(y) * pitch], size_t(p.w) * 4);
    return true;
}

// Enlarging

constexpr int kTaps = 4;

// the taps for each output pixel of a side
struct Taps {
    int first;
    float weight[kTaps];
};
enum class Curve { Straight, CatmullRom };
std::vector<Taps> SideTaps(uint32_t size, uint32_t scale, Curve curve) {
    std::vector<Taps> out(size_t(size) * scale);
    for (size_t i = 0; i < out.size(); i++) {
        float at = (float(i) + 0.5f) / float(scale) - 0.5f;
        float whole = std::floor(at);
        float t = at - whole;
        if (curve == Curve::Straight) {
            out[i] = {int(whole) - 1, {0, 1 - t, t, 0}};
            continue;
        }
        float t2 = t * t;
        float t3 = t2 * t;
        out[i] = {int(whole) - 1,
                  {-0.5f * t3 + t2 - 0.5f * t, 1.5f * t3 - 2.5f * t2 + 1, -1.5f * t3 + 2 * t2 + 0.5f * t,
                   0.5f * t3 - 0.5f * t2}};
    }
    return out;
}

// a picture as premultiplied floats, B G R A then the plain B G R of clear texels
constexpr int kChannels = 7;
using Texel = std::array<float, kChannels>;

std::vector<Texel> Floats(const Picture& p) {
    std::vector<Texel> out(p.px.size());
    for (size_t i = 0; i < out.size(); i++) {
        float a = float(p.px[i] >> 24) / 255.0f;
        for (int c = 0; c < 3; c++) {
            float v = float(p.px[i] >> (8 * c) & 0xFF);
            out[i][size_t(c)] = v * a;
            out[i][size_t(c) + 4] = v;
        }
        out[i][3] = a;
    }
    return out;
}

Texel Blend(const Texel* const (&from)[kTaps], const float (&weight)[kTaps]) {
    Texel out{};
    for (int t = 0; t < kTaps; t++) {
        for (size_t c = 0; c < kChannels; c++) out[c] += (*from[t])[c] * weight[t];
    }
    return out;
}

uint32_t Pack(const Texel& t, float firmness) {
    constexpr float kClear = 1e-3f;
    uint32_t out = 0;
    for (int c = 0; c < 3; c++) {
        // the colour where it shows, so clear texels lend none of theirs
        float v = t[3] > kClear ? t[size_t(c)] / t[3] : t[size_t(c) + 4];
        out |= uint32_t(std::clamp(v, 0.0f, 255.0f) + 0.5f) << (8 * c);
    }
    float a = std::clamp((t[3] - 0.5f) * firmness + 0.5f, 0.0f, 1.0f);
    return out | uint32_t(a * 255 + 0.5f) << 24;
}

std::vector<Texel> Resample(const std::vector<Texel>& in, uint32_t w, uint32_t h, uint32_t scale, Curve curve) {
    std::vector<Taps> across = SideTaps(w, scale, curve);
    std::vector<Taps> down = SideTaps(h, scale, curve);
    auto clamped = [](int i, uint32_t size) { return size_t(std::clamp(i, 0, int(size) - 1)); };
    // the rows first, then the columns
    std::vector<Texel> wide(across.size() * h);
    for (size_t y = 0; y < h; y++) {
        for (size_t x = 0; x < across.size(); x++) {
            const Texel* from[kTaps];
            for (int t = 0; t < kTaps; t++) from[t] = &in[y * w + clamped(across[x].first + t, w)];
            wide[y * across.size() + x] = Blend(from, across[x].weight);
        }
    }
    std::vector<Texel> out(across.size() * down.size());
    for (size_t y = 0; y < down.size(); y++) {
        for (size_t x = 0; x < across.size(); x++) {
            const Texel* from[kTaps];
            for (int t = 0; t < kTaps; t++) from[t] = &wide[clamped(down[y].first + t, h) * across.size() + x];
            out[y * across.size() + x] = Blend(from, down[y].weight);
        }
    }
    return out;
}

// how much a texel stands out, 0 to 382: its brightness and half of how solid it is
float Weight(const Texel& t) { return 0.2f * t[0] + 0.45f * t[1] + 0.35f * t[2] + 127.5f * t[3]; }

// The two sides of the edge through each texel, and how much of an edge it is: all the way where one step between two
// texels makes most of the difference around, none where the picture fades, as a glow's.
struct Sides {
    std::vector<Texel> high, low;  // the colours; high's fifth is the edge's share
};
Sides FindSides(const std::vector<Texel>& in, int w, int h) {
    constexpr int kHard = 4;
    std::vector<float> weight(in.size());
    for (size_t i = 0; i < in.size(); i++) weight[i] = Weight(in[i]);
    auto at = [w, h](int x, int y) { return size_t(std::clamp(y, 0, h - 1)) * size_t(w) + size_t(std::clamp(x, 0, w - 1)); };
    Sides out{in, in};
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            size_t self = at(x, y), high = self, low = self;
            float step = 0;
            for (auto [dx, dy] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}}) {
                size_t i = at(x + dx, y + dy);
                step = std::max(step, std::fabs(weight[i] - weight[self]));
                if (weight[i] > weight[high]) high = i;
                if (weight[i] < weight[low]) low = i;
            }
            float most = weight[high], least = weight[low];
            for (int dy = -2; dy <= 2; dy++) {
                for (int dx = -2; dx <= 2; dx++) {
                    if (std::abs(dx) + std::abs(dy) > 3) continue;
                    most = std::max(most, weight[at(x + dx, y + dy)]);
                    least = std::min(least, weight[at(x + dx, y + dy)]);
                }
            }
            float range = most - least;
            out.high[self] = in[high];
            out.low[self] = in[low];
            out.high[self][kHard] = std::clamp((step / std::max(range, 1.0f) - 0.35f) / 0.25f, 0.0f, 1.0f) *
                                    std::clamp((range - 8) / 16, 0.0f, 1.0f);
        }
    }
    return out;
}

// a blur of `sigma` pixels, across and down
void Smooth(std::vector<float>& v, int w, int h, float sigma) {
    int reach = std::max(1, int(sigma * 2.5f + 0.5f));
    std::vector<float> share(size_t(reach) * 2 + 1);
    float sum = 0;
    for (int i = -reach; i <= reach; i++) sum += share[size_t(i + reach)] = std::exp(-float(i * i) / (2 * sigma * sigma));
    for (float& s : share) s /= sum;
    std::vector<float> from;
    for (bool down : {false, true}) {
        from = v;
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                float total = 0;
                for (int i = -reach; i <= reach; i++) {
                    int fx = down ? x : std::clamp(x + i, 0, w - 1), fy = down ? std::clamp(y + i, 0, h - 1) : y;
                    total += share[size_t(i + reach)] * from[size_t(fy) * size_t(w) + size_t(fx)];
                }
                v[size_t(y) * size_t(w) + size_t(x)] = total;
            }
        }
    }
}

// a font: one colour, so its outline alone is cut firm
Picture EnlargeFont(const Picture& p, uint32_t scale) {
    std::vector<Texel> soft = Resample(Floats(p), p.w, p.h, scale, Curve::CatmullRom);
    Picture out{p.w * scale, p.h * scale, {}};
    out.px.resize(soft.size());
    for (size_t i = 0; i < soft.size(); i++) out.px[i] = Pack(soft[i], kFirmness);
    return out;
}

// any other picture: its edges, in colour or in alpha, cut firm between their two sides, the rest smooth
Picture Enlarge(const Picture& p, uint32_t scale) {
    constexpr float kStairs = 0.4f;  // the blur that takes the texels' stairs off a slanted edge, in texels
    std::vector<Texel> in = Floats(p);
    Sides sides = FindSides(in, int(p.w), int(p.h));
    std::vector<Texel> soft = Resample(in, p.w, p.h, scale, Curve::CatmullRom);
    std::vector<Texel> high = Resample(sides.high, p.w, p.h, scale, Curve::Straight);
    std::vector<Texel> low = Resample(sides.low, p.w, p.h, scale, Curve::Straight);
    Picture out{p.w * scale, p.h * scale, {}};
    out.px.resize(soft.size());
    float slope = float(scale) / 2;
    auto firm = [slope](float v) { return std::clamp((v - 0.5f) * slope + 0.5f, 0.0f, 1.0f); };
    std::vector<float> side(soft.size());  // 0 low to 1 high
    for (size_t i = 0; i < side.size(); i++) {
        float least = Weight(low[i]);
        side[i] = firm(std::clamp((Weight(soft[i]) - least) / std::max(Weight(high[i]) - least, 1.0f), 0.0f, 1.0f));
    }
    Smooth(side, int(out.w), int(out.h), kStairs * float(scale));
    for (size_t i = 0; i < side.size(); i++) {
        float edge = high[i][4], s = firm(side[i]);
        Texel t = soft[i];
        for (size_t c = 0; c < 4; c++) t[c] += (low[i][c] + (high[i][c] - low[i][c]) * s - t[c]) * edge;
        out.px[i] = Pack(t, 1.0f);
    }
    return out;
}

uint64_t Fnv1a(std::span<const uint8_t> bytes) {
    uint64_t hash = 0xCBF29CE484222325ull;
    for (uint8_t b : bytes) hash = (hash ^ b) * 0x100000001B3ull;
    return hash;
}

// The sheet with the health wheel, on foot. Its shaded blades stay the game's own, only its circles are drawn anew.
bool WheelSheet(const Job& job) {
    constexpr uint32_t kSide = 256;
    constexpr uint64_t kBytes = 0x9E757989A817FDEEull;
    return job.d.format == kA8R8G8B8 && job.d.width == kSide && job.d.height == kSide && Fnv1a(job.bytes) == kBytes;
}

// The sheet of the magazines' rounds, rows of them a few texels high: cut firm they turn into odd shapes, so they stay
// the game's own. The P90's copy of it (game::ShowPcGunRounds) differs below the part compared.
bool AmmoSheet(const Job& job) {
    constexpr uint32_t kDxt1 = 0x0C, kWidth = 64, kHeight = 256;
    constexpr size_t kCompared = kWidth * 144 / 2;
    constexpr uint64_t kBytes = 0x9782F4B0DB7CA334ull;
    return job.d.format == kDxt1 && job.d.width == kWidth && job.d.height == kHeight &&
           job.bytes.size() >= kCompared && Fnv1a(std::span(job.bytes).first(kCompared)) == kBytes;
}

// a part of a sheet, in texels
struct Part {
    uint32_t x, y, w, h;
};

// a part that isn't enlarged: drawn over out as the game shows its own texels, each channel straight from one to the next
void Keep(const Picture& p, const Part& part, uint32_t scale, Picture& out) {
    auto place = [&](uint32_t at, uint32_t size) {
        return std::clamp((float(at) + 0.5f) / float(scale) - 0.5f, 0.0f, float(size - 1));
    };
    for (uint32_t y = part.y * scale; y < (part.y + part.h) * scale; y++) {
        float v = place(y, p.h);
        uint32_t y0 = uint32_t(v), y1 = std::min(y0 + 1, p.h - 1);
        for (uint32_t x = part.x * scale; x < (part.x + part.w) * scale; x++) {
            float u = place(x, p.w);
            uint32_t x0 = uint32_t(u), x1 = std::min(x0 + 1, p.w - 1);
            uint32_t mixed = 0;
            for (uint32_t shift = 0; shift < 32; shift += 8) {
                auto texel = [&](uint32_t tx, uint32_t ty) { return float(p.px[size_t(ty) * p.w + tx] >> shift & 0xFF); };
                float top = std::lerp(texel(x0, y0), texel(x1, y0), u - float(x0));
                float bottom = std::lerp(texel(x0, y1), texel(x1, y1), u - float(x0));
                mixed |= uint32_t(std::lround(std::lerp(top, bottom, v - float(y0)))) << shift;
            }
            out.px[size_t(y) * out.w + x] = mixed;
        }
    }
}

// The wheel's parts, where the HUD puts them (its slot 1) and where they lie on the sheet, in pixels of 640x480.
struct WheelPart {
    float x, y;      // on the screen
    uint32_t u, v;   // on the sheet
    uint32_t w, h;
};
constexpr WheelPart kBlades[] = {{76, 350, 101, 59, 35, 49}, {54, 356, 96, 3, 37, 51},  {55, 383, 47, 218, 51, 38},
                                 {67, 394, 49, 176, 47, 42}, {101, 384, 48, 125, 33, 51}, {98, 375, 47, 84, 42, 39},
                                 {86, 353, 46, 49, 50, 30}};
// two of them share the row at 105, where the end of one would show beside the other: it stays empty
constexpr WheelPart kGoldBlades[] = {{76, 357, 47, 2, 29, 43},  {61, 363, 2, 173, 30, 44}, {62, 391, 1, 142, 45, 29},
                                     {76, 395, 1, 106, 38, 33}, {107, 384, 0, 63, 23, 42}, {97, 375, 1, 30, 36, 32},
                                     {85, 357, 1, 1, 43, 27}};
constexpr WheelPart kGoldDisc = {82, 375, 5, 219, 32, 32};
constexpr WheelPart kRing = {54, 349, 102, 113, 85, 86};
constexpr float kRingShownWide = 87;  // the HUD draws it wider than it is
// all its circles have one middle, the ring's
constexpr float kWheelX = 97.37f, kWheelY = 392.0f;

// the wheel's sheet has one more row of rounds, at its right side; the sheet is empty left of them
constexpr Part kRounds = {215, 0, 41, 256};

// draws the wheel's parts over out: the game's own texels, neither cut firm nor smoothed, inside true circles
void DrawWheel(const Picture& p, uint32_t scale, Picture& out) {
    // the parts are left of the bullets and the bar
    auto wheel = [](uint32_t x, uint32_t y) { return x < 188 && (x < 184 || y >= 112); };
    // how covered a pixel is at the outline; the golden parts reach a little further, so that no gap shows between them
    constexpr float kCut = 0.5f, kGoldenCut = 0.35f;
    constexpr float kSolid = 0.95f, kSlope = 0.9f;

    // the colours of solid texels alone, spread out past the outline: those on it are mixed with the sheet's ground
    size_t count = p.px.size();
    int w = int(p.w), h = int(p.h);
    std::vector<float> colour[3], there(count);
    for (std::vector<float>& c : colour) c.assign(count, 0);
    for (size_t i = 0; i < count; i++) {
        if (float(p.px[i] >> 24) / 255 <= kSolid) continue;
        there[i] = 1;
        for (int c = 0; c < 3; c++) colour[c][i] = float(p.px[i] >> (8 * c) & 0xFF);
    }
    for (float sigma : {0.6f, 1.2f, 2.5f}) {
        constexpr float kAny = 1e-3f;
        std::vector<float> around = there, from[3] = {colour[0], colour[1], colour[2]};
        Smooth(around, w, h, sigma);
        for (std::vector<float>& f : from) Smooth(f, w, h, sigma);
        for (size_t i = 0; i < count; i++) {
            if (there[i] > 0 || around[i] < kAny) continue;
            there[i] = 1;
            for (int c = 0; c < 3; c++) colour[c][i] = from[c][i] / around[i];
        }
    }

    std::vector<Texel> in(count);
    for (size_t i = 0; i < count; i++) in[i] = {colour[0][i], colour[1][i], colour[2][i], float(p.px[i] >> 24) / 255};
    std::vector<Texel> large = Resample(in, p.w, p.h, scale, Curve::Straight);
    // and the colours as they are, which draw thin lines between the golden blades
    for (size_t i = 0; i < count; i++) {
        for (int c = 0; c < 3; c++) in[i][size_t(c)] = float(p.px[i] >> (8 * c) & 0xFF);
    }
    std::vector<Texel> plain = Resample(in, p.w, p.h, scale, Curve::Straight);
    std::vector<float> channel[7];  // colours, how solid, the plain colours
    for (size_t c = 0; c < std::size(channel); c++) {
        channel[c].resize(large.size());
        for (size_t i = 0; i < large.size(); i++) channel[c][i] = c < 4 ? large[i][c] : plain[i][c - 4];
    }
    // at a place on the sheet, between the pixels
    auto at = [&](size_t c, float u, float v) {
        float x = std::clamp(u * float(scale) - 0.5f, 0.0f, float(out.w) - 1.001f);
        float y = std::clamp(v * float(scale) - 0.5f, 0.0f, float(out.h) - 1.001f);
        size_t i = size_t(y) * out.w + size_t(x);
        float fx = x - std::floor(x), fy = y - std::floor(y);
        const std::vector<float>& f = channel[c];
        return std::lerp(std::lerp(f[i], f[i + 1], fx), std::lerp(f[i + out.w], f[i + out.w + 1], fx), fy);
    };
    auto covered = [&](const WheelPart& part, float x, float y) {
        float u = x - part.x, v = y - part.y;
        bool inside = u >= 0 && v >= 0 && u < float(part.w) && v < float(part.h);
        return inside ? at(3, float(part.u) + u, float(part.v) + v) : 0.0f;
    };
    auto put = [&](uint32_t x, uint32_t y, float u, float v, float a, float own = 0) {
        float c[3];
        for (size_t i = 0; i < 3; i++) c[i] = std::lerp(at(i, u, v), at(4 + i, u, v), own);
        out.px[size_t(y) * out.w + x] = Pack({c[0] * a, c[1] * a, c[2] * a, a, c[0], c[1], c[2]}, 1.0f);
    };
    // how much of a pixel is on the inner side of an edge, by its distance in texels
    auto edge = [&](float inside) { return std::clamp(inside * float(scale) + 0.5f, 0.0f, 1.0f); };

    for (uint32_t y = 0; y < out.h; y++) {
        for (uint32_t x = 0; x < out.w; x++) {
            if (wheel(x / scale, y / scale)) put(x, y, (float(x) + 0.5f) / float(scale), (float(y) + 0.5f) / float(scale), 0);
        }
    }

    // Seven blades lie round the hole. Their ends on the sheet are a texel or so off the circles they are meant for, so
    // each direction is stretched to bring them a little past these, and the circles cut them.
    auto blades = [&](std::span<const WheelPart> parts, float cut, float hole, float rim) {
        constexpr size_t kDirections = 720;
        constexpr float kPast = 0.3f, kReach = 6.0f;  // the stretch ends that far from the circles
        constexpr float kStep = 0.05f, kFarthest = 46, kTau = 6.2831853f;
        std::array<float, kDirections> first, last;
        for (size_t d = 0; d < kDirections; d++) {
            float angle = float(d) * kTau / float(kDirections), dx = std::cos(angle), dy = std::sin(angle);
            auto drawn = [&](float r) {
                return std::any_of(parts.begin(), parts.end(), [&](const WheelPart& part) {
                    return covered(part, kWheelX + dx * r, kWheelY + dy * r) > cut;
                });
            };
            first[d] = hole - 3;
            while (first[d] < hole + 3 && !drawn(first[d])) first[d] += kStep;
            last[d] = std::min(rim + 4, kFarthest);
            while (last[d] > rim - 4 && !drawn(last[d])) last[d] -= kStep;
        }
        for (const WheelPart& part : parts) {
            for (uint32_t y = part.v * scale; y < (part.v + part.h) * scale; y++) {
                for (uint32_t x = part.u * scale; x < (part.u + part.w) * scale; x++) {
                    float dx = (float(x) + 0.5f) / float(scale) - float(part.u) + part.x - kWheelX;
                    float dy = (float(y) + 0.5f) / float(scale) - float(part.v) + part.y - kWheelY;
                    float r = std::hypot(dx, dy);
                    if (r < hole - 1 || r > rim + 1) continue;
                    float turn = std::atan2(dy, dx) / kTau * float(kDirections) + float(kDirections);
                    size_t d = size_t(turn);
                    float between = turn - float(d);
                    auto end = [&](const std::array<float, kDirections>& ends) {
                        return std::lerp(ends[d % kDirections], ends[(d + 1) % kDirections], between);
                    };
                    float from = r;
                    if (float start = hole - kPast; r < hole + kReach) {
                        from = std::lerp(end(first), hole + kReach, (r - start) / (kReach + kPast));
                    } else if (float stop = rim + kPast; r > rim - kReach) {
                        from = std::lerp(end(last), rim - kReach, (stop - r) / (kReach + kPast));
                    }
                    float sx = kWheelX + dx * from / r, sy = kWheelY + dy * from / r;
                    // next to a circle its edge alone counts, elsewhere the texels are the game's own
                    constexpr float kNear = 1, kFading = 1.5f;
                    float shown = covered(part, sx, sy);
                    float firm = std::clamp((shown - cut) * float(scale) * kSlope + 0.5f, 0.0f, 1.0f);
                    float own = std::clamp((std::min(r - hole, rim - r) - kNear) / kFading, 0.0f, 1.0f);
                    float a = std::lerp(firm, shown, own);
                    put(x, y, sx - part.x + float(part.u), sy - part.y + float(part.v),
                        a * edge(r - hole) * edge(rim - r), own);
                }
            }
        }
    };
    constexpr float kRingInner = 40.75f, kRingOuter = 42.9f;
    constexpr float kHole = 15.4f, kGoldHole = 14.9f, kGoldRim = 34.7f, kDiscRim = 15.1f;
    blades(kBlades, kCut, kHole, kRingInner + 0.1f);
    blades(kGoldBlades, kGoldenCut, kGoldHole, kGoldRim);

    // the disc in the middle, whose picture is a little off it
    constexpr float kDiscX = 97.15f, kDiscY = 391.32f;
    auto circle = [&](const WheelPart& part, float wide, auto&& draw) {
        for (uint32_t y = part.v * scale; y < (part.v + part.h) * scale; y++) {
            for (uint32_t x = part.u * scale; x < (part.u + part.w) * scale; x++) {
                float dx = ((float(x) + 0.5f) / float(scale) - float(part.u)) * wide + part.x - kWheelX;
                float dy = (float(y) + 0.5f) / float(scale) - float(part.v) + part.y - kWheelY;
                draw(x, y, dx, dy, std::hypot(dx, dy));
            }
        }
    };
    circle(kGoldDisc, 1, [&](uint32_t x, uint32_t y, float dx, float dy, float r) {
        put(x, y, kDiscX + dx - kGoldDisc.x + float(kGoldDisc.u), kDiscY + dy - kGoldDisc.y + float(kGoldDisc.v),
            edge(kDiscRim - r));
    });

    constexpr float kRingWide = kRingShownWide / float(kRing.w), kRingMiddle = (kRingInner + kRingOuter) / 2;
    circle(kRing, kRingWide, [&](uint32_t x, uint32_t y, float dx, float dy, float r) {
        float to = kRingMiddle / std::max(r, 1.0f);
        put(x, y, (kWheelX + dx * to - kRing.x) / kRingWide + float(kRing.u), kWheelY + dy * to - kRing.y + float(kRing.v),
            edge(r - kRingInner) * edge(kRingOuter - r));
    });
}

// The driving missions' HUD sheet, with a health meter of its own: seven blades and a ring. The ring is a quarter of a
// circle, drawn four times, whose rim its cell cuts straight on the outside; enlarged, the cut shows as a flat on every side.
bool DrivingSheet(const Job& job) {
    constexpr uint32_t kP8 = 0x0B;
    constexpr uint32_t kSide = 256;
    constexpr uint64_t kBytes = 0x2411895481507DB8ull;
    return job.d.format == kP8 && job.d.width == kSide && job.d.height == kSide && Fnv1a(job.bytes) == kBytes;
}

constexpr Part kMeterBlades[] = {{216, 0, 36, 51},   {222, 92, 32, 52},  {202, 168, 39, 52}, {123, 152, 40, 39},
                                 {117, 193, 52, 33}, {65, 194, 52, 38},  {0, 193, 48, 41}};

// the ring as a true circle that fits its cell, in texels
void DrawMeterRing(uint32_t scale, Picture& out) {
    constexpr uint32_t kX = 152, kY = 64, kSide = 43;  // the cell, the circle's middle its upper left corner
    constexpr float kInner = 40.4f, kOuter = 42.6f;
    constexpr uint32_t kWhite = 0xFFFFFF;
    float texel = float(scale);
    for (uint32_t y = 0; y < kSide * scale; y++) {
        for (uint32_t x = 0; x < kSide * scale; x++) {
            float r = std::hypot(float(x) + 0.5f, float(y) + 0.5f) / texel;
            float covered = std::clamp((r - kInner) * texel + 0.5f, 0.0f, 1.0f) *
                            std::clamp((kOuter - r) * texel + 0.5f, 0.0f, 1.0f);
            out.px[size_t(kY * scale + y) * out.w + kX * scale + x] = uint32_t(covered * 255 + 0.5f) << 24 | kWhite;
        }
    }
}

// the texels as they are, for an atlas whose buttons alone are drawn anew
Picture Repeat(const Picture& p, uint32_t scale) {
    Picture out{p.w * scale, p.h * scale, {}};
    out.px.resize(size_t(out.w) * out.h);
    for (uint32_t y = 0; y < out.h; y++) {
        for (uint32_t x = 0; x < out.w; x++) out.px[size_t(y) * out.w + x] = p.px[size_t(y / scale) * p.w + x / scale];
    }
    return out;
}

// half the size, each texel its four's average, colours weighted by how much they show
Picture Half(const Picture& p) {
    Picture out{std::max(p.w / 2, 1u), std::max(p.h / 2, 1u), {}};
    out.px.resize(size_t(out.w) * out.h);
    for (uint32_t y = 0; y < out.h; y++) {
        for (uint32_t x = 0; x < out.w; x++) {
            uint32_t sum[3] = {};
            uint32_t plain[3] = {};
            uint32_t alpha = 0;
            for (uint32_t i = 0; i < 4; i++) {
                uint32_t c = p.px[size_t(std::min(y * 2 + i / 2, p.h - 1)) * p.w + std::min(x * 2 + i % 2, p.w - 1)];
                uint32_t a = c >> 24;
                alpha += a;
                for (int k = 0; k < 3; k++) {
                    sum[k] += (c >> (8 * k) & 0xFF) * a;
                    plain[k] += c >> (8 * k) & 0xFF;
                }
            }
            uint32_t c = (alpha + 2) / 4 << 24;
            for (int k = 0; k < 3; k++) c |= (alpha ? (sum[k] + alpha / 2) / alpha : (plain[k] + 2) / 4) << (8 * k);
            out.px[size_t(y) * out.w + x] = c;
        }
    }
    return out;
}

bool Font(const TextureDesc& d) {
    return d.format == kLinA8 || (d.format == kA8R8G8B8 && d.width == kFontWidth && d.height == kFontHeight);
}

// a sheet of letters, of both fonts of default.xbe
bool Letters(const TextureDesc& d) {
    return Font(d) || (d.format == kA8R8G8B8 && d.width == kFontWidth && d.height == 2 * kFontHeight);
}

// what the main menu, the pause menu and the loading screens are drawn with besides letters and buttons
bool MenuPicture(const TextureDesc& d, bool menus) {
    constexpr uint32_t kLeast = 256;  // nothing of the HUD is this high and 512 wide
    return !Letters(d) && (menus || (d.width >= 2 * kLeast && d.height >= kLeast));
}

uint32_t Scale(const TextureDesc& d) {
    if (Font(d)) return kFontScale;
    uint32_t side = std::max(d.width, d.height);
    return side <= kSmallSide ? kSmallScale : side <= kLargeSide ? kPictureScale : kLargeScale;
}

// The sheets of letters, kept in shadercache once drawn: they are ready with the first frame of the next start. Each is a
// file of runs, a count and a texel, as most of a sheet is empty.
struct SheetHead {
    uint64_t key;
    uint32_t width, height, levels, runs;
};

std::filesystem::path SheetFile(uint64_t key) {
    char name[40];
    std::snprintf(name, sizeof(name), "letters-%016llx.bin", static_cast<unsigned long long>(key));
    return app::ExeDir() / "shadercache" / name;
}

uint64_t SheetKey(uint64_t key) {
    uint64_t parts[] = {key, LettersVersion()};
    return Hash(parts, sizeof(parts));
}

void KeepSheet(uint64_t key, const Image& img) {
    std::vector<uint32_t> runs;
    for (const texturedumper::Level& level : img.levels) {
        size_t count = level.px.size() / 4;
        std::vector<uint32_t> px(count);
        std::memcpy(px.data(), level.px.data(), level.px.size());
        for (size_t i = 0, end = 0; i < count; i = end) {
            while (end < count && px[end] == px[i]) end++;
            runs.push_back(uint32_t(end - i));
            runs.push_back(px[i]);
        }
    }
    SheetHead head{key, img.width, img.height, uint32_t(img.levels.size()), uint32_t(runs.size())};
    std::filesystem::path path = SheetFile(key), part = path;
    part += ".part";
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(&head), sizeof(head));
        out.write(reinterpret_cast<const char*>(runs.data()), std::streamsize(runs.size() * 4));
        if (!out) return;
    }
    std::filesystem::rename(part, path, ec);
}

bool ReadSheet(uint64_t key, uint32_t width, uint32_t height, Image& out) {
    std::ifstream in(SheetFile(key), std::ios::binary);
    SheetHead head;
    if (!in.read(reinterpret_cast<char*>(&head), sizeof(head))) return false;
    constexpr uint32_t kMostRuns = 1u << 24, kMostLevels = 8;
    if (head.key != key || head.width != width || head.height != height) return false;
    if (head.runs > kMostRuns || head.levels > kMostLevels) return false;
    std::vector<uint32_t> runs(head.runs);
    if (!in.read(reinterpret_cast<char*>(runs.data()), std::streamsize(runs.size() * 4))) return false;
    Image img;
    img.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    img.width = width;
    img.height = height;
    size_t at = 0;
    for (uint32_t l = 0; l < head.levels; l++) {
        uint32_t w = std::max(width >> l, 1u), h = std::max(height >> l, 1u);
        std::vector<uint32_t> px(size_t(w) * h);
        for (size_t filled = 0; filled < px.size(); at += 2) {
            if (at + 1 >= runs.size() || !runs[at] || runs[at] > px.size() - filled) return false;
            std::fill_n(px.begin() + std::ptrdiff_t(filled), runs[at], runs[at + 1]);
            filled += runs[at];
        }
        texturedumper::Level level;
        level.pitch = w * 4;
        level.px.resize(px.size() * 4);
        std::memcpy(level.px.data(), px.data(), level.px.size());
        img.levels.push_back(std::move(level));
    }
    out = std::move(img);
    return true;
}

Image Make(const Job& job) {
    Image out;
    Picture texels;
    // the one menu picture that has a sharp copy, in a mission: the frame round the pause menu
    bool frame = job.enlarge && !job.menus && FrameSize(job.d);
    if (!frame && MenuPicture(job.d, job.menus) && !ButtonAtlas(job.d, job.bytes)) return out;
    if (AmmoSheet(job) || !Decode(job, texels)) return out;
    bool titles = Letters(job.d) && TitleLetters(texels.px);
    uint32_t scale = titles ? kFontScale : frame ? kPictureScale : Scale(job.d);
    Picture p;
    if (frame) {
        p = {texels.w * scale, texels.h * scale, std::vector<uint32_t>(texels.px.size() * scale * scale)};
        if (!DrawFrame(job.d, job.bytes, scale, p.px)) return out;
    } else if (job.enlarge) {
        p = Font(job.d) || titles ? EnlargeFont(texels, scale) : Enlarge(texels, scale);
        if (Letters(job.d)) DrawLetters(texels.px, texels.w, scale, p.px);
        DrawIcon(job.d, job.bytes, texels.px, scale, p.px);
        DrawFrame(job.d, job.bytes, scale, p.px);
        if (WheelSheet(job)) {
            DrawWheel(texels, scale, p);
            Keep(texels, kRounds, scale, p);
        }
        if (DrivingSheet(job)) {
            for (const Part& blade : kMeterBlades) Keep(texels, blade, scale, p);
            DrawMeterRing(scale, p);
        }
    } else {
        p = Repeat(texels, scale);
    }
    bool buttons = job.buttons && DrawButtons(job.d, job.bytes, texels.px, scale, p.px);
    if (buttons) LOGR("sharp art: the button pictures are drawn as an Xbox controller's");
    if (!job.enlarge && !buttons) return out;
    out.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    out.width = p.w;
    out.height = p.h;
    // down to the texture's own size: a smaller screen draws it between the two
    for (uint32_t s = scale;; s /= 2) {
        texturedumper::Level level;
        level.pitch = p.w * 4;
        level.px.resize(p.px.size() * 4);
        std::memcpy(level.px.data(), p.px.data(), level.px.size());
        out.levels.push_back(std::move(level));
        if (s <= 1) break;
        p = Half(p);
    }
    return out;
}

// the game's letters at once, as a menu first drawn with its own would be seen to change: from the file, or drawn now,
// which the first start alone waits for
bool MakeLetters(const Job& job, Image& out) {
    Picture texels;
    if (!job.enlarge || !Letters(job.d) || !Decode(job, texels) || !KnownLetters(texels.px)) return false;
    auto start = std::chrono::steady_clock::now();
    uint64_t key = SheetKey(job.key);
    uint32_t scale = TitleLetters(texels.px) ? kFontScale : Scale(job.d);
    bool kept = ReadSheet(key, texels.w * scale, texels.h * scale, out);
    if (!kept) {
        out = Make(job);
        if (out.levels.empty()) return false;
        std::thread([key, img = out] { KeepSheet(key, img); }).detach();
    }
    LOGR("sharp art: a %ux%u sheet of letters %s in %lld ms", texels.w, texels.h, kept ? "read" : "drawn",
         static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now() - start).count()));
    return true;
}

void Worker() {
    for (;;) {
        Job job;
        {
            std::unique_lock l(g.lock);
            g.wake.wait(l, [] { return !g.jobs.empty(); });
            job = std::move(g.jobs.front());
            g.jobs.pop_front();
        }
        Image made = Make(job);
        std::lock_guard l(g.lock);
        for (const texturedumper::Level& level : made.levels) g.used += level.px.size();
        g.made[job.key] = std::move(made);
    }
}

}  // namespace

void InMenus(bool menus) { g_menus = menus; }

uint32_t Generation() {
    static uint32_t generation = 1;
    static uint32_t last = 0;
    uint32_t now = uint32_t(game::Opt().sharp_art) | uint32_t(game::Opt().xbox_buttons) << 1;
    if (now != last) generation++;
    last = now;
    return generation;
}

bool Wanted(const State& s, const TextureDesc& d, const FormatInfo& fi, const Copy& copy, uint64_t frame) {
    // letters don't wait: no film is drawn from a sheet of that shape
    if (copy.settled || (!Letters(d) && frame < copy.changed + kStillFrames)) return false;
    if (!game::Opt().sharp_art && !(game::Opt().xbox_buttons && ButtonAtlasSize(d))) return false;
    bool menu_frame = game::Opt().sharp_art && !g_menus && FrameSize(d);
    if (!menu_frame && MenuPicture(d, g_menus) && !ButtonAtlasSize(d)) return false;
    if (d.cube || d.depth > 1 || fi.depth || (d.linear && d.format != kLinA8)) return false;
    if (std::min(d.width, d.height) < kSmallest || std::max(d.width, d.height) > kLargest) return false;
    if (fi.host != Host::BGRA8 && fi.host != Host::BC1 && fi.host != Host::BC2 && fi.host != Host::BC3) return false;
    // 2D is drawn over what is there, whatever its depth
    bool over = !s.rs[kRsZEnable] || SimpleState(s, kMZFunc) == kZAlways;
    return over && SimpleState(s, kMBlendEnable);
}

uint64_t Key(const TextureDesc& d, const uint8_t* guest, const uint32_t* palette) {
    uint32_t shape[] = {d.format, d.width, d.height, d.pitch, game::Opt().sharp_art, game::Opt().xbox_buttons,
                        g_menus && !Letters(d)};
    uint64_t key = Hash(shape, sizeof(shape), kSalt);
    if (palette) key = Hash(palette, 256 * sizeof(uint32_t), key);
    return Hash(guest, LevelSize(d, 0), key);
}

Lookup Take(uint64_t key, const TextureDesc& d, const uint8_t* guest, const uint32_t* palette, Image& out) {
    std::call_once(g.started, [] { std::thread(Worker).detach(); });
    std::unique_lock l(g.lock);
    auto it = g.made.find(key);
    if (it == g.made.end()) {
        if (g.used > kBudget) return Lookup::None;
        g.made.emplace(key, std::nullopt);
        Job job{key, d, {guest, guest + LevelSize(d, 0)}, {}, game::Opt().sharp_art, game::Opt().xbox_buttons, g_menus};
        job.d.levels = 1;
        if (palette) job.palette.assign(palette, palette + 256);
        l.unlock();
        if (MakeLetters(job, out)) {
            l.lock();
            g.made.erase(key);
            return Lookup::Ready;
        }
        l.lock();
        g.jobs.push_back(std::move(job));
        g.wake.notify_one();
        return Lookup::Loading;
    }
    if (!it->second) return Lookup::Loading;
    if (it->second->levels.empty()) return Lookup::None;
    out = std::move(*it->second);
    g.made.erase(it);
    return Lookup::Ready;
}

}  // namespace gpu::sharp
