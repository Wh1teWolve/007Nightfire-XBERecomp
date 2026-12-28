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
#include "d3d/flare_art.h"
#include "d3d/icon_art.h"
#include "d3d/mode_art.h"
#include "d3d/menu_font.h"
#include "d3d/menu_frame.h"
#include "gpu/shaders.h"
#include "kernel/kernel.h"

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
constexpr size_t kBudget = size_t(512) << 20;  // bytes of the copies made and not yet taken by the renderer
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

// The sheet with the health wheel, on foot, and the action icons: it stays the game's own, never enlarged (his word), and
// with no copy to wait for a flip of HD Textures shows no other picture for a moment.
// The multiplayer screen's join box (mp_join), black: a rounded box with a line round it and a band along its top for
// the agent's name over a see-through body, stretched over each of the four places. It is drawn again here at
// kPictureScale, its shape as the game's has it, in the menus too.
constexpr uint32_t kJoinWidth = 256, kJoinHeight = 128;
bool JoinBoxSize(const TextureDesc& d) { return d.format == kA8R8G8B8 && d.width == kJoinWidth && d.height == kJoinHeight; }
bool JoinBox(const Job& job) { return JoinBoxSize(job.d) && Fnv1a(job.bytes) == 0x5A9267C283A67D85ull; }

void DrawJoinBox(uint32_t scale, Picture& p) {
    constexpr float kRadius = 23, kBand = 22.6f;  // texels of the game's
    // the game's line is 2 texels, but its box shows the picture short of its last texel each way, which cut its right
    // and bottom sides to one: one line all round, as thin as those, its shape within what is shown
    constexpr float kLine = 1.1f;
    constexpr float kBody = 168.0f / 255;
    const float w = kJoinWidth - 1, h = kJoinHeight - 1;
    p = {kJoinWidth * scale, kJoinHeight * scale, std::vector<uint32_t>(size_t(kJoinWidth) * kJoinHeight * scale * scale)};
    float px = 1.0f / float(scale);  // a texel of the copy, in the game's
    auto in = [&](float d) { return std::clamp(d / px + 0.5f, 0.0f, 1.0f); };
    for (uint32_t v = 0; v < p.h; v++) {
        for (uint32_t u = 0; u < p.w; u++) {
            float x = (float(u) + 0.5f) * px, y = (float(v) + 0.5f) * px;
            float dx = std::abs(x - w / 2) - (w / 2 - kRadius), dy = std::abs(y - h / 2) - (h / 2 - kRadius);
            float inside = kRadius - (std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f));
            float solid = std::max(1 - in(inside - kLine), in(kBand - y));
            float alpha = in(inside) * (kBody + (1 - kBody) * solid);
            p.px[size_t(v) * p.w + u] = uint32_t(std::lround(alpha * 255)) << 24;
        }
    }
}

bool WheelSheet(const Job& job) {
    constexpr uint32_t kSide = 256;
    constexpr uint64_t kBytes = 0x9E757989A817FDEEull;
    return job.d.format == kA8R8G8B8 && job.d.width == kSide && job.d.height == kSide && Fnv1a(job.bytes) == kBytes;
}

// The missions' cards of what can be done there (the grapple, hand over hand, back to a wall, crouch, stand), the marks
// of the sight for the same, and the grip's gauge: they stay the game's own too, never enlarged (his word).
bool ActionPicture(const Job& job) {
    constexpr uint64_t kPictures[] = {
        0x081CBA4AE4F3715F, 0xA65ACEA129ACC6DE, 0x46D67501FED9DCA0, 0x681AB004C3F4FD49, 0x650E2946401E5D84,
        0x61F25BCA8778E2F2, 0x6627E92B83562556, 0x8252CCBC255FCF4D, 0xF138D6B815E03E30,
    };
    constexpr size_t kMost = 128 * 128;  // bytes, the marks'
    return job.bytes.size() <= kMost && std::ranges::find(kPictures, Fnv1a(job.bytes)) != std::end(kPictures);
}

// The multiplayer's line of health, its frame, its health and its armour, each a picture of their own of this one shape
// (game/bar_art.h): they stay the game's own, never enlarged (his word), in a match and when single player shows it.
bool BarPicture(const Job& job) {
    constexpr uint32_t kDxt5 = 0x0F, kWidth = 128, kHeight = 16;
    return job.d.format == kDxt5 && job.d.width == kWidth && job.d.height == kHeight;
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

// The driving missions' second sheet, with a corner of the submarine's sight in 16 texels by 32, drawn four times about the crosshair:
// part of a large circle and a bar from its lower end, their ends cut square. Enlarged, its steps show.
bool HintSheet(const Job& job) {
    constexpr uint32_t kP8 = 0x0B, kSide = 256;
    constexpr uint64_t kBytes = 0x2577328A04D8168Full;
    return job.d.format == kP8 && job.d.width == kSide && job.d.height == kSide && Fnv1a(job.bytes) == kBytes;
}

void DrawSightCorner(const Picture& texels, uint32_t scale, Picture& out) {
    constexpr uint32_t kX = 95, kY = 104, kWide = 18, kTall = 34;  // what is drawn again, a texel round the cell with it
    constexpr float kLeft = 96, kTop = 105, kRight = 112, kLow = 137, kBar = 135;
    constexpr float kMiddleX = 160.03f, kMiddleY = 142.36f, kRadius = 63.39f, kHalf = 1;  // the line's middle, and half of its width
    const uint32_t solid = texels.px[size_t(kLow - 1) * texels.w + size_t(kLeft) + 1];
    const float texel = float(scale);
    // how much of the pixel at p is past the edge
    auto past = [&](float p, float edge) { return std::clamp((p - edge) * texel + 0.5f, 0.0f, 1.0f); };
    for (uint32_t y = 0; y < kTall * scale; y++) {
        for (uint32_t x = 0; x < kWide * scale; x++) {
            const float px = float(kX) + (float(x) + 0.5f) / texel, py = float(kY) + (float(y) + 0.5f) / texel;
            const float off = std::fabs(std::hypot(px - kMiddleX, py - kMiddleY) - kRadius);
            const float arc = 1 - past(off, kHalf), bar = past(py, kBar) * (1 - past(px, kRight));
            const float covered = std::max(arc, bar) * past(px, kLeft) * past(py, kTop) * (1 - past(py, kLow));
            out.px[size_t(kY * scale + y) * out.w + kX * scale + x] =
                uint32_t(covered * float(solid >> 24) + 0.5f) << 24 | (solid & 0xFFFFFF);
        }
    }
}

// The armour over the health meter, on the same sheet: a round medal of copper in seven blades, each a cell of its own,
// which go one after the other as it is lost. Their few texels were each coloured apart, so that the light on the medal
// broke at every blade. It is drawn here as one, a flat rim round a ridge about the coin with the 007, and each blade
// is given its part of it.
void DrawArmour(uint32_t scale, Picture& out) {
    struct Blade {
        int cell_x, cell_y, wide, tall;
        int x, y;  // on the medal's picture
    };
    constexpr Blade kBlades[] = {{214, 0, 32, 64, 36, 9},   {64, 137, 64, 64, 8, 15},  {0, 201, 64, 32, 14, 51},
                                 {64, 41, 64, 64, 34, 40},  {206, 154, 32, 64, 64, 34}, {0, 137, 64, 64, 45, 22},
                                 {0, 105, 64, 32, 36, 17}};
    constexpr float kMiddleX = 58.9f, kMiddleY = 53.7f, kRadius = 35, kHole = 15;
    constexpr float kRim = 28.5f, kCrest = 18.2f, kSlope = 23.5f;  // the ridge's top is between the last two
    constexpr float kLight = 1.95f;                                // where it comes from, radians
    constexpr float kRamp[][4] = {{0, 26, 13, 7},          {0.28f, 86, 42, 17},     {0.5f, 150, 92, 44},
                                  {0.72f, 214, 164, 106}, {0.88f, 250, 226, 184}, {1, 255, 248, 228}};
    auto step = [](float from, float to, float v) {
        const float t = std::clamp((v - from) / (to - from), 0.0f, 1.0f);
        return t * t * (3 - 2 * t);
    };
    auto line = [](float at, float v) { return std::exp(-(v - at) * (v - at) * 4); };
    // the seams between the blades of a gun barrel's iris: straight from the hole's edge out, seven round it
    constexpr int kSeams = 7;
    constexpr float kFirst = 1.63f, kPi = 3.14159265f;  // where the first leaves the hole, radians
    auto seams = [](float x, float y) {
        float sum = 0;
        for (int i = 0; i < kSeams; i++) {
            const float a = kFirst - 2 * kPi * float(i) / kSeams, c = std::cos(a), s = std::sin(a);
            if (x * s + y * c < 0) continue;  // on the other side of the hole
            const float off = x * c - y * s - kHole;
            sum += 0.06f * std::exp(-(off - 0.9f) * (off - 0.9f) * 2) - 0.3f * std::exp(-off * off * 9);
        }
        return sum;
    };
    const float texel = float(scale);
    for (const Blade& b : kBlades) {
        for (int v = 0; v < b.tall * int(scale); v++) {
            for (int u = 0; u < b.wide * int(scale); u++) {
                uint32_t& pixel = out.px[size_t(b.cell_y * int(scale) + v) * out.w + size_t(b.cell_x * int(scale) + u)];
                // the blades reach half a texel over one another, so that nothing shows between them
                const float blade = std::min(float(pixel >> 24) / 127.0f, 1.0f);
                if (blade <= 0) continue;
                const float x = float(b.x) + (float(u) + 0.5f) / texel - kMiddleX, y = float(b.y) + (float(v) + 0.5f) / texel - kMiddleY;
                const float r = std::hypot(x, y);
                const float lit = std::cos(std::atan2(-y, x) - kLight), facing = std::copysign(std::pow(std::fabs(lit), 0.8f), lit);
                const float rim = step(kRim - 0.3f, kRim + 0.3f, r), outer = step(kCrest, kSlope, r);
                const float slope = outer * 0.52f - (1 - outer) * 0.42f;
                float shade = std::lerp(0.5f + slope * facing, 0.6f + 0.36f * facing, rim);
                shade += line(kRadius - 0.6f, r) * (0.05f + 0.05f * lit) - line(kRim, r) * 0.1f + seams(x, y);
                shade = std::clamp(shade, 0.0f, 1.0f);
                size_t at = 1;
                while (at + 1 < std::size(kRamp) && kRamp[at][0] < shade) at++;
                const float *low = kRamp[at - 1], *high = kRamp[at], t = (shade - low[0]) / (high[0] - low[0]);
                const float inside = std::clamp((kRadius - r) * texel + 0.5f, 0.0f, 1.0f) * std::clamp((r - kHole) * texel + 0.5f, 0.0f, 1.0f);
                auto channel = [&](int c) { return uint32_t(std::lerp(low[c], high[c], t) + 0.5f); };
                pixel = uint32_t(blade * inside * 255 + 0.5f) << 24 | channel(1) << 16 | channel(2) << 8 | channel(3);
            }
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

// lens flares, glows and soft shadows, by their keys in a texture pack: firm edges are just what they must not have
constexpr uint64_t kSoftPictures[] = {
#include "gpu/soft_pictures.inc"
};
static_assert(std::ranges::is_sorted(kSoftPictures));

uint64_t PackKey(const Job& job) {
    uint32_t shape[] = {job.d.format, job.d.width, job.d.height};
    uint64_t key = Hash(job.bytes.data(), job.bytes.size(), Hash(shape, sizeof(shape)));
    if (!job.palette.empty()) key = Hash(job.palette.data(), job.palette.size() * sizeof(uint32_t), key);
    return key ? key : 1;
}

void PutLevels(Picture p, uint32_t scale, Image& out) {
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
}

Image Make(const Job& job) {
    Image out;
    Picture texels;
    // the one menu picture that has a sharp copy, in a mission: the frame round the pause menu
    bool frame = job.enlarge && !job.menus && FrameSize(job.d);
    bool join = job.enlarge && JoinBox(job);
    if (!frame && !join && MenuPicture(job.d, job.menus) && !ButtonAtlas(job.d, job.bytes)) return out;
    const uint64_t pack_key = PackKey(job);
    const bool soft = std::ranges::binary_search(kSoftPictures, pack_key);
    if (soft) {
        Picture flare;
        uint32_t scale = 0;
        if (!job.enlarge || job.d.width != job.d.height || !Decode(job, texels) || !DrawFlare(pack_key, texels.px, texels.w, scale, flare.px)) return out;
        flare.w = texels.w * scale, flare.h = texels.h * scale;
        PutLevels(std::move(flare), scale, out);
        return out;
    }
    if (AmmoSheet(job) || WheelSheet(job) || ActionPicture(job) || BarPicture(job) || !Decode(job, texels)) return out;
    bool titles = Letters(job.d) && TitleLetters(texels.px);
    uint32_t scale = titles ? kFontScale : frame || join ? kPictureScale : Scale(job.d);
    Picture p;
    if (join) {
        DrawJoinBox(scale, p);
    } else if (frame) {
        p = {texels.w * scale, texels.h * scale, std::vector<uint32_t>(texels.px.size() * scale * scale)};
        if (!DrawFrame(job.d, job.bytes, scale, p.px)) return out;
    } else if (job.enlarge) {
        p = Font(job.d) || titles ? EnlargeFont(texels, scale) : Enlarge(texels, scale);
        if (Letters(job.d)) DrawLetters(texels.px, texels.w, scale, p.px);
        DrawIcon(job.d, job.bytes, texels.px, scale, p.px);
        DrawModeIcon(job.d, job.bytes, scale, p.px);
        DrawFrame(job.d, job.bytes, scale, p.px);
        if (DrivingSheet(job)) {
            for (const Part& blade : kMeterBlades) Keep(texels, blade, scale, p);
            DrawMeterRing(scale, p);
        }
        if (HintSheet(job)) {
            DrawSightCorner(texels, scale, p);
            DrawArmour(scale, p);
        }
    } else {
        p = Repeat(texels, scale);
    }
    bool buttons = job.buttons && DrawButtons(job.d, job.bytes, texels.px, scale, p.px);
    if (buttons) LOGR("sharp art: the button pictures are drawn as an Xbox controller's");
    if (!job.enlarge && !buttons) return out;
    PutLevels(std::move(p), scale, out);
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
    bool join = game::Opt().sharp_art && JoinBoxSize(d);
    if (!menu_frame && !join && MenuPicture(d, g_menus) && !ButtonAtlasSize(d)) return false;
    if (d.cube || d.depth > 1 || fi.depth || (d.linear && d.format != kLinA8)) return false;
    if (std::min(d.width, d.height) < kSmallest || std::max(d.width, d.height) > kLargest) return false;
    if (fi.host != Host::BGRA8 && fi.host != Host::BC1 && fi.host != Host::BC2 && fi.host != Host::BC3) return false;
    // 2D is drawn over what is there, whatever its depth
    bool over = !s.rs[kRsZEnable] || SimpleState(s, kMZFunc) == kZAlways;
    return SimpleState(s, kMBlendEnable) && (over || CameraArc(d, static_cast<const uint8_t*>(kernel::HostPtr(d.data))));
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
    for (const texturedumper::Level& level : it->second->levels) g.used -= level.px.size();  // the renderer's to count now
    out = std::move(*it->second);
    g.made.erase(it);
    return Lookup::Ready;
}

}  // namespace gpu::sharp
