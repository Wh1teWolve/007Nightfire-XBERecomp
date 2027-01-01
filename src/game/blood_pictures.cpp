#include "game/blood_pictures.h"

#include <algorithm>
#include <cmath>

namespace {

using game::Picture;

constexpr float kTurn = 6.2831853f;
constexpr uint32_t kSpraySize = 256;
constexpr uint32_t kSplatSize = 256;

struct Random {
    uint32_t seed;
    float Unit() {  // 0 to 1
        seed = seed * 1664525u + 1013904223u;
        return float(seed >> 8) / float(1u << 24);
    }
    float Between(float a, float b) { return a + (b - a) * Unit(); }
    float Bell() { return (Unit() + Unit() + Unit() - 1.5f) / 0.75f; }  // about -2 to 2, mostly near 0
};

float Smooth(float a, float b, float x) {
    float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// smooth noise, 0 to 1, a cell each whole number
float Noise(float x, float y, uint32_t seed) {
    auto at = [seed](int xi, int yi) {
        uint32_t h = uint32_t(xi) * 374761393u + uint32_t(yi) * 668265263u + seed * 2246822519u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return float((h ^ (h >> 16)) & 0xFFFF) / 65535.0f;
    };
    float fx = std::floor(x), fy = std::floor(y);
    int xi = int(fx), yi = int(fy);
    float u = Smooth(0.0f, 1.0f, x - fx), v = Smooth(0.0f, 1.0f, y - fy);
    float top = at(xi, yi) + (at(xi + 1, yi) - at(xi, yi)) * u;
    float low = at(xi, yi + 1) + (at(xi + 1, yi + 1) - at(xi, yi + 1)) * u;
    return top + (low - top) * v;
}

float Rough(float x, float y, uint32_t seed) {
    return (Noise(x, y, seed) * 4.0f + Noise(x * 2.1f, y * 2.1f, seed + 1) * 2.0f + Noise(x * 4.3f, y * 4.3f, seed + 2)) /
           7.0f;
}

// how much blood lies over each pixel, and its shade weighed by that
struct Canvas {
    uint32_t w, h;
    std::vector<float> depth, shade;
    Canvas(uint32_t width, uint32_t height) : w(width), h(height), depth(width * height), shade(width * height) {}

    void Add(uint32_t x, uint32_t y, float amount, float light) {
        depth[y * w + x] += amount;
        shade[y * w + x] += amount * light;
    }

    // a drop smeared from a to b, in pixels. One smaller than a pixel covers part of it.
    void Streak(float ax, float ay, float bx, float by, float radius, float amount, float light) {
        constexpr float kLeast = 0.62f;
        float r = std::max(radius, kLeast);
        amount *= (radius / r) * (radius / r);
        float length = std::hypot(bx - ax, by - ay);
        amount *= std::sqrt(r / (r + length * 0.5f));  // thinner the further it is smeared
        if (amount < 0.004f) return;
        float reach = r * 1.6f + 1.0f;
        int x0 = std::max(int(std::min(ax, bx) - reach), 0), x1 = std::min(int(std::max(ax, bx) + reach), int(w) - 1);
        int y0 = std::max(int(std::min(ay, by) - reach), 0), y1 = std::min(int(std::max(ay, by) + reach), int(h) - 1);
        float dx = bx - ax, dy = by - ay, dd = dx * dx + dy * dy;
        for (int y = y0; y <= y1; y++) {
            for (int x = x0; x <= x1; x++) {
                float px = float(x) + 0.5f - ax, py = float(y) + 0.5f - ay;
                float t = dd > 1e-6f ? std::clamp((px * dx + py * dy) / dd, 0.0f, 1.0f) : 0.0f;
                float ex = px - dx * t, ey = py - dy * t;
                float d2 = (ex * ex + ey * ey) / (r * r);
                if (d2 < 2.56f) Add(uint32_t(x), uint32_t(y), amount * std::exp(-d2 * 1.6f), light);
            }
        }
    }

    // how thick the blood stands at a pixel, levelling off
    float Height(uint32_t x, uint32_t y) const { return 1.0f - std::exp(-0.7f * depth[y * w + x]); }

    Picture Finish(float density) const {
        Picture out{w, h, std::vector<uint8_t>(w * h), std::vector<uint8_t>(w * h)};
        for (uint32_t y = 0; y < h; y++) {
            for (uint32_t x = 0; x < w; x++) {
                uint32_t i = y * w + x;
                float edge = float(std::min({x, y, w - 1 - x, h - 1 - y}));  // nothing cut off at the picture's edge
                float d = depth[i] * density;
                float alpha = (1.0f - std::exp(-d)) * std::min(edge / 6.0f, 1.0f);
                float light = depth[i] > 1e-5f ? shade[i] / depth[i] : 0.8f;
                light *= 1.0f - 0.42f * Smooth(0.8f, 4.5f, d);  // dark where it is thick
                // and wet: its slopes catch the light from above
                if (x > 0 && y > 0 && x + 1 < w && y + 1 < h) {
                    float slope = (Height(x, y + 1) - Height(x, y - 1)) + 0.5f * (Height(x + 1, y) - Height(x - 1, y));
                    light += std::clamp(slope * 0.55f, -0.22f, 0.3f);
                }
                out.alpha[i] = uint8_t(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
                out.grey[i] = uint8_t(std::clamp(light, 0.0f, 1.0f) * 255.0f);
            }
        }
        return out;
    }
};

// A droplet flung out: how far it gets, of the picture's reach, and which way.
struct Droplet {
    float angle, reach, radius, curl, light, born;
};

// Threads leave the wound as unbroken strings, the front of each faster than its back, so they stretch, thin and break
// into beads; finer spray goes with them.
std::vector<Droplet> Fling(Random& r, bool jet) {
    std::vector<Droplet> out;
    // seen along its way it leaves in a few uneven gouts, not all round
    float gouts[5];
    for (float& g : gouts) g = r.Unit() * kTurn;
    auto way = [&] {
        if (jet) return r.Bell() * 0.27f;
        return r.Unit() < 0.72f ? gouts[int(r.Unit() * 4.99f)] + r.Bell() * 0.36f : r.Unit() * kTurn;
    };
    // and further one way than another, so its outline is torn
    float turn = r.Unit() * 50.0f;
    auto reach = [&](float angle) {
        if (jet) return 0.7f + 0.3f * Noise(angle * 9.0f + turn, 0.5f, 77);
        float u = std::cos(angle), v = std::sin(angle);
        float wide = Noise(u * 1.3f + turn, v * 1.3f + turn, 77), narrow = Noise(u * 4.5f + turn, v * 4.5f + turn, 78);
        return 0.22f + 0.78f * Smooth(0.25f, 0.8f, 0.6f * wide + 0.4f * narrow);
    };
    int threads = jet ? 22 : 34;
    for (int i = 0; i < threads; i++) {
        float angle = way(), fast = jet ? r.Between(0.35f, 1.0f) : 0.25f + 0.75f * r.Unit() * r.Unit();
        fast *= reach(angle);
        float radius = r.Between(0.0025f, 0.008f), curl = jet ? r.Between(-0.16f, 0.16f) : r.Between(-0.5f, 0.5f), light = r.Between(0.72f, 1.0f);
        float slow = fast * (jet ? r.Between(0.25f, 0.6f) : r.Between(0.02f, 0.55f));
        int beads = 10 + int(fast * 34.0f);
        for (int b = 0; b < beads; b++) {
            float t = (float(b) + r.Unit() * 0.6f) / float(beads);
            float thin = std::sqrt(std::sin(3.1416f * std::clamp(t * 0.92f + 0.04f, 0.0f, 1.0f)));
            float bead = r.Between(0.45f, 1.25f);
            out.push_back({angle + r.Bell() * (jet ? 0.008f : 0.03f), slow + (fast - slow) * t, radius * thin * bead,
                           curl * t * t, light, 0.0f});
        }
    }
    for (int i = 0; i < (jet ? 650 : 1300); i++) {  // the spray
        float u = r.Unit();
        float angle = way() * (jet ? 1.25f : 1.0f);
        out.push_back({angle, ((jet ? 0.08f : 0.0f) + 0.92f * std::pow(r.Unit(), 1.4f)) * reach(angle),
                       0.0012f + 0.0052f * u * u * u, r.Between(-0.1f, 0.1f), r.Between(0.65f, 1.0f),
                       0.12f * r.Unit()});
    }
    return out;
}

Picture SprayFrame(const std::vector<Droplet>& drops, bool jet, float time, float step, uint32_t seed) {
    Canvas canvas(kSpraySize, kSpraySize);
    float size = float(kSpraySize);
    float cx = size * 0.5f, cy = jet ? size * 0.95f : size * 0.5f;
    float scale = jet ? size * 0.86f : size * 0.46f;
    constexpr float kDrag = 2.6f;
    auto travelled = [](float t) { return (1.0f - std::exp(-kDrag * t)) / (1.0f - std::exp(-kDrag)); };
    auto place = [&](const Droplet& d, float t, float& x, float& y) {
        float far = d.reach * travelled(std::max(t, 0.0f));
        float a = d.angle + d.curl * t;
        x = cx + std::sin(a) * far * scale;
        y = cy - std::cos(a) * far * scale;
        if (jet) y += 0.16f * size * t * t * (1.0f - 0.5f * d.reach);  // it falls
    };
    // towards the eye every thread is seen end on in the middle, one over another: there most of them thin out as they fly
    const float opened = jet ? 0.0f : 0.45f + 0.35f * Smooth(0.0f, 0.4f, time), open_to = 0.15f + 0.3f * travelled(time);
    float left = 1.0f - Smooth(0.45f, 1.0f, time);  // blood drops out of the air, the finest first
    for (const Droplet& d : drops) {
        float now = time - d.born * 0.5f;
        if (now <= 0.0f) continue;
        float ax, ay, bx, by;
        place(d, now - step * (jet ? 0.8f : 0.45f), ax, ay);
        place(d, now, bx, by);
        float spread = 1.0f - 0.45f * Smooth(0.0f, 0.5f, now);
        float radius = d.radius * spread * (0.35f + 0.65f * left) * (jet ? 0.8f : 1.0f);
        const float out = Smooth(0.0f, open_to, std::hypot(bx - cx, by - cy) / scale + 0.1f * (d.light - 0.85f));
        const float kept = 1.0f - opened * (1.0f - out);
        canvas.Streak(ax, ay, bx, by, radius * (0.45f + 0.55f * kept) * size, 1.5f * (0.15f + 0.85f * left) * kept, d.light);
    }
    // the wet heart of it, spreading and tearing into shreds; and a thin mist
    float tear = Smooth(0.0f, jet ? 0.4f : 0.42f, time);
    float mist = 0.34f * (1.0f - Smooth(0.15f, 0.85f, time)) * Smooth(0.0f, 0.1f, time);
    float heart_size = jet ? 0.045f + 0.16f * travelled(time) : 0.04f + 0.2f * travelled(time);
    float mist_size = jet ? 0.12f + 0.3f * travelled(time) : 0.12f + 0.24f * travelled(time);
    for (uint32_t y = 0; y < kSpraySize; y++) {
        for (uint32_t x = 0; x < kSpraySize; x++) {
            float u = (float(x) - cx) / size, v = (float(y) - cy) / size;
            float far = jet ? std::hypot(u * 2.0f, v + heart_size * 0.8f) : std::hypot(u, v);
            float haze_far = jet ? std::hypot(u * 1.7f, v + mist_size * 0.9f) : far;
            // the same shreds all along, carried outwards with it
            float carried = (jet ? 2.6f : 2.1f) / heart_size;
            float rough = Rough(u * carried + 7.0f, v * carried + 7.0f, seed);
            float fine = Rough(u * carried * 3.7f, v * carried * 3.7f, seed + 5);
            float solid = rough * 0.62f + fine * 0.38f + 0.42f * (1.0f - far / heart_size);
            float bar = 0.5f + 0.42f * tear;
            float core = (1.0f - tear) * 0.6f + 0.4f;
            core *= tear < 1.0f ? Smooth(bar, bar + 0.2f, solid) * (1.0f + 2.2f * fine) : 0.0f;
            if (far > heart_size * 1.6f) core = 0.0f;
            core *= 1.0f - 0.6f * opened;
            float wisps = Rough(u * 11.0f, v * 11.0f + time * 3.0f, seed + 9);
            float haze = mist * std::exp(-3.0f * (haze_far / mist_size) * (haze_far / mist_size)) *
                         Smooth(0.25f, 0.75f, wisps);
            if (core > 0.002f) canvas.Add(x, y, core, 0.7f + 0.2f * rough);
            if (haze > 0.002f) canvas.Add(x, y, haze, 0.95f);
        }
    }
    return canvas.Finish(1.35f);
}

std::vector<Picture> Spray(bool jet, uint32_t seed) {
    Random r{seed};
    std::vector<Droplet> drops = Fling(r, jet);
    std::vector<Picture> out;
    for (int i = 0; i < game::kSprayFrames; i++) {
        // the first frame is already under way
        float step = 1.0f / float(game::kSprayFrames), time = (float(i) + 0.55f) * step;
        out.push_back(SprayFrame(drops, jet, time, step, seed));
    }
    return out;
}

// A splat: a few torn patches where the most fell, the surface showing between them, and drops around, longer the
// further out they landed. On a body few drops and round ones: hundreds with tails looked scratched into the skin once
// several hits lay over one another.
Picture Splat(uint32_t seed, bool on_body = false) {
    const float torn = on_body ? 0.06f : 0.11f;
    Random r{seed};
    Canvas canvas(kSplatSize, kSplatSize);
    float size = float(kSplatSize), middle = size * 0.5f;
    struct Blob {
        float x, y, radius;
    };
    std::vector<Blob> blobs;
    float lean = r.Unit() * kTurn;  // most of it to one side
    for (int i = 0; i < 13; i++) {
        float a = lean + r.Bell() * 1.5f, d = 0.24f * r.Unit();
        blobs.push_back({std::cos(a) * d, std::sin(a) * d, r.Between(0.011f, 0.036f) * (1.15f - 1.6f * d)});
    }
    for (uint32_t y = 0; y < kSplatSize; y++) {
        for (uint32_t x = 0; x < kSplatSize; x++) {
            float u = (float(x) - middle) / size, v = (float(y) - middle) / size;
            float wu = u + torn * (Rough(u * 17.0f, v * 17.0f, seed + 3) - 0.5f);
            float wv = v + torn * (Rough(u * 17.0f, v * 17.0f, seed + 4) - 0.5f);
            float field = 0.0f;
            for (const Blob& b : blobs) {
                float d2 = ((wu - b.x) * (wu - b.x) + (wv - b.y) * (wv - b.y)) / (b.radius * b.radius);
                field += std::exp(-d2 * 1.1f);
            }
            float rough = Rough(u * 40.0f, v * 40.0f, seed + 7);
            float wet = Smooth(0.3f, 0.46f, field + 0.16f * (rough - 0.5f));
            if (wet > 0.0f) canvas.Add(x, y, wet * (0.55f + 1.3f * Smooth(0.5f, 1.6f, field)), 0.66f + 0.2f * rough);
        }
    }
    for (int i = 0; i < (on_body ? 46 : 760); i++) {
        float a = r.Unit() < 0.6f ? lean + r.Bell() * 1.0f : r.Unit() * kTurn;
        float u = r.Unit();
        float d = 0.05f + 0.41f * std::pow(r.Unit(), 1.6f);
        float radius = (0.0011f + 0.0115f * std::pow(u, 8.0f)) * (1.2f - d);
        // it lands as a drop with its tail ahead of it
        float length = radius * r.Between(0.0f, 1.5f + 12.0f * d), light = r.Between(0.62f, 0.85f);
        if (on_body) radius = radius * 1.2f + 0.0028f, length = 0.0f;
        int parts = length > radius ? 6 : 1;
        for (int k = 0; k < parts; k++) {
            float t = float(k) / 6.0f, at = (d + length * t) * size;
            float x = middle + std::cos(a) * at, y = middle + std::sin(a) * at;
            canvas.Streak(x, y, x, y, radius * (1.0f - 0.8f * t) * size, parts > 1 ? 1.2f : 2.4f, light);
        }
    }
    return canvas.Finish(1.7f);
}

Picture Drop() {
    constexpr uint32_t kWidth = 16, kHeight = 64;
    Picture out{kWidth, kHeight, std::vector<uint8_t>(kWidth * kHeight), std::vector<uint8_t>(kWidth * kHeight)};
    for (uint32_t y = 0; y < kHeight; y++) {
        for (uint32_t x = 0; x < kWidth; x++) {
            float u = (float(x) + 0.5f) / float(kWidth) * 2.0f - 1.0f, v = (float(y) + 0.5f) / float(kHeight);
            float along = Smooth(0.0f, 0.12f, v) * (1.0f - Smooth(0.3f, 1.0f, v));
            float width = 0.75f * (1.0f - 0.6f * v);
            float across = std::exp(-(u * u) / (width * width) * 3.0f) * (1.0f - Smooth(0.75f, 1.0f, std::abs(u)));
            out.alpha[y * kWidth + x] = uint8_t(std::min(along * across * 1.25f, 1.0f) * 255.0f);
            out.grey[y * kWidth + x] = uint8_t(215.0f);
        }
    }
    return out;
}

}  // namespace

game::BloodPictures game::MakeBloodPictures() {
    BloodPictures out;
    out.burst = Spray(false, 0x1234567u);
    out.jet = Spray(true, 0x89ABCDEu);
    for (uint32_t i = 0; i < uint32_t(kSplats); i++) out.splat.push_back(Splat(0x51F15Eu + i * 7919u));
    for (uint32_t i = 0; i < uint32_t(kSplats); i++) out.stain.push_back(Splat(0x51F15Eu + i * 7919u, true));
    out.drop = Drop();
    return out;
}
