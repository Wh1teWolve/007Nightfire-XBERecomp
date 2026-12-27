#include "game/countdown_screens_art.h"

#include <array>
#include <cmath>
#include <iterator>
#include <string>
#include <vector>

#include "game/page_art.h"

namespace {

using namespace game::paint;

constexpr Light kRed{1.0f, 0.34f, 0.26f};
constexpr Light kWarm{0.95f, 0.44f, 0.04f};  // amber once it is added to the pages' blue
constexpr float kFlight[][2] = {{-8, -5}, {-8, 11}, {10, -13}, {10, 10}, {26, -10}, {27, 7}, {42, -3}, {43, 13}};

bool Lit(double time, double each, double share = 0.6) { return std::fmod(time, each) < each * share; }

// a row of cells, so many of them lit
void Cells(Screen& s, float x, float y0, float y1, float each, float wide, int count, Light c) {
    for (int i = 0; i < count; i++) Box(s, {x + each * float(i), y0, x + each * float(i) + wide, y1}, 0.5f, c);
}

void Diamond(Screen& s, float x, float y, float r, Light c) {
    s.Add({x - r - 1, y - r - 1, x + r + 1, y + r + 1}, c, [&](float px, float py) { return Edge((std::fabs(px - x) + std::fabs(py - y) - r) * 0.7f); });
}

// from a place on, wider and fainter
void Pulse(Screen& s, float x, float y, float r, float more, float half, float through, Light c) {
    Arc(s, x, y, r + more * through, 0, kTurn, half, c * (1 - through));
}

// how bright a thing at an angle is that the beam passed, never all dark
float Swept(float angle, float at, float all) { return angle >= at ? 1 - 0.7f * (angle - at) / (all - at) : 0.3f; }

void Launch(Screen& s, double t) {
    // it ticks down for itself, and begins again when it would have run out
    constexpr int kFrom = 8 * 60 + 42;
    const int left = kFrom - int(std::fmod(t, double(kFrom)));
    Type(s, Print("T-%02d:%02d", left / 60, left % 60), 32, 121, 51, 4.4f, kWhite);
    if (Lit(t, 1)) Box(s, {33, 289, 41, 297}, 1, kWarm);
    // the site, and what flies its way from there to the station
    constexpr float kX = 404, kY = 520, kR = 262;
    const auto way = [&](float u) {
        const float a = Rad(-133 + 71 * u), up = kR + 92 * (1 - std::pow(1 - u, 2.3f));
        return Pt{kX + up * std::cos(a), kY + up * std::sin(a)};
    };
    const Pt site = way(0), at = way(Ease(Through(t, 9)));
    Pulse(s, site.x, site.y, 12, 16, 1.0f, Through(t, 2), kWarm);
    Disc(s, at.x, at.y, 4, kWarm, 10);
}

void Sweep(Screen& s, double t) {
    constexpr float kX = 66, kY = 168, kEnd = kPi / 2;
    const float angle = Mix(-kPi / 2, kPi * 0.95f, Through(t, 4.5, 1.9));
    Beam(s, {59, 15, 371, 329}, kX, kY, 400, angle, std::min(0.8f, angle + kPi / 2 + 0.02f));
    for (const auto& g : kFlight) {
        const float x = 250 + g[0] * 1.25f, y = 122 + g[1] * 1.25f;
        Disc(s, x, y, 3, kWhite * Swept(angle, std::atan2(y - kY, x - kX), kEnd * 1.9f), 6);
    }
    const float seen = Lit(t, 0.9) ? 1.0f : 0.25f;
    Diamond(s, 292, 234, 10, kWarm * seen), Line(s, 282, 234, 252, 224, 0.9f, kWarm * 0.8f);
    Disc(s, 415, 328, 5, kWarm * (0.3f + 0.7f * Wave(t, 1.4)), 6);
    if (Lit(t, 1.1)) Box(s, {462, 400, 476, 442}, 1, kIce * 0.9f);
}

void Locks(Screen& s, double t) {
    // what the locks tell one another
    constexpr float kWays[][4] = {{74, 104, 200, 104}, {74, 206, 200, 206}, {74, 308, 200, 308}, {74, 104, 74, 206}, {200, 104, 200, 206}, {74, 206, 74, 308}};
    for (size_t i = 0; i < std::size(kWays); i++) {
        const auto& w = kWays[i];
        const float u = 0.30f + 0.40f * Through(t, 1.6 + 0.3 * double(i % 3), 0.5 * double(i));
        Disc(s, Mix(w[0], w[2], u), Mix(w[1], w[3], u), 3.2f, kWhite, 6);
    }
    Pulse(s, 322, 262, 35, 14, 1.4f, Through(t, 1.8), kWarm);
    for (int i = 0; i < 5; i++) {
        const double step = std::floor(t / 1.3);
        const float k = Ease(float(t / 1.3 - step) * 2), a = Chance(uint32_t(step), uint32_t(i)), b = Chance(uint32_t(step) + 1, uint32_t(i));
        Box(s, {390, 258 + 20 * float(i), 390 + 108 * (0.4f + 0.6f * Mix(a, b, k)), 270 + 20 * float(i)}, 0.5f, kIce * 0.8f);
    }
}

void Camera(Screen& s, double t) {
    const Light net = kIce * 0.24f, mark = kWhite * 0.85f;
    for (int i = 1; i < 4; i++) Line(s, 7 + 124.5f * float(i), 7, 7 + 124.5f * float(i), 265, 0.4f, net);
    Line(s, 7, 136, 505, 136, 0.4f, net);
    for (const auto& [x, y, u, v] : {std::array{22.0f, 22.0f, 1.0f, 1.0f}, {490, 22, -1, 1}, {22, 250, 1, -1}, {490, 250, -1, -1}})
        Lines(s, {{{x + u * 22, y}, {x, y}}, {{x, y}, {x, y + v * 22}}}, 1.3f, mark);
    Arc(s, 256, 136, 17, 0, kTurn, 0.8f, mark * 0.8f);
    for (float x : {231.0f, 265.0f}) Line(s, x, 136, x + 16, 136, 0.8f, mark * 0.8f);
    Type(s, "CAM 12", 36, 40, 17, 1.4f, kWhite);
    Type(s, "WALKWAY", 36, 234, 13, 1.1f, kWhite);
    Type(s, "REC", 478, 40, 15, 1.3f, kWhite, true);
    if (Lit(t, 1.2)) Disc(s, 420, 40, 6, kRed, 8);
}

void Air(Screen& s, double t) {
    constexpr float kX = 256, kY = 336, kR = 291;
    const float angle = Mix(-kPi, 0, Through(t, 3.8, 2.7));
    Beam(s, {0, 0, 512, kY}, kX, kY, kR, angle, std::min(0.77f, angle + kPi + 0.02f));
    for (const auto& g : kFlight) {
        const float x = kX + 20 + g[0] * 1.35f, y = kY - 196 + g[1] * 1.35f;
        Disc(s, x, y, 3.6f, kWhite * Swept(angle, std::atan2(y - kY, x - kX), 0.01f), 7);
    }
    Diamond(s, 128, 228, 11, kWarm * (Lit(t, 0.9) ? 1.0f : 0.25f)), Line(s, 142, 233, 172, 244, 1.2f, kWarm * 0.8f);
}

void Power(Screen& s, double t) {
    constexpr float kLoad[] = {8, 9, 7};
    for (int i = 0; i < 3; i++) {
        const int lit = int(kLoad[i] - (Chance(uint32_t(t / 0.6), uint32_t(i)) > 0.75f ? 1 : 0));
        Cells(s, 384, 157 + 27 * float(i), 174 + 27 * float(i), 12.8f, 9.5f, lit, kIce * 0.8f);
    }
    Disc(s, 490, 262, 6, kWhite * (0.25f + 0.75f * Wave(t, 1.6)), 7);
    // the sign's own hum
    Frame(s, {20, 62, 318, 362}, 1, 2.5f, kSky * (0.35f * Wave(t, 2.4)));
}

void NoPower(Screen& s, double t) {
    const float k = Lit(t, 1.1, 0.5) ? 1.0f : 0.0f;
    Frame(s, {77, 187, 261, 237}, 2, 3.4f, kRed * k), Box(s, {77, 187, 261, 237}, 2, kRed * (0.35f * k));
    Frame(s, {20, 62, 318, 362}, 1, 2.5f, kRed * (0.5f * Wave(t, 1.1)));
}

void Target(Screen& s, double t) {
    constexpr float kX0 = 16, kY0 = 60, kW = 480, kH = 232, kX = kX0 + kW * 0.545f, kY = kY0 + kH * 0.27f;
    // a satellite on its way over the map
    const float u = Through(t, 26, 8), x = std::clamp(kX0 + kW * u, kX0 + 18, kX0 + kW - 18), y = kY0 + kH * 0.44f + kH * 0.30f * std::sin(kTurn * (u - 0.12f));
    Box(s, {x - 6, y - 6, x + 6, y + 6}, 1, kWhite);
    for (float side : {-12.0f, 12.0f}) Box(s, {x + side - 5, y - 4, x + side + 5, y + 4}, 0.5f, kIce);
    Pulse(s, kX, kY, 9, 18, 1.1f, Through(t, 1.7), kWarm);
    // it looks, has it for a while, and begins again
    const float found = Through(t, 9);
    const int lit = int(16 * Clamp(found * 1.25f));
    Cells(s, 180, 334, 356, 11.4f, 8.5f, lit, kIce * 0.85f);
    if (Lit(t, 0.8)) Box(s, {318, 372, 332, 386}, 1, kWarm);
}

void Plan(Screen& s, double t) {
    // the guard who walks his round and back
    constexpr Pt kWay[] = {{48, 180}, {262, 180}, {262, 350}, {120, 350}};
    float all = 0, there = 0;
    for (size_t i = 0; i + 1 < std::size(kWay); i++) all += std::hypot(kWay[i + 1].x - kWay[i].x, kWay[i + 1].y - kWay[i].y);
    const float through = Through(t, 44, 6), go = all * (through < 0.5f ? through * 2 : 2 - through * 2);
    for (size_t i = 0; i + 1 < std::size(kWay); i++) {
        const Pt a = kWay[i], b = kWay[i + 1];
        const float l = std::hypot(b.x - a.x, b.y - a.y), k = (go - there) / l;
        if (k >= 0 && k <= 1) {
            Disc(s, Mix(a.x, b.x, k), Mix(a.y, b.y, k), 7.5f, kWhite, 12);
            break;
        }
        there += l;
    }
    Arc(s, 184, 270, 23, 0, kTurn, 1.5f, kWarm * (Lit(t, 0.9) ? 1.0f : 0.3f));
    Pulse(s, 184, 270, 23, 22, 1.0f, Through(t, 1.8), kWarm);
}

void Silo(Screen& s, double t) {
    constexpr float kMarks[] = {132, 197, 318};
    const int now = int(std::fmod(t / 2.2, 3));
    Pulse(s, 296, kMarks[now], 11, 9, 1.2f, Through(t, 2.2), kWhite);
    Line(s, 192, kMarks[now], 284, kMarks[now], 0.8f, kIce * (0.8f * (1 - Through(t, 2.2))));
    const int full = 4 + int(Through(t, 14) * 7);
    Cells(s, 362, 174, 194, 12.4f, 9, std::min(full, 10), kIce * 0.85f);
    // the doors' lamps
    for (float side : {-1.0f, 1.0f}) Box(s, {170 + side * 50 - 42, 68, 170 + side * 50 + 42, 84}, 0.5f, kWarm * (0.35f * Wave(t, 1.2)));
}

void Signal(Screen& s, double t) {
    // what is heard now
    std::vector<Segment> lines;
    const auto heard = [&](float u) {
        const auto part = [&](float at, float wide, float each, float high) {
            const float d = (u - at) / wide;
            return high * std::exp(-d * d) * std::sin(u * each - float(t) * 7);
        };
        const float swell = 0.75f + 0.25f * std::sin(float(t) * 1.3f);
        const float v = part(0.33f, 0.10f, 150, 0.92f * swell) + part(0.72f, 0.06f, 210, 0.6f) + 0.05f * std::sin(u * 61 + float(t) * 9) + 0.04f * std::sin(u * 337 - float(t) * 23);
        return 113 - 46 * v;
    };
    constexpr int kSteps = 175;
    for (int i = 0; i < kSteps; i++) {
        const float a = float(i) / kSteps, b = float(i + 1) / kSteps;
        lines.push_back({{22 + 348 * a, heard(a)}, {22 + 348 * b, heard(b)}});
    }
    Lines(s, lines, 1.1f, kWhite);
    // and what was before, further down the longer ago
    constexpr int kWide = 176, kTall = 92;
    constexpr double kRow = 0.11;
    const double row = std::floor(t / kRow);
    std::vector<float> cells(size_t(kWide) * kTall);
    const auto line = [](float u, float at, float wide) { return std::exp(-(u - at) * (u - at) / (wide * wide)); };
    for (int y = 0; y < kTall; y++) {
        const double then = row - y;
        const float v = float(std::fmod(then, 4096.0)) / float(kTall);
        for (int x = 0; x < kWide; x++) {
            const float u = float(x) / kWide, n = Chance(uint32_t(int64_t(then) & 0xFFFFFF), uint32_t(x));
            cells[size_t(y) * kWide + x] = 0.26f * n * n * n + line(u, 0.33f + 0.035f * std::sin(v * 9), 0.012f) + 0.75f * (std::fmod(v * 7, 1.0f) < 0.7f ? 1 : 0.15f) * line(u, 0.72f - 0.05f * std::sin(v * 2), 0.010f) +
                                           0.7f * (std::fmod(v * 16, 1.0f) < 0.5f ? 1 : 0.1f) * line(u, 0.16f, 0.006f) + 0.35f * line(u, 0.54f + 0.02f * std::sin(v * 23), 0.02f);
        }
    }
    const auto over = [&](Light c, auto shade) {
        s.Add({22, 178, 369, 357}, c, [&](float x, float y) {
            const float cx = std::clamp((x - 21) / 2 - 0.5f, 0.0f, kWide - 1.01f), cy = std::clamp((y - 177) / 2 - 0.5f, 0.0f, kTall - 1.01f);
            const size_t i = size_t(cy) * kWide + size_t(cx);
            const float u = cx - std::floor(cx), v = cy - std::floor(cy);
            return shade(Clamp(Mix(Mix(cells[i], cells[i + 1], u), Mix(cells[i + kWide], cells[i + kWide + 1], u), v)));
        });
    };
    over(kSky, [](float v) { return std::min(v * 1.6f, 0.9f); });
    over(kWhite, [](float v) { return Clamp((v - 0.5f) * 1.5f); });
    for (float side : {-17.0f, 17.0f}) Line(s, 136.2f + side, 178, 136.2f + side, 358, 0.8f, kWarm * 0.85f);
    for (int i = 6; i < 7 + int(1.99f * Wave(t, 2.6)); i++) Box(s, {400 + 11 * float(i), 150 - 6.6f * float(i), 408 + 11 * float(i), 160}, 0.5f, kIce * 0.8f);
    Disc(s, 407, 287, 5.5f, kWarm * (Lit(t, 1) ? 1.0f : 0.2f), 6);
}

struct Drawn {
    int wide, tall;
    void (*draw)(Screen&, double);
};
constexpr Drawn kDrawn[] = {{640, 473, Launch}, {512, 465, Sweep}, {512, 379, Locks}, {512, 379, Camera}, {512, 379, Air}, {512, 379, Power},
                            {512, 379, NoPower}, {512, 410, Target}, {512, 410, Plan}, {512, 410, Silo}, {512, 379, Signal}};
static_assert(std::size(kDrawn) == game::countdown_art::kPages);

}  // namespace

game::paint::Image game::countdown_art::Moving(Page page, double time) {
    const Drawn& d = kDrawn[page];
    Screen s(d.wide, d.tall);
    d.draw(s, time);
    return Fitted(s, kSide);
}

game::paint::Image game::countdown_art::Static(double time) {
    // the picture goes round: a band that leaves it below comes in again above
    constexpr float kBand = 0.10f, kSnow = 0.15f;
    const float band = Through(time, 9);
    const uint32_t now = uint32_t(int64_t(time * 60) & 0xFFFFFF);
    Image out{kStaticSide, kStaticSide, std::vector<uint32_t>(size_t(kStaticSide) * kStaticSide)};
    for (uint32_t y = 0; y < kStaticSide; y++) {
        float d = std::fabs((float(y) + 0.5f) / kStaticSide - band);
        d = std::min(d, 1 - d) / kBand;
        const float lit = 0.16f * std::exp(-d * d), torn = 0.05f * Chance(now, y + 1000);
        for (uint32_t x = 0; x < kStaticSide; x++) {
            const float n = Chance(now + y * 7919, x), v = lit * (0.7f + 0.6f * n) + kSnow * n * n * n + torn;
            out.px[size_t(y) * kStaticSide + x] = 0xFF000000u | uint32_t(Clamp(v) * 255 + 0.5f) * 0x010101u;
        }
    }
    return out;
}
