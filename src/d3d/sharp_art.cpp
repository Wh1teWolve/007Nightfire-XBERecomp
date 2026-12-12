#include "d3d/sharp_art.h"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <vector>

#include "common/options.h"
#include "core/log.h"
#include "d3d/button_art.h"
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
};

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

// Catmull-Rom's taps for each output pixel of a side
struct Taps {
    int first;
    float weight[kTaps];
};
std::vector<Taps> SideTaps(uint32_t size, uint32_t scale) {
    std::vector<Taps> out(size_t(size) * scale);
    for (size_t i = 0; i < out.size(); i++) {
        float at = (float(i) + 0.5f) / float(scale) - 0.5f;
        float whole = std::floor(at);
        float t = at - whole;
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

// edges and not glows: most of what shows is fully there, so its outline can be cut firm
bool HardEdged(const Picture& p) {
    size_t seen = 0;
    size_t partial = 0;
    for (uint32_t c : p.px) {
        uint32_t a = c >> 24;
        seen += a > 8;
        partial += a > 8 && a < 247;
    }
    return seen && seen < p.px.size() && partial * 4 < seen;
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

Picture Enlarge(const Picture& p, uint32_t scale, float firmness) {
    std::vector<Texel> in = Floats(p);
    std::vector<Taps> across = SideTaps(p.w, scale);
    std::vector<Taps> down = SideTaps(p.h, scale);
    auto clamped = [](int i, uint32_t size) { return size_t(std::clamp(i, 0, int(size) - 1)); };
    // the rows first, then the columns
    std::vector<Texel> wide(across.size() * p.h);
    for (size_t y = 0; y < p.h; y++) {
        for (size_t x = 0; x < across.size(); x++) {
            const Texel* from[kTaps];
            for (int t = 0; t < kTaps; t++) from[t] = &in[y * p.w + clamped(across[x].first + t, p.w)];
            wide[y * across.size() + x] = Blend(from, across[x].weight);
        }
    }
    Picture out{uint32_t(across.size()), uint32_t(down.size()), {}};
    out.px.resize(across.size() * down.size());
    for (size_t y = 0; y < down.size(); y++) {
        for (size_t x = 0; x < across.size(); x++) {
            const Texel* from[kTaps];
            for (int t = 0; t < kTaps; t++) from[t] = &wide[clamped(down[y].first + t, p.h) * across.size() + x];
            out.px[y * across.size() + x] = Pack(Blend(from, down[y].weight), firmness);
        }
    }
    return out;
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

uint32_t Scale(const TextureDesc& d) {
    if (Font(d)) return kFontScale;
    return std::max(d.width, d.height) <= kLargeSide ? kPictureScale : kLargeScale;
}

Image Make(const Job& job) {
    Image out;
    Picture texels;
    if (!Decode(job, texels)) return out;
    uint32_t scale = Scale(job.d);
    Picture p;
    if (job.enlarge) {
        p = Enlarge(texels, scale, Font(job.d) ? kFirmness : HardEdged(texels) ? float(scale) / 2 : 1.0f);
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

uint32_t Generation() {
    static uint32_t generation = 1;
    static uint32_t last = 0;
    uint32_t now = uint32_t(game::Opt().sharp_art) | uint32_t(game::Opt().xbox_buttons) << 1;
    if (now != last) generation++;
    last = now;
    return generation;
}

bool Wanted(const State& s, const TextureDesc& d, const FormatInfo& fi, const Copy& copy, uint64_t frame) {
    if (copy.settled || frame < copy.changed + kStillFrames) return false;
    if (!game::Opt().sharp_art && !(game::Opt().xbox_buttons && ButtonAtlasSize(d))) return false;
    if (d.cube || d.depth > 1 || fi.depth || (d.linear && d.format != kLinA8)) return false;
    if (std::min(d.width, d.height) < kSmallest || std::max(d.width, d.height) > kLargest) return false;
    if (fi.host != Host::BGRA8 && fi.host != Host::BC1 && fi.host != Host::BC2 && fi.host != Host::BC3) return false;
    // 2D is drawn over what is there, whatever its depth
    bool over = !s.rs[kRsZEnable] || SimpleState(s, kMZFunc) == kZAlways;
    return over && SimpleState(s, kMBlendEnable);
}

uint64_t Key(const TextureDesc& d, const uint8_t* guest, const uint32_t* palette) {
    uint32_t shape[] = {d.format, d.width, d.height, d.pitch, game::Opt().sharp_art, game::Opt().xbox_buttons};
    uint64_t key = Hash(shape, sizeof(shape), kSalt);
    if (palette) key = Hash(palette, 256 * sizeof(uint32_t), key);
    return Hash(guest, LevelSize(d, 0), key);
}

Lookup Take(uint64_t key, const TextureDesc& d, const uint8_t* guest, const uint32_t* palette, Image& out) {
    std::call_once(g.started, [] { std::thread(Worker).detach(); });
    std::lock_guard l(g.lock);
    auto it = g.made.find(key);
    if (it == g.made.end()) {
        if (g.used > kBudget) return Lookup::None;
        g.made.emplace(key, std::nullopt);
        Job job{key, d, {guest, guest + LevelSize(d, 0)}, {}, game::Opt().sharp_art, game::Opt().xbox_buttons};
        job.d.levels = 1;
        if (palette) job.palette.assign(palette, palette + 256);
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
