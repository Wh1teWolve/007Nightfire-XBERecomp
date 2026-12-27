#include "game/control_room_art.h"

#include <iterator>
#include <string>

#include "game/page_art.h"

namespace {

using namespace game::paint;
using game::control_room_art::Moment;

constexpr int kWide = 512, kTall = 430;

void Bars(Screen& s, Area a, int count, float gap, double time, float each, Light c) {
    const float wide = (a.x1 - a.x0 + gap) / float(count);
    for (int i = 0; i < count; i++) {
        const double step = std::floor(time / each);
        const uint32_t now = uint32_t(step);
        const float k = float(time / each - step), high = Mix(Chance(now, uint32_t(i)), Chance(now + 1, uint32_t(i)), Ease(k));
        const float x = a.x0 + wide * float(i);
        Box(s, {x, a.y1 - (a.y1 - a.y0) * (0.15f + 0.85f * high), x + wide - gap, a.y1}, 0.5f, c);
    }
}

// ---- the pages

void Sonar(Screen& s, const Moment& m) {
    constexpr float kX = 172, kY = 236, kReach = 158, kBehind = 2.4f;
    constexpr struct {
        float bearing, away;
    } kHeard[] = {{-62, 0.56f}, {24, 0.74f}, {139, 0.43f}, {203, 0.82f}};
    const float angle = Through(m.time, 7) * kTurn;
    Beam(s, {0, 60, 346, 414}, kX, kY, kReach - 1, angle, kBehind);
    for (size_t i = 0; i < std::size(kHeard); i++) {
        const float at = Rad(kHeard[i].bearing), left = Left(angle, Wrap(at), kTurn * 0.9f);
        Disc(s, kX + std::cos(at) * kReach * kHeard[i].away, kY + std::sin(at) * kReach * kHeard[i].away, 3, kWhite * (0.15f + 0.85f * left), 7);
        Box(s, {353, 84 + 22 * float(i), 356, 100 + 22 * float(i)}, 0.5f, kIce * left);
    }
    Bars(s, {364, 342, 494, 410}, 18, 2, m.time, 0.8f, kSky * 0.85f);
}

void Target(Screen& s, const Moment& m) {
    constexpr float kX = 66, kY = 146, kR = 100, kL = 138, kRight = 290, kCy = 324;
    constexpr float kPlaces[][2] = {{0.275f, 0.28f}, {0.497f, 0.20f}, {0.835f, 0.31f}};
    constexpr double kEach = 6;
    const int chosen = int(std::fmod(m.time / kEach, 3));
    const float through = Through(m.time, kEach);
    // the time left for it, round and in figures, and what is ready of it
    s.Add({kX - 31, kY - 31, kX + 31, kY + 31}, kSky * 0.62f, [&](float x, float y) {
        const float away = std::hypot(x - kX, y - kY);
        return away < 30 && Wrap(std::atan2(y - kY, x - kX) + kPi / 2) < kTurn * (1 - through) ? Clamp(30 - away) : 0.0f;
    });
    Text(s, Print("%04.1f S", (1 - through) * kEach), kX, 196, 9, 0.7f, kIce);
    for (int i = 0; i < 24 && float(i) < 17 + 7 * std::sin(float(m.time) * 0.7f); i++) Box(s, {124 + 15 * float(i), 12, 134 + 15 * float(i), 24}, 0.5f, kSky * 0.6f);
    const float row = 130 + 31 * float(chosen);
    Box(s, {116, row - 13, 270, row + 13}, 2, kSky * 0.34f);
    Disc(s, 258, row, 3.4f, kWhite * (0.4f + 0.6f * Wave(m.time, 0.8)), 6);
    // its place on the chart
    const float y = kCy - kR + 2 * kR * kPlaces[chosen][1], half = std::sqrt(kR * kR - (y - kCy) * (y - kCy));
    const float x = kL - half + (kRight - kL + 2 * half) * kPlaces[chosen][0], settled = Ease(through * 6), ring = 13 + 40 * (1 - settled);
    for (int i = 0; i < 4; i++) Arc(s, x, y, ring, Rad(20 + 90 * float(i) + 60 * (1 - settled)), Rad(55), 0.8f, kWhite * (0.3f + 0.7f * settled));
    Disc(s, x, y, 3, kWhite, 5);
    const Light line = kWhite * (0.42f * settled);
    Line(s, x, kCy - kR + 8, x, y - ring, 0.4f, line), Line(s, x, y + ring, x, kCy + kR, 0.4f, line);
    Line(s, 40, y, x - ring, y, 0.4f, line), Line(s, x + ring, y, 388, y, 0.4f, line);
    Type(s, Print("%02d%c%02d", m.hour, std::fmod(m.time, 1.0) < 0.6 ? ':' : ' ', m.minute), 420, 288, 16, 1.0f, kIce);
    constexpr const char* kNames[] = {"A", "B", "C"};
    Text(s, kNames[chosen], 458, 378, 58, 4.6f, Light{0.42f, 0.86f, 1.0f} * (0.55f + 0.45f * settled));
}

void Radar(Screen& s, const Moment& m, Area box, float x, float y, float z, double each, double from) {
    constexpr float kGroup[][2] = {{-8, -5}, {-8, 11}, {10, -13}, {10, 10}, {26, -10}, {27, 7}, {42, -3}, {43, 13}};
    constexpr float kBehind = 1.7f;
    // from above it to below; it leaves its light as it goes on behind the picture
    const float angle = Mix(-kPi / 2, kPi * 0.95f, Through(m.time, each, from));
    Beam(s, {box.x0 + 1, box.y0 + 1, box.x1 - 1, box.y1 - 1}, x, y, 256 * z, angle, std::min(kBehind, angle + kPi / 2 + 0.02f));
    const float gx = x + 152 * z, gy = y - 42 * z, sx = x + 78 * z, sy = y - 22 * z;
    for (const auto& g : kGroup) {
        const float px = gx + g[0] * z, py = gy + g[1] * z, at = std::atan2(py - y, px - x);
        const float left = angle >= at ? 1 - 0.75f * (angle - at) / (kPi * 0.95f - at) : 0.25f;
        Disc(s, px, py, 2.6f * std::pow(z, 0.6f), kWhite * left, 6);
    }
    // what the station sends them
    const float go = Through(m.time, 1.0);
    for (int i = -1; i < 12; i++) {
        const float u = Clamp((float(i) + go) / 12), v = Clamp((float(i) + go + 0.5f) / 12), ex = gx - 16 * z, ey = gy + 6 * z;
        if (v > u) Line(s, sx + (ex - sx) * u, sy + (ey - sy) * u, sx + (ex - sx) * v, sy + (ey - sy) * v, 0.5f, kWhite * 0.8f);
    }
}

void Code(Screen& s, const Moment& m) {
    Radar(s, m, {56, 14, 356, 306}, 62, 158, 1, 4, 0);
    for (int i = 0; i <= int(Through(m.time, 4) * 8); i++) Box(s, {48 + 16 * float(i), 335, 59 + 16 * float(i), 343}, 1, kIce * 0.55f);
    Bars(s, {432, 84, 500, 142}, 4, 7, m.time, 0.9f, kSky * 0.9f);
    if (std::fmod(m.time, 1.2) < 0.7) Box(s, {388, 380, 400, 408}, 1, kIce * 0.9f);
}

void Alone(Screen& s, const Moment& m) { Radar(s, m, {14, 12, 498, 418}, 26, 215, 1.66f, 6, 2.5); }

void Bay(Screen& s, const Moment& m) {
    constexpr float kX = 120;
    constexpr double kEach = 90, kFilled = 60;  // seconds: the whole of it, and until its tanks are full
    constexpr int kSteps = 8;
    constexpr float kTanks[][2] = {{208, 262}, {270, 314}, {322, 352}};
    const double now = std::fmod(m.time, kEach);
    const int left = int(std::max(0.0, 14 * 60 + 40 - now));
    Type(s, Print("-00:%02d:%02d", left / 60, left % 60), 250, 97, 28, 2.0f, kWhite);
    for (int i = 0; i < kSteps; i++) {
        const float y = 142 + 24 * float(i), done = float(now - 5 - 7 * i);
        if (done > 0) Box(s, {253, y - 4, 261, y + 4}, 1, kIce * Clamp(done * 2)), Type(s, "GO", 496, y, 10, 0.8f, kIce * Clamp(done * 2), true);
        else if (done > -7) Box(s, {253, y - 4, 261, y + 4}, 1, kAmber * (std::fmod(m.time, 0.8) < 0.45 ? 0.9f : 0.1f));
    }
    for (int i = 0; i < 3; i++) {
        const float full = Clamp(float(now / kFilled) * (1.35f - 0.15f * float(i))) * 0.97f, y0 = kTanks[i][0], y1 = kTanks[i][1];
        Box(s, {266, 364 + 17 * float(i), 266 + 230 * full, 374 + 17 * float(i)}, 1, kSky * 0.8f);
        const float top = y1 - (y1 - y0) * full;
        if (full > 0.02f) Box(s, {kX - 15, top, kX + 15, y1 - 1}, 0.5f, kSky * 0.42f);
        if (full < 0.97f) Box(s, {kX - 15, top, kX + 15, top + 1.6f}, 0.5f, kWhite * 0.8f);
    }
    Disc(s, 43, 66, 3, kAmber * Wave(m.time, 1.6), 10);
}

void Power(Screen& s, const Moment& m) {
    for (int i = 0; i < 2; i++) {
        const float x = 116 + 280 * float(i), y = 160;
        const float k = 0.62f + 0.08f * float(i) + 0.035f * std::sin(float(m.time) * 0.5f + float(i) * 2) + 0.008f * std::sin(float(m.time) * 3.1f + float(i));
        const float at = Rad(150 + 240 * k);
        Arc(s, x, y, 70, Rad(150), Rad(240 * k), 5, kSky * 0.6f);
        Line(s, x + std::cos(at) * 10, y + std::sin(at) * 10, x + std::cos(at) * 76, y + std::sin(at) * 76, 1.7f, kWhite);
        Disc(s, x, y, 8, kIce, 4);
        Text(s, Print("%.1f MW", k * 6), x, y + 42, 15, 1.3f, kWhite);
    }
    Disc(s, 256, 160, 10, kIce * (0.35f + 0.5f * Wave(m.time, 2)), 10);
    for (int i = 0; i < 6; i++) {
        const float x = 62 + 78 * float(i), load = 0.35f + 0.4f * Chance(uint32_t(i), 3) + 0.1f * std::sin(float(m.time) * (0.25f + 0.07f * float(i)) + float(i));
        for (int n = 0; n < 10 && float(n) < load * 10; n++) Box(s, {x - 16, 376 - 10.6f * float(n), x + 16, 383.6f - 10.6f * float(n)}, 1, (n > 7 ? kAmber : kSky) * 0.8f);
    }
}

void Weather(Screen& s, const Moment& m) {
    // rain that goes round the low, in bands, and the wind round both
    constexpr float kX = 150, kY = 170;
    const float turned = float(m.time) * -0.10f;
    s.Add({24, 56, 330, 340}, kSky, [&](float x, float y) {
        const float dx = (x - kX) / 1.3f, dy = y - kY, away = std::hypot(dx, dy);
        if (away < 26 || away > 128) return 0.0f;
        const float band = std::sin(2 * (std::atan2(dy, dx) - turned) + away * 0.055f), k = Clamp((band - 0.35f) * 2.2f);
        return 0.30f * k * Clamp((128 - away) / 30) * Clamp((away - 26) / 14);
    });
    constexpr struct {
        float x, y, wide, tall, way;
        int count;
    } kRound[] = {{kX, kY, 104, 78, -1, 7}, {392, 330, 82, 60, 1, 5}};
    for (const auto& r : kRound) {
        for (int i = 0; i < r.count; i++) {
            const float a = kTurn * float(i) / float(r.count) + r.way * float(m.time) * 0.12f, b = a - r.way * 0.22f;
            const float x = r.x + std::cos(a) * r.wide, y = r.y + std::sin(a) * r.tall, fx = r.x + std::cos(b) * r.wide, fy = r.y + std::sin(b) * r.tall;
            const float l = std::max(std::hypot(x - fx, y - fy), 0.1f), ux = (x - fx) / l, uy = (y - fy) / l;
            if (x < 22 || x > 490 || y < 60 || y > 408) continue;
            Line(s, fx, fy, x, y, 1.0f, kWhite * 0.75f);
            Line(s, x, y, x - ux * 8 - uy * 5, y - uy * 8 + ux * 5, 1.0f, kWhite * 0.75f);
            Line(s, x, y, x - ux * 8 + uy * 5, y - uy * 8 - ux * 5, 1.0f, kWhite * 0.75f);
        }
    }
    // the base
    const float go = Through(m.time, 2.5);
    Disc(s, 282, 128, 3.5f, kAmber, 6);
    Arc(s, 282, 128, 5 + 22 * go, 0, kTurn, 1.0f, kAmber * (0.8f * (1 - go)));
    Type(s, Print("%02d%c%02d", m.hour, std::fmod(m.time, 1.0) < 0.6 ? ':' : ' ', m.minute), 28, 390, 20, 1.7f, kIce);
}

void Sea(Screen& s, const Moment& m) {
    // the day's tide, where it is now, and the depth it makes
    const auto tide = [](float x) {
        const float t = (x - 30) / 452;
        return 300 - 62 * std::sin(t * 4 * kPi + 0.5f) - 12 * std::sin(t * 8 * kPi);
    };
    const float x = 30 + 452 * Clamp((float(m.hour) + float(m.minute) / 60) / 24), y = tide(x);
    Line(s, x, 178, x, 370, 0.8f, kAmber * 0.7f);
    Disc(s, x, y, 5, kAmber, 8);
    Arc(s, x, y, 9 + 9 * Through(m.time, 2), 0, kTurn, 0.8f, kAmber * (0.8f * (1 - Through(m.time, 2))));
    const float deep = 12.4f + (300 - y) * 0.03f + 0.04f * std::sin(float(m.time) * 0.8f);
    Type(s, Print("%.1f M", deep), 30, 122, 38, 3.0f, kWhite);
    // the gate's lamps, and the water behind it
    for (int i = 0; i < 2; i++) Disc(s, 326 + 130 * float(i), 160, 3, kIce * (0.4f + 0.6f * Wave(m.time, 3, 0.5f * float(i))), 6);
    std::vector<Segment> lines;
    for (int i = 0; i < 30; i++) {
        const float a = 30 + 15.06f * float(i), b = a + 15.06f;
        const auto at = [&](float p) { return 364 + 2.2f * std::sin(p * 0.09f + float(m.time) * 1.4f) + 1.4f * std::sin(p * 0.047f - float(m.time)); };
        lines.push_back({{a, at(a)}, {b, at(b)}});
    }
    Lines(s, lines, 0.8f, kSky * 0.7f);
}

constexpr void (*kDraw[])(Screen&, const Moment&) = {Sonar, Target, Alone, Bay, Code, Power, Weather, Sea};
static_assert(std::size(kDraw) == game::control_room_art::kPages);

}  // namespace

game::paint::Image game::control_room_art::Moving(Page page, const Moment& m) {
    Screen s(kWide, kTall);
    kDraw[page](s, m);
    return Fitted(s, kSide);
}
