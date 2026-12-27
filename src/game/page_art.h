// What the pages on the control rooms' screens are drawn with (control_room_art.cpp, countdown_screens_art.cpp): what moves
// on them, as light on black.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "game/paint.h"

namespace game::paint {

inline constexpr Light kSky{0.27f, 0.67f, 0.93f}, kIce{0.64f, 0.88f, 1.0f}, kWhite{0.93f, 0.97f, 1.0f}, kAmber{0.93f, 0.62f, 0.26f};

inline float Rad(float degrees) { return degrees * kPi / 180; }
inline float Mix(float a, float b, float k) { return a + (b - a) * k; }
// how far it is through a stretch of so many seconds, 0 to 1, again and again
inline float Through(double time, double each, double from = 0) { return float(std::fmod(time + from, each) / each); }
inline float Wave(double time, double each, float from = 0) { return float(0.5 + 0.5 * std::sin((time / each + from) * 2 * kPi)); }

// letters from a place on, or up to it
inline void Type(Screen& s, const std::string& text, float x, float y, float height, float half, Light c, bool ends = false) {
    const float wide = gpu::strokes::TextWidth(text.c_str(), height);
    if (ends) x -= wide;
    Text(s, text, x + wide / 2, y, height, half, c);
    // the strokes have no colon
    const float each = text.size() > 1 ? (wide - height * 4 / 6) / float(text.size() - 1) : 0;
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] != ':') continue;
        for (float off : {-0.2f, 0.2f}) Disc(s, x + height * 2 / 6 + each * float(i), y + height * off, half * 1.3f, c, 5);
    }
}

template <class... Args>
std::string Print(const char* format, Args... args) {
    char text[32];
    std::snprintf(text, sizeof text, format, args...);
    return text;
}

// a beam from a middle, with the light it leaves behind; the angle clockwise from the right
inline void Beam(Screen& s, Area in, float x, float y, float reach, float angle, float behind) {
    const float room = reach + 2;
    s.Add({std::max(in.x0, x - room), std::max(in.y0, y - room), std::min(in.x1 - 1, x + room), std::min(in.y1 - 1, y + room)}, kSky, [&](float px, float py) {
        if (px >= in.x1 || py >= in.y1) return 0.0f;
        const float away = std::hypot(px - x, py - y);
        if (away > reach) return 0.0f;
        const float past = Wrap(angle - std::atan2(py - y, px - x));
        if (past > behind) return 0.9f * Clamp(1.2f - (kTurn - past) * away);  // the edge it goes ahead with
        const float k = 1 - past / behind;
        return 0.42f * k * k * std::min((reach - away) / 6, 1.0f) + 0.9f * Clamp(1.2f - past * away * 0.7f);
    });
}

// how bright what the beam met still is: 1 as it passes, then less and less
inline float Left(float angle, float at, float behind) {
    const float past = Wrap(angle - at);
    return past < behind ? 1 - past / behind : 0;
}

// the screen stretched over a square picture, a texture's
inline Image Fitted(const Screen& s, uint32_t side) {
    Image out{side, side, std::vector<uint32_t>(size_t(side) * side)};
    const auto along = [side](uint32_t i, int size) { return std::clamp((float(i) + 0.5f) * float(size) / float(side) - 0.5f, 0.0f, float(size - 1)); };
    const auto byte = [](float v) { return uint32_t(Clamp(v) * 255 + 0.5f); };
    // no light at the picture's very edge, which the screen's other edge would show
    std::fill(out.px.begin(), out.px.end(), 0xFF000000u);
    for (uint32_t y = 1; y + 1 < side; y++) {
        const float down = along(y, s.h), v = down - std::floor(down);
        const Light* upper = &s.px[size_t(down) * s.w];
        const Light* lower = &s.px[std::min(size_t(down) + 1, size_t(s.h - 1)) * s.w];
        for (uint32_t x = 1; x + 1 < side; x++) {
            const float across = along(x, s.w), u = across - std::floor(across);
            const size_t l = size_t(across), r = std::min(l + 1, size_t(s.w - 1));
            const auto mix = [&](float Light::*c) { return Mix(Mix(upper[l].*c, upper[r].*c, u), Mix(lower[l].*c, lower[r].*c, u), v); };
            out.px[size_t(y) * side + x] = 0xFF000000u | byte(mix(&Light::r)) << 16 | byte(mix(&Light::g)) << 8 | byte(mix(&Light::b));
        }
    }
    return out;
}

}  // namespace game::paint
