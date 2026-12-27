// Pictures drawn by the program: light added up on a black screen, lines with a glow, and letters of strokes. The gadgets'
// screens (gadget_art.h) and the terminals' (terminal_art.h) are made with it.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "d3d/strokes.h"

namespace game::paint {

struct Image {
    uint32_t width = 0, height = 0;
    std::vector<uint32_t> px;  // A8R8G8B8
};

using gpu::strokes::Pt;
using gpu::strokes::Segment;

constexpr float kPi = 3.14159265f, kTurn = 2 * kPi;

struct Light {
    float r, g, b;
};
inline Light operator*(Light c, float k) { return {c.r * k, c.g * k, c.b * k}; }

constexpr Light kGold{0.96f, 0.64f, 0.22f};
constexpr Light kPale{1.0f, 0.88f, 0.60f};
constexpr Light kDeep{0.55f, 0.31f, 0.08f};

inline float Clamp(float v) { return std::clamp(v, 0.0f, 1.0f); }
inline float Ease(float v) {
    v = Clamp(v);
    return v * v * (3 - 2 * v);
}
inline float Wrap(float a) { return a - kTurn * std::floor(a / kTurn); }
// the same for the same numbers, 0 to 1
inline float Chance(uint32_t a, uint32_t b) {
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA6Bu;
    h = (h ^ h >> 15) * 0xC2B2AE35u;
    return float((h ^ h >> 13) & 0xFFFF) / 65535.0f;
}

struct Area {
    float x0, y0, x1, y1;
};

// how many pixels one of the screen's units has across, of the screen this thread draws now
inline thread_local float t_fine = 1;

// light is added up on it. One may be drawn finer: its shapes and edges stay as they are in its own units
struct Screen {
    int w, h;  // pixels
    float fine;
    std::vector<Light> px;
    Screen(int width, int height, int scale = 1)
        : w(width * scale), h(height * scale), fine(float(scale)), px(size_t(w) * h, Light{0, 0, 0}) {
        t_fine = fine;
    }

    // how much of the light each pixel within takes
    template <class Share>
    void Add(Area a, Light c, Share share) {
        int x0 = std::max(0, int(a.x0 * fine)), y0 = std::max(0, int(a.y0 * fine));
        int x1 = std::min(w, int(a.x1 * fine) + 2), y1 = std::min(h, int(a.y1 * fine) + 2);
        const float unit = 1 / fine;
        for (int y = y0; y < y1; y++) {
            for (int x = x0; x < x1; x++) {
                float k = share((float(x) + 0.5f) * unit, (float(y) + 0.5f) * unit);
                if (k <= 0) continue;
                Light& p = px[size_t(y) * w + x];
                p.r += c.r * k, p.g += c.g * k, p.b += c.b * k;
            }
        }
    }
};

inline float Edge(float distance) { return Clamp(0.5f - distance * t_fine); }

inline float ToSegment(float x, float y, const Segment& s) {
    float dx = s.b.x - s.a.x, dy = s.b.y - s.a.y, l = dx * dx + dy * dy;
    float t = l > 0 ? Clamp(((x - s.a.x) * dx + (y - s.a.y) * dy) / l) : 0;
    return std::hypot(x - s.a.x - dx * t, y - s.a.y - dy * t);
}

// lines half thick each side, with a glow round them
inline void Lines(Screen& s, const std::vector<Segment>& lines, float half, Light c) {
    constexpr float kGlow = 7, kFar = 1e9f;
    thread_local std::vector<float> nearest;  // how far each pixel is from the lines; kFar past their glow
    nearest.resize(s.px.size(), kFar);
    const float room = half + kGlow, fine = s.fine, unit = 1 / fine;
    int left = s.w, top = s.h, right = 0, bottom = 0;
    for (const Segment& l : lines) {
        int x0 = std::max(0, int((std::min(l.a.x, l.b.x) - room) * fine)), x1 = std::min(s.w, int((std::max(l.a.x, l.b.x) + room) * fine) + 2);
        int y0 = std::max(0, int((std::min(l.a.y, l.b.y) - room) * fine)), y1 = std::min(s.h, int((std::max(l.a.y, l.b.y) + room) * fine) + 2);
        for (int y = y0; y < y1; y++) {
            for (int x = x0; x < x1; x++) {
                float& d = nearest[size_t(y) * s.w + x];
                d = std::min(d, ToSegment((float(x) + 0.5f) * unit, (float(y) + 0.5f) * unit, l));
            }
        }
        left = std::min(left, x0), right = std::max(right, x1), top = std::min(top, y0), bottom = std::max(bottom, y1);
    }
    for (int y = top; y < bottom; y++) {
        for (int x = left; x < right; x++) {
            size_t i = size_t(y) * s.w + x;
            float d = nearest[i] - half;
            nearest[i] = kFar;
            if (d >= kGlow) continue;
            float glow = Clamp(1 - d / kGlow), k = Edge(d) + (d > 0 ? 0.16f * glow * glow : 0);
            Light& p = s.px[i];
            p.r += c.r * k, p.g += c.g * k, p.b += c.b * k;
        }
    }
}

inline void Line(Screen& s, float x0, float y0, float x1, float y1, float half, Light c) {
    Lines(s, {{{x0, y0}, {x1, y1}}}, half, c);
}

// a part of a circle, from an angle on for a length of it, clockwise from the right
inline void Arc(Screen& s, float cx, float cy, float r, float from, float length, float half, Light c) {
    if (length <= 0) return;
    float room = r + half + 1;
    s.Add({cx - room, cy - room, cx + room, cy + room}, c, [&](float x, float y) {
        float d = std::fabs(std::hypot(x - cx, y - cy) - r) - half;
        if (d > 0.5f) return 0.0f;
        bool in = length >= kTurn || Wrap(std::atan2(y - cy, x - cx) - from) <= length;
        return in ? Edge(d) : 0.0f;
    });
}

inline void Disc(Screen& s, float cx, float cy, float r, Light c, float glow = 5) {
    s.Add({cx - r - glow, cy - r - glow, cx + r + glow, cy + r + glow}, c, [&](float x, float y) {
        float d = std::hypot(x - cx, y - cy) - r;
        float g = glow > 0 ? Clamp(1 - d / glow) : 0;
        return Edge(d) + (d > 0 ? 0.3f * g * g : 0);
    });
}

inline float BoxDistance(float x, float y, const Area& a, float corner) {
    float dx = std::fabs(x - (a.x0 + a.x1) / 2) - (a.x1 - a.x0) / 2 + corner;
    float dy = std::fabs(y - (a.y0 + a.y1) / 2) - (a.y1 - a.y0) / 2 + corner;
    return std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) - corner;
}

inline void Box(Screen& s, Area a, float corner, Light c) {
    s.Add({a.x0 - 1, a.y0 - 1, a.x1 + 1, a.y1 + 1}, c, [&](float x, float y) { return Edge(BoxDistance(x, y, a, corner)); });
}

inline void Frame(Screen& s, Area a, float corner, float half, Light c) {
    s.Add({a.x0 - 3, a.y0 - 3, a.x1 + 3, a.y1 + 3}, c,
          [&](float x, float y) { return Edge(std::fabs(BoxDistance(x, y, a, corner)) - half); });
}

inline void Text(Screen& s, const std::string& text, float cx, float cy, float height, float half, Light c) {
    Lines(s, gpu::strokes::TextStrokes(text.c_str(), cx, cy, height), half, c);
}

// covers what is under it, all of it or a part
inline void Cover(Screen& s, Area a, float corner, Light c, float part = 1) {
    const float unit = 1 / s.fine;
    int x0 = std::max(0, int(a.x0 * s.fine) - 1), y0 = std::max(0, int(a.y0 * s.fine) - 1);
    int x1 = std::min(s.w, int(a.x1 * s.fine) + 2), y1 = std::min(s.h, int(a.y1 * s.fine) + 2);
    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            float k = part * Edge(BoxDistance((float(x) + 0.5f) * unit, (float(y) + 0.5f) * unit, a, corner));
            Light& p = s.px[size_t(y) * s.w + x];
            p = {p.r + (c.r - p.r) * k, p.g + (c.g - p.g) * k, p.b + (c.b - p.b) * k};
        }
    }
}

}  // namespace game::paint
