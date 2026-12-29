#include "game/gadget_art.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "game/paint.h"

namespace game::gadget_art {

namespace {

using namespace paint;

// the dark glass with its fine dots
void Glass(Screen& s, float wide = 1) {  // wide: the part of its width that is seen
    float cx = float(s.w) * wide / 2, cy = float(s.h) / 2;
    const int fine = int(s.fine);
    for (int y = 0; y < s.h; y++) {
        for (int x = 0; x < s.w; x++) {
            float r = std::hypot((float(x) - cx) / cx, (float(y) - cy) / cy);
            float k = 0.135f * Clamp(1.15f - r * 0.75f);
            const int u = x / fine % 16, v = y / fine % 16;
            bool dot = u >= 7 && u < 9 && v >= 7 && v < 9;
            Light& p = s.px[size_t(y) * s.w + x];
            p = {0.020f + k, 0.013f + k * 0.58f, 0.008f + k * 0.16f};
            if (dot) p = {p.r + 0.10f, p.g + 0.06f, p.b + 0.015f};
        }
    }
}

// scan lines, a band of light going down, and the picture opening from a line as the screen comes on
Image Finish(const Screen& s, const Moment& m) {
    Image out{uint32_t(s.w), uint32_t(s.h), std::vector<uint32_t>(s.px.size())};
    float open = Ease((m.on - 0.10f) / 0.30f), line = Ease(m.on / 0.14f);
    float flash = Clamp(1 - (m.on - 0.10f) / 0.5f) * (m.on > 0.02f ? 1 : 0);
    float band = float(std::fmod(m.time / 3.2, 1.0)) * float(s.h) * 1.5f - float(s.h) * 0.25f;
    float half_h = std::max(1.5f, open * float(s.h) / 2), half_w = std::max(line, 0.02f) * float(s.w) / 2;
    for (int y = 0; y < s.h; y++) {
        float scan = 0.91f + 0.09f * std::cos(float(y) / s.fine * kTurn / 6);
        float near = Clamp(1 - std::fabs(float(y) - band) / (26 * s.fine));
        float gain = scan * (1 + 0.28f * near * near + 0.8f * flash);
        float off_y = std::fabs(float(y) + 0.5f - float(s.h) / 2) - half_h;
        for (int x = 0; x < s.w; x++) {
            float off_x = std::fabs(float(x) + 0.5f - float(s.w) / 2) - half_w;
            float seen = Edge(std::max(off_x, off_y));
            Light p = s.px[size_t(y) * s.w + x];
            if (open < 1) p = {p.r + kPale.r * (1 - open), p.g + kPale.g * (1 - open), p.b + kPale.b * (1 - open)};
            float lift = 0.012f * near * near;
            auto byte = [&](float v) { return uint32_t(255 * Clamp(((v + lift) * gain) * seen + 0.008f) + 0.5f); };
            out.px[size_t(y) * s.w + x] = 0xFF000000 | byte(p.r) << 16 | byte(p.g) << 8 | byte(p.b);
        }
    }
    return out;
}

void Clock(Screen& s, const Moment& m, float cx, float cy, float height, float half, Light c) {
    char digits[8];
    std::snprintf(digits, sizeof(digits), "%02d %02d", m.hour, m.minute);
    Text(s, digits, cx, cy, height, half, c);
    float blink = std::fmod(m.time, 1.0) < 0.6 ? 1.0f : 0.25f;
    for (float side : {-1.0f, 1.0f}) Disc(s, cx, cy + side * height * 0.2f, half * 1.25f, c * blink, 0);
}

// bars that come and go as the reception does
void Signal(Screen& s, const Moment& m, float x, float y, float height, float width) {
    int bars = 4 + (Chance(uint32_t(m.time / 1.7), 3) > 0.45f ? 1 : 0);
    for (int i = 0; i < 5; i++) {
        float tall = height * float(i + 2) / 6, left = x + float(i) * width * 1.6f;
        Box(s, {left, y + height - tall, left + width, y + height}, 1, i < bars ? kPale * 0.9f : kDeep * 0.5f);
    }
}

void Battery(Screen& s, const Moment& m, Area a) {
    Frame(s, a, 3, 1.1f, kGold * 0.9f);
    Box(s, {a.x1 + 2, (a.y0 * 2 + a.y1) / 3, a.x1 + 5, (a.y0 + a.y1 * 2) / 3}, 1, kGold * 0.9f);
    float part = (a.x1 - a.x0 - 8) / 4;
    for (int i = 0; i < 4; i++) {
        float lit = i < 3 ? 1 : 0.35f + 0.3f * std::sin(float(std::fmod(m.time, 4.0)) * kPi);
        Box(s, {a.x0 + 4 + part * float(i) + 1, a.y0 + 4, a.x0 + 4 + part * float(i + 1) - 1, a.y1 - 4}, 1, kPale * (0.85f * lit));
    }
}

void TopBar(Screen& s, const Moment& m, bool initials) {
    float in = Ease((m.on - 0.35f) / 0.35f), lift = (1 - in) * -24;
    if (initials) {
        Text(s, "MI6", 40, 25 + lift, 19, 1.7f, kPale * in);
    } else {
        Signal(s, m, 16, 14 + lift, 22, 6);
    }
    Clock(s, m, 206, 25 + lift, 19, 1.7f, kPale * in);
    Line(s, 128 - 114 * in, 44, 128 + 114 * in, 44, 0.8f, kGold * 0.55f);
}

enum class Icon { Globe, Mail, Key, Chip };

// an icon in its cell; lit is the one in use
void Cell(Screen& s, const Moment& m, Icon icon, Area a, bool lit, float in) {
    float cx = (a.x0 + a.x1) / 2, cy = (a.y0 + a.y1) / 2, t = float(std::fmod(m.time, 3600.0));
    float pulse = 0.5f + 0.5f * std::sin(t * 2.6f);
    if (lit) Box(s, a, 5, kGold * ((0.16f + 0.10f * pulse) * in));
    Frame(s, a, 5, lit ? 1.4f : 0.8f, kGold * ((lit ? 1.0f : 0.45f) * in));
    Light c = (lit ? kPale : kGold * 0.8f) * in;
    switch (icon) {
        case Icon::Globe: {
            constexpr float kR = 13;
            Arc(s, cx, cy, kR, 0, kTurn, 1.2f, c);
            Line(s, cx - kR, cy, cx + kR, cy, 0.8f, c * 0.8f);
            for (int i = 0; i < 3; i++) {  // it turns
                float wide = std::cos(std::fmod(t * 0.9f + float(i) * kPi / 3, kPi)) * kR;
                std::vector<Segment> meridian;
                for (int k = 0; k < 10; k++) {
                    float a0 = -kPi / 2 + kPi * float(k) / 10, a1 = -kPi / 2 + kPi * float(k + 1) / 10;
                    meridian.push_back({{cx + wide * std::cos(a0), cy + kR * std::sin(a0)}, {cx + wide * std::cos(a1), cy + kR * std::sin(a1)}});
                }
                Lines(s, meridian, 0.7f, c * 0.8f);
            }
            break;
        }
        case Icon::Mail: {
            float hop = std::max(0.0f, std::sin(t * 1.3f) - 0.8f) * 14;  // now and then
            Area e{cx - 15, cy - 10 - hop, cx + 15, cy + 10 - hop};
            Frame(s, e, 2, 1.2f, c);
            Lines(s, {{{e.x0 + 1, e.y0 + 1}, {cx, cy + 2 - hop}}, {{cx, cy + 2 - hop}, {e.x1 - 1, e.y0 + 1}}}, 1.1f, c);
            Disc(s, e.x1, e.y0, 2.6f + pulse, kPale * (0.9f * in));
            break;
        }
        case Icon::Key: {  // the lock, which opens once the code is found
            float up = m.done >= 0 ? Ease(m.done / 0.35f) * 5 : 0;
            Box(s, {cx - 11, cy - 2, cx + 11, cy + 13}, 2, c * 0.85f);
            Arc(s, cx + up * 0.7f, cy - 4 - up, 7, kPi, kPi, 1.5f, c);
            Line(s, cx - 7 + up * 0.7f, cy - 4 - up, cx - 7 + up * 0.7f, cy - 2 - up, 1.5f, c);
            Line(s, cx + 7 + up * 0.7f, cy - 4 - up, cx + 7 + up * 0.7f, cy - 2, 1.5f, c);
            break;
        }
        case Icon::Chip: {
            Frame(s, {cx - 9, cy - 9, cx + 9, cy + 9}, 2, 1.2f, c);
            Box(s, {cx - 4, cy - 4, cx + 4, cy + 4}, 1, c * (0.4f + 0.6f * pulse));
            for (int i = -1; i <= 1; i++) {
                float o = float(i) * 5.5f;
                Lines(s, {{{cx + o, cy - 15}, {cx + o, cy - 11}}, {{cx + o, cy + 11}, {cx + o, cy + 15}}}, 1, c);
                Lines(s, {{{cx - 15, cy + o}, {cx - 11, cy + o}}, {{cx + 11, cy + o}, {cx + 15, cy + o}}}, 1, c);
            }
            break;
        }
    }
}

void Cells(Screen& s, const Moment& m, std::initializer_list<Icon> icons) {
    int i = 0;
    for (Icon icon : icons) {
        float in = Ease((m.on - 0.45f - 0.12f * float(i)) / 0.35f), x = 17 + 76 * float(i), drop = (1 - in) * 26;
        Cell(s, m, icon, {x, 203 + drop, x + 70, 243 + drop}, i == 0, in);
        i++;
    }
}

// a text over as many lines as its width takes
std::vector<std::string> Wrapped(const std::string& text, float height, float width) {
    std::vector<std::string> lines;
    size_t at = 0;
    while ((at = text.find_first_not_of(' ', at)) != text.npos) {
        const size_t end = std::min(text.find(' ', at), text.size());
        const std::string word = text.substr(at, end - at);
        const std::string longer = lines.empty() ? word : lines.back() + " " + word;
        if (!lines.empty() && gpu::strokes::TextWidth(longer.c_str(), height) <= width) lines.back() = longer;
        else lines.push_back(word);
        at = end;
    }
    return lines;
}

// the objectives, those to be done first and then as many done ones as there is room for
void Goals(Screen& s, const Moment& m, Area a) {
    struct Row {
        const Goal* goal;
        std::vector<std::string> lines;
    };
    constexpr float kLeast = 11, kMost = 15, kMark = 30;
    std::vector<Row> rows;
    float height = kMost, line = 0, gap = 0;
    for (;; height -= 0.5f) {  // as large as they fit
        line = height * 1.52f, gap = height * 0.62f;
        rows.clear();
        float tall = 0;
        for (bool open : {true, false}) {
            for (const Goal& goal : m.goals) {
                if ((goal.state == Goal::State::Done) == open) continue;
                Row row{&goal, Wrapped(goal.text, height, a.x1 - a.x0 - kMark)};
                const float more = line * float(row.lines.size()) + (rows.empty() ? 0 : gap);
                if (!open && tall + more > a.y1 - a.y0) continue;
                tall += more;
                rows.push_back(std::move(row));
            }
        }
        if (tall <= a.y1 - a.y0 || height <= kLeast) break;
    }
    float y = a.y0;
    int i = 0;
    for (const Row& row : rows) {
        if (y + line * float(row.lines.size()) > a.y1 + 4) return;
        const float in = Ease((m.on - 0.40f - 0.09f * float(i++)) / 0.3f), from = a.x0 + (1 - in) * 18;
        const bool done = row.goal->state == Goal::State::Done, failed = row.goal->state == Goal::State::Failed;
        const Light c = failed ? Light{1.0f, 0.16f, 0.08f} * in : done ? kGold * (0.42f * in) : kPale * in;
        const float cx = from + 9, cy = y + line / 2, r = 7;
        Frame(s, {cx - r, cy - r, cx + r, cy + r}, 2, 0.9f, c * 0.9f);
        if (done) Lines(s, {{{cx - 4, cy}, {cx - 1, cy + 4}}, {{cx - 1, cy + 4}, {cx + 6, cy - 7}}}, 1.5f, kPale * (0.8f * in));
        if (failed) Lines(s, {{{cx - 4, cy - 4}, {cx + 4, cy + 4}}, {{cx + 4, cy - 4}, {cx - 4, cy + 4}}}, 1.3f, c);
        for (const std::string& text : row.lines) {
            const float wide = gpu::strokes::TextWidth(text.c_str(), height);
            Text(s, text, from + kMark + wide / 2, y + line / 2, height, done ? 0.75f : 1.0f, c);
            y += line;
        }
        y += gap;
    }
}

// the match's radar on a square: the player in the middle, what is ahead of them up
void Map(Screen& s, const Moment& m, Area a) {
    const float cx = (a.x0 + a.x1) / 2, cy = (a.y0 + a.y1) / 2, half = (a.x1 - a.x0) / 2;
    const float in = Ease((m.on - 0.30f) / 0.5f), t = float(std::fmod(m.time, 3600.0));
    Box(s, a, 8, kGold * (0.07f * in));
    // the beam a quarter wide ahead, and a pulse that goes out through it all
    const float pulse = std::fmod(t, 2.2f) / 2.2f;
    s.Add(a, kGold, [&](float x, float y) {
        const float dx = x - cx, dy = y - cy, far = std::max(std::fabs(dx), std::fabs(dy)) / half;
        if (far > 1) return 0.0f;
        const float beam = dy < 0 ? Edge((std::fabs(dx) + dy) * 0.7f) * 0.20f * far : 0;
        const float behind = pulse - far;
        const float ring = behind > 0 && behind < 0.25f ? 0.20f * (1 - behind / 0.25f) * (1 - pulse) : 0;
        return (beam + ring) * in;
    });
    for (int i = 1; i <= 2; i++) {
        const float r = half * float(i) / 3;
        Frame(s, {cx - r, cy - r, cx + r, cy + r}, 4, 0.6f, kGold * (0.36f * in));
    }
    Lines(s, {{{cx, a.y0 + 4}, {cx, a.y1 - 4}}, {{a.x0 + 4, cy}, {a.x1 - 4, cy}}}, 0.45f, kGold * (0.26f * in));
    Frame(s, a, 8, 1.5f, kGold * in);
    std::vector<Segment> ticks;
    for (int i = 1; i < 12; i++) {
        const float at = float(i) / 12 * half * 2, long_ = i % 3 ? 5.0f : 10.0f;
        ticks.push_back({{a.x0 + at, a.y0}, {a.x0 + at, a.y0 + long_}});
        ticks.push_back({{a.x0 + at, a.y1}, {a.x0 + at, a.y1 - long_}});
        ticks.push_back({{a.x0, a.y0 + at}, {a.x0 + long_, a.y0 + at}});
        ticks.push_back({{a.x1, a.y0 + at}, {a.x1 - long_, a.y0 + at}});
    }
    Lines(s, ticks, 0.7f, kGold * (0.7f * in));
    // the player, an arrowhead notched at its back
    constexpr float kTall = 11, kWide = 8;
    s.Add({cx - 12, cy - 13, cx + 12, cy + 13}, kPale, [&](float x, float y) {
        const float dx = std::fabs(x - cx), dy = y - cy;
        const float side = (dy + kTall) * kWide / (2 * kTall) - dx, back = kTall - dy - (kWide - dx) * 0.6f;
        return Clamp(0.5f + std::min(side, back)) * in;
    });
    for (const Pip& p : m.pips) {
        constexpr float kDot = 6.5f, kRoom = 10;  // from the sides
        const float x = cx + p.right / kMapReach * half, y = cy - p.ahead / kMapReach * half;
        if (std::fabs(x - cx) > half - kRoom || std::fabs(y - cy) > half - kRoom) continue;
        const float k = p.seen * in;
        Cover(s, {x - kDot - 2, y - kDot - 2, x + kDot + 2, y + kDot + 2}, kDot + 2, {0.05f, 0.01f, 0.01f}, k);
        Disc(s, x, y, kDot, Light{1.0f, 0.13f, 0.07f} * k, 7);
        if (!p.height) continue;
        const float up = float(p.height);  // the chevron of one a storey above or below, as on the match's radar
        Lines(s, {{{x - 3.4f, y + 2 * up}, {x, y - 1.8f * up}}, {{x, y - 1.8f * up}, {x + 3.4f, y + 2 * up}}}, 1.1f, Light{0.9f, 0.9f, 0.85f} * k);
    }
}

// a strip of the compass, north a long mark with its arrow
void Compass(Screen& s, const Moment& m, Area a) {
    const float cx = (a.x0 + a.x1) / 2, cy = (a.y0 + a.y1) / 2, r = (a.x1 - a.x0) / 2, in = Ease((m.on - 0.45f) / 0.4f);
    Arc(s, cx, cy, r, 0, kTurn * in, 1.2f, kGold);
    for (int i = 0; i < 24; i++) {
        const float at = float(i) * kTurn / 24 - m.heading - kPi / 2, to = i % 6 ? r - 5 : r - 10;
        Line(s, cx + std::cos(at) * (r - 2), cy + std::sin(at) * (r - 2), cx + std::cos(at) * to, cy + std::sin(at) * to, 0.7f, kGold * (0.8f * in));
    }
    const float north = -m.heading - kPi / 2;
    Text(s, "N", cx + std::cos(north) * (r - 21), cy + std::sin(north) * (r - 21), 13, 1.1f, kPale * in);
    Lines(s, {{{cx - 6, cy + 6}, {cx, cy - 8}}, {{cx, cy - 8}, {cx + 6, cy + 6}}, {{cx + 6, cy + 6}, {cx, cy + 2}}, {{cx, cy + 2}, {cx - 6, cy + 6}}},
          1.1f, kPale * in);
}

// the clock's bar, which comes down as the phone opens
constexpr float kPhoneEdge = 24, kPhoneRight = float(kMapWide) - kPhoneEdge, kPhoneMiddle = float(kMapWide) / 2;
void PhoneTop(Screen& s, const Moment& m) {
    constexpr float kLine = 51;
    const float in = Ease((m.on - 0.35f) / 0.35f), lift = (1 - in) * -24, reach = (kPhoneRight - kPhoneEdge) / 2 * in;
    Signal(s, m, kPhoneEdge, 17 + lift, 24, 7);
    Clock(s, m, kPhoneMiddle, 29 + lift, 21, 1.7f, kPale * in);
    Battery(s, m, {kPhoneRight - 50, 18 + lift, kPhoneRight - 6, 40 + lift});
    Line(s, kPhoneMiddle - reach, kLine, kPhoneMiddle + reach, kLine, 0.8f, kGold * 0.55f);
}

// a text as high as that where it fits the width, else smaller
void Fit(Screen& s, const std::string& text, float cx, float cy, float height, float half, float width, Light c) {
    const float wide = gpu::strokes::TextWidth(text.c_str(), height), k = wide > width ? width / wide : 1;
    Text(s, text, cx, cy, height * k, half * std::max(k, 0.7f), c);
}

// the caller's letter in its ring, where it stands while the call waits and while it is heard
struct Ring {
    float x, y, r, half, high, thick;  // the ring, then the letter
};
constexpr float kVoice = 112, kUnder = 172;  // while it is heard: the row of the voice, and the line under it
constexpr Ring WaitsRing(Area a) { return {a.x0 + 92, a.y0 + 92, 48, 1.6f, 50, 4.4f}; }
constexpr Ring kSpeaksRing{kPhoneEdge + 40, kVoice, 38, 1.4f, 40, 3.6f};
void Letter(Screen& s, const Moment& m, const Ring& ring, float in) {
    Arc(s, ring.x, ring.y, ring.r, 0, kTurn, ring.half, kGold * in);
    Text(s, m.call.who, ring.x, ring.y, ring.high, ring.thick, kPale * in);
}

// it shakes once as the call comes up, as a telephone that rings
float Shake(const Moment& m) {
    constexpr float kFrom = 0.25f, kWide = 4, kTurns = 6;
    const float at = (m.call.age - kFrom) / (Call::kRingMoves - kFrom);
    return at <= 0 || at >= 1 ? 0 : kWide * std::sin(m.call.age * kTurn * kTurns) * (1 - at) * Clamp(at * 8);
}

float Beat(const Moment& m) { return 0.7f + 0.3f * (0.5f + 0.5f * std::sin(float(std::fmod(m.time, 3600.0)) * 5)); }

// a call that waits, in the map's place: who it is from in a ring that sounds, and the key that answers. Without its
// window and its letter while those move by themselves
void CallWaits(Screen& s, const Moment& m, Area a, float in, bool whole) {
    constexpr float kKeys = 60;  // how high the key's row is
    const float t = float(std::fmod(m.time, 3600.0));
    Ring ring = WaitsRing(a);
    const float cx = ring.x, cy = ring.y, kRing = ring.r;
    const Light gold = kGold * in, pale = kPale * in;
    if (whole) {
        Box(s, a, 10, gold * 0.07f);
        Frame(s, a, 10, 1.6f, gold * Beat(m));
        ring.x += Shake(m);
        Letter(s, m, ring, in);
    }
    for (float half : {0.0f, 0.5f}) {
        if (m.call.turn > 0) break;  // its ring has left
        const float out = std::fmod(t / 1.6f + half, 1.0f);
        Arc(s, cx, cy, kRing + 28 * out, 0, kTurn, 1, gold * (0.7f * (1 - out)));
    }
    const float left = cx + 80, right = a.x1 - 14, middle = (left + right) / 2;
    Fit(s, m.call.rings, middle, cy - 20, 19, 1.6f, right - left, gold);
    Text(s, m.call.from, middle, cy + 20, 24, 2.1f, pale);
    const float beside = gpu::strokes::TextWidth(m.call.from.c_str(), 24) / 2 + 12;
    for (float side : {-1.0f, 1.0f})
        for (int i = 0; i < 3; i++) {
            const float lit = 0.35f + 0.65f * Clamp(std::sin(t * 5 - float(i) * 0.9f));
            const float r = 4 + 9 * float(i);
            if (middle + side * (beside + r) > left - 6 && middle + side * (beside + r) < right + 6)
                Arc(s, middle + side * beside, cy + 20, r, side > 0 ? -0.62f : kPi - 0.62f, 1.24f, 2, gold * lit);
        }
    Line(s, a.x0 + 14, a.y1 - kKeys, a.x1 - 14, a.y1 - kKeys, 0.8f, gold * 0.55f);
    constexpr float kHigh = 34, kApart = 14;
    const float y = a.y1 - kKeys / 2, key = std::max(kHigh, gpu::strokes::TextWidth(m.call.key.c_str(), 19) + 18);
    const float room = a.x1 - a.x0 - 40 - key - kApart, word = std::min(gpu::strokes::TextWidth(m.call.answer.c_str(), 20), room);
    const float x = (a.x0 + a.x1 - key - kApart - word) / 2;
    Frame(s, {x, y - kHigh / 2, x + key, y + kHigh / 2}, 5, 1.4f, pale);
    Text(s, m.call.key, x + key / 2, y, 19, 1.9f, pale);
    Fit(s, m.call.answer, x + key + kApart + word / 2, y, 20, 1.6f, room, pale);
}

// While a call's window moves the picture is drawn half as fine, or there would be a handful of them on its way.
thread_local uint32_t t_map_fine = kMapFine;

Image Doubled(const Image& half) {
    Image out{half.width * 2, half.height * 2, std::vector<uint32_t>(half.px.size() * 4)};
    const auto mix = [](uint32_t a, uint32_t b) {  // three parts to one, by channels
        const uint32_t odd = ((a & 0xFF00FF) * 3 + (b & 0xFF00FF) + 0x20002) >> 2 & 0xFF00FF;
        return odd | (((a >> 8 & 0xFF00FF) * 3 + (b >> 8 & 0xFF00FF) + 0x20002) >> 2 & 0xFF00FF) << 8;
    };
    std::vector<uint32_t> row(half.width);
    for (uint32_t y = 0; y < out.height; y++) {
        const uint32_t near = y / 2, far = y % 2 ? std::min(near + 1, half.height - 1) : near ? near - 1 : 0;
        const uint32_t *a = &half.px[size_t(near) * half.width], *b = &half.px[size_t(far) * half.width];
        uint32_t* to = &out.px[size_t(y) * out.width];
        for (uint32_t x = 0; x < half.width; x++) row[x] = mix(a[x], b[x]);
        for (uint32_t x = 0; x < half.width; x++) {
            to[x * 2] = mix(row[x], row[x ? x - 1 : 0]);
            to[x * 2 + 1] = mix(row[x], row[std::min(x + 1, half.width - 1)]);
        }
    }
    return out;
}

// the glass alone
const Screen& BareGlass() {
    static thread_local Screen glasses[kMapFine]{{0, 0}, {0, 0}};
    Screen& glass = glasses[t_map_fine - 1];
    if (!glass.w) glass = Screen(kMapSide, kMapSide, int(t_map_fine)), Glass(glass, float(kMapWide) / float(kMapSide));
    t_fine = glass.fine;  // the empty ones of a thread's first picture change it
    return glass;
}

// the glass and the words of a call that is heard
const Screen& Spoken(const Moment& m) {
    constexpr float kBottom = 490, kMost = 21, kLeast = 11, kLineHigh = 1.62f;
    struct Still {
        std::string of;
        Screen screen{0, 0};
    };
    static thread_local Still stills[kMapFine];
    Still& still = stills[t_map_fine - 1];
    if (!still.screen.w || still.of != m.call.words) {
        still.of = m.call.words;
        still.screen = BareGlass();
        float height = kMost;
        std::vector<std::string> lines;
        for (;; height -= 0.5f) {
            lines = Wrapped(m.call.words, height, kPhoneRight - kPhoneEdge - 4);
            if (float(lines.size()) * height * kLineHigh <= kBottom - kUnder - 20 || height <= kLeast) break;
        }
        float y = kUnder + 13 + height;
        for (const std::string& line : lines) {
            Text(still.screen, line, kPhoneEdge + 2 + gpu::strokes::TextWidth(line.c_str(), height) / 2, y, height, height * 0.076f, kPale);
            y += height * kLineHigh;
        }
    }
    return still.screen;
}

// the voice beside the caller's letter
void Voice(Screen& s, const Moment& m, float in) {
    const float t = float(std::fmod(m.time, 3600.0));
    constexpr float kFirst = kPhoneEdge + 100, kApart = 7.4f;
    for (int i = 0; kFirst + float(i) * kApart <= kPhoneRight; i++) {
        const float x = kFirst + float(i) * kApart, wave = std::fabs(std::sin(t * 6 + float(i) * 0.55f) * std::sin(float(i) * 0.31f + t * 2.3f));
        const float h = 3 + 34 * wave * (0.35f + 0.65f * Chance(uint32_t(t * 12), uint32_t(i)));
        Line(s, x, kVoice - h, x, kVoice + h, 1.7f, kGold * in);
    }
    Line(s, kPhoneEdge, kUnder, kPhoneRight, kUnder, 0.8f, kGold * (0.55f * in));
}

// a call that is heard: who speaks, their voice and their words
Image CallSpeaks(const Moment& m) {
    Screen s = Spoken(m);
    t_fine = s.fine;
    PhoneTop(s, m);
    Letter(s, m, kSpeaksRing, 1);
    Voice(s, m, 1);
    return Finish(s, m);
}

// A call's window on its way: a line runs out from its middle and parts up and down, as the missions' messages do
// (src/common/mission_notice.cpp), and what is in it comes last. Answered, the window grows from the notice's place to all
// that is below the clock, and what it holds changes over.
void CallMoves(Screen& s, const Moment& m, Area notice) {
    constexpr Area kPage{-8, 54, float(kMapWide) + 8, float(kMapSide) + 8};  // its sides are out of sight
    const Call& call = m.call;
    const float turn = Ease(call.turn), across = Ease(call.up / 0.45f), open = Ease((call.up - 0.35f) / 0.45f);
    const float words = Clamp((call.up - 0.7f) / 0.3f);
    const auto mix = [&](float a, float b) { return a + (b - a) * turn; };
    const Area to{mix(notice.x0, kPage.x0), mix(notice.y0, kPage.y0), mix(notice.x1, kPage.x1), mix(notice.y1, kPage.y1)};
    const float cx = (to.x0 + to.x1) / 2, cy = (to.y0 + to.y1) / 2, wide = (to.x1 - to.x0) / 2 * across, high = (to.y1 - to.y0) / 2 * open;
    if (wide < 1) return;
    const Area now{cx - wide, cy - high, cx + wide, cy + high};
    const float corner = std::min({10.0f, wide, high});
    const Light edge = kGold * std::max(Beat(m) * (1 - turn), 1 - Ease((call.up - 0.6f) / 0.4f));
    if (high < 2) return Line(s, now.x0, cy, now.x1, cy, 1.6f, edge);

    Screen in = BareGlass();
    const float old = words * (1 - Ease(turn / 0.55f)), fresh = words * Ease((turn - 0.45f) / 0.55f);
    Box(in, now, corner, kGold * (0.07f * (1 - turn)));
    if (old > 0) CallWaits(in, m, notice, old, false);
    if (fresh > 0) {
        const Screen &glass = BareGlass(), &spoken = Spoken(m);
        for (size_t i = 0; i < in.px.size(); i++) {
            Light& p = in.px[i];
            p.r += (spoken.px[i].r - glass.px[i].r) * fresh;
            p.g += (spoken.px[i].g - glass.px[i].g) * fresh;
            p.b += (spoken.px[i].b - glass.px[i].b) * fresh;
        }
        Voice(in, m, fresh);
    }
    const Ring a = WaitsRing(notice), b = kSpeaksRing;
    Letter(in, m, {mix(a.x, b.x) + Shake(m) * (1 - turn), mix(a.y, b.y), mix(a.r, b.r), mix(a.half, b.half), mix(a.high, b.high), mix(a.thick, b.thick)}, words);
    // the window lies over what was there
    const float unit = 1 / s.fine;
    const int y0 = std::max(0, int(now.y0 * s.fine) - 1), y1 = std::min(s.h, int(now.y1 * s.fine) + 2);
    const int x0 = std::max(0, int(now.x0 * s.fine) - 1), x1 = std::min(s.w, int(now.x1 * s.fine) + 2);
    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            const float k = Edge(BoxDistance((float(x) + 0.5f) * unit, (float(y) + 0.5f) * unit, now, corner));
            const size_t i = size_t(y) * s.w + x;
            Light& p = s.px[i];
            const Light c = in.px[i];
            p = {p.r + (c.r - p.r) * k, p.g + (c.g - p.g) * k, p.b + (c.b - p.b) * k};
        }
    }
    Frame(s, now, corner, 1.6f, edge);
}

// the map, and beside it the compass and how many are on it
void MapRow(Screen& s, const Moment& m, Area row) {
    const float in = Ease((m.on - 0.35f) / 0.35f);
    const Area map{row.x0, row.y0, row.x0 + row.y1 - row.y0, row.y1};
    Map(s, m, map);
    const float left = map.x1 + 20, middle = (left + row.x1) / 2;
    Compass(s, m, {middle - 56, map.y0 + 6, middle + 56, map.y0 + 118});
    const int near = int(std::count_if(m.pips.begin(), m.pips.end(), [](const Pip& p) { return std::max(std::fabs(p.right), std::fabs(p.ahead)) < kMapReach; }));
    const Light red = Light{1.0f, 0.16f, 0.08f} * in;
    const Light c = near ? red : kGold * (0.5f * in);
    const Area box{left, map.y1 - 92, row.x1, map.y1};
    Frame(s, box, 8, 1.1f, near ? c * 0.8f : c);
    const float x = box.x0 + 46, y = (box.y0 + box.y1) / 2;  // a head and shoulders, and their number
    Disc(s, x, y - 15, 10, c, 4);
    s.Add({x - 21, y - 2, x + 21, y + 24}, c, [&](float px, float py) {
        return Edge(std::max(std::hypot(px - x, (py - (y + 20)) * 0.95f) - 20, py - (y + 20)));
    });
    Text(s, std::to_string(near), (x + 21 + box.x1) / 2, y, 40, 3.0f, near ? kPale * in : c);
}

}  // namespace

std::string Plain(const std::string& latin1) {
    // from 0xC0 on
    static constexpr const char* kLetters[] = {"A", "A", "A", "A", "A", "A", "AE", "C", "E", "E", "E", "E", "I", "I", "I", "I",
                                               "D", "N", "O", "O", "O", "O", "O", "X", "O", "U", "U", "U", "U", "Y", "TH", "SS"};
    std::string out;
    for (size_t i = 0; i < latin1.size(); i++) {
        const uint8_t c = uint8_t(latin1[i]);
        if (c >= 'a' && c <= 'z') out += char(c - 32);
        else if (c == '~') i++;  // one of the game's own marks
        else if (c == 0x91 || c == 0x92 || c == 0xB4) out += '\'';
        else if (c == 0x96 || c == 0x97) out += '-';
        else if (c == 0x85) out += "...";
        else if (c == 0xDF) out += "SS";
        else if (c >= 0xC0) out += kLetters[c < 0xE0 ? c - 0xC0 : c - 0xE0];
        else if (c == '\n' || c == '\r' || c == '\t' || c == 0xA0) out += ' ';
        else if (c >= ' ' && c < 0x7F) out += char(c);
    }
    return out;
}

Image PhoneMap(const Moment& m) {
    t_map_fine = m.call.Moves() ? 1 : kMapFine;
    t_fine = float(t_map_fine);
    if (m.call.state == Call::State::Speaks && m.call.up >= 1 && m.call.turn >= 1) return CallSpeaks(m);
    constexpr float kEdge = kPhoneEdge, kTop = 56, kMap = 236, kBottom = 490, kRight = kPhoneRight;
    // the glass and the list once they are still, which is most of the work
    struct Still {
        std::string of;
        Screen screen{0, 0};
    };
    static thread_local Still stills[kMapFine];
    Still& still = stills[t_map_fine - 1];
    constexpr float kStill = 2.5f;  // seconds after it was taken out
    std::string of;
    for (const Goal& goal : m.goals) of += goal.text + char('0' + int(goal.state));
    const bool moves = m.on < kStill;
    if (moves || !still.screen.w || still.of != of) {
        still.of = moves ? "" : of;
        still.screen = BareGlass();
        Goals(still.screen, m, {kEdge, kTop + 6, kRight, kBottom - kMap - 12});
    }
    Screen s = still.screen;
    t_fine = s.fine;
    PhoneTop(s, m);
    const Area row{kEdge, kBottom - kMap, kRight, kBottom};
    const bool calls = m.call.state != Call::State::None, still_up = m.call.up >= 1;
    if (!calls || !still_up) MapRow(s, m, row);
    if (m.call.state == Call::State::Waits && still_up) CallWaits(s, m, row, Ease((m.on - 0.30f) / 0.5f), true);
    else if (calls) CallMoves(s, m, row);
    if (t_map_fine < kMapFine) return Doubled(Finish(s, m));
    return Finish(s, m);
}

Image PhoneFront(const Moment& m) {
    Screen s(kSide, kSide / 2);
    Glass(s);
    Signal(s, m, 16, 12, 24, 7);
    Battery(s, m, {178, 14, 234, 34});
    Line(s, 14, 46, 242, 46, 0.8f, kGold * 0.55f);
    Clock(s, m, 128, 84, 48, 3.6f, kPale);
    return Finish(s, m);
}

Image DecryptorFront(const Moment& m) {
    if (!m.code[0]) return PhoneFront(m);
    Screen s(kSide, kSide / 2);
    Glass(s);
    float beat = 0.6f + 0.4f * std::sin(float(std::fmod(m.time, 3600.0)) * 9);
    bool next = true;
    for (int i = 0; i < 4; i++) {
        float x = 16 + 58.0f * float(i);
        bool known = m.code[i] >= '0' && m.code[i] <= '9';
        char digit[2] = {known ? m.code[i] : char('0' + int(Chance(uint32_t(m.time * 22), uint32_t(i)) * 9.99f)), 0};
        Frame(s, {x, 24, x + 50, 104}, 5, known ? 1.6f : 0.9f, known ? kPale : kGold * (next ? beat : 0.4f));
        if (known || next) Text(s, digit, x + 25, 64, 46, known ? 4.0f : 2.6f, known ? kPale : kGold * (0.6f * beat));
        if (!known) next = false;
    }
    return Finish(s, m);
}

Image Decryptor(const Moment& m) {
    Screen s(kSide, kSide);
    Glass(s);
    TopBar(s, m, false);
    const bool lock = m.code[0] != 0;  // at work on one: its own digits, as they are found
    const int digits = lock ? 4 : 6;
    const float wide = lock ? 50.0f : 34.0f, apart = lock ? 58.7f : 38.4f;
    constexpr float kEach = 0.32f;  // seconds a digit takes to find
    static constexpr char kSigns[] = "0123456789ABCDEF";
    float in = Ease((m.on - 0.30f) / 0.5f), t = float(std::fmod(m.time, 3600.0));
    bool busy = m.use >= 0, done = !busy && m.done >= 0;
    float found = done ? float(digits) : busy ? std::min(m.use / kEach, float(digits)) : 0;
    if (lock) found = float(std::count_if(m.code, m.code + 4, [](char c) { return c >= '0' && c <= '9'; }));
    // the signal it listens to
    std::vector<Segment> wave;
    float loud = busy ? 1.0f : 0.35f;
    Pt last{};
    for (int i = 0; i <= 57; i++) {
        float x = 14 + 4 * float(i), bell = std::sin(float(i) / 57 * kPi);
        float y = 76 + bell * loud * (12 * std::sin(x * 0.085f + t * 5) + 8 * std::sin(x * 0.21f - t * 8.3f)) * in;
        if (i) wave.push_back({last, {x, y}});
        last = {x, y};
    }
    Lines(s, wave, 1.3f, kGold * (0.9f * in));
    // the code
    for (int i = 0; i < digits; i++) {
        float here = Ease((m.on - 0.35f - 0.06f * float(i)) / 0.3f), x = 15 + apart * float(i);
        Area a{x, 106, x + wide, 158};
        bool known = float(i + 1) <= found;
        float since = done || lock ? 1 : found - float(i + 1);
        float blink = done ? 0.75f + 0.25f * std::sin(t * 7) : 1;
        if (known) Box(s, a, 4, kGold * (0.30f * blink + 0.5f * Clamp(1 - since * 2)));
        Frame(s, a, 4, known ? 1.6f : 0.9f, (known ? kPale : kGold * 0.6f) * here);
        uint32_t step = uint32_t(m.time * (busy ? 22 : 3) + i * 1.37);
        uint32_t sign = known ? uint32_t(i * 7 + 3) : uint32_t(Chance(step, uint32_t(i)) * 15.99f);
        char digit[2] = {lock && known ? m.code[i] : kSigns[sign % (lock ? 10 : 16)], 0};
        Text(s, digit, x + wide / 2, 132, 29, known ? 2.4f : 1.8f, (known ? kPale : kGold * (busy ? 0.8f : 0.5f)) * here);
    }
    // how far it is
    for (int i = 0; i < 24; i++) {
        float x = 15 + 9.5f * float(i), at = float(i) / 24 * float(digits);
        bool lit = found > at;
        float idle = std::exp(-std::fabs(std::fmod(t * 14, 34.0f) - 5 - float(i)) * 0.6f);
        Box(s, {x, 174, x + 6.5f, 188}, 1, (lit ? kPale * 0.9f : kGold * (0.18f + (busy ? 0.0f : 0.55f) * idle)) * in);
    }
    Cells(s, m, {Icon::Key, Icon::Chip, Icon::Globe});
    return Finish(s, m);
}

namespace {
constexpr float kStarts = 2.3f;  // seconds the Decryptor takes to start

// it starts: lines of code are typed one after the other and push the ones before them up
void Boot(Screen& s, const Moment& m) {
    constexpr float kFirst = 0.25f, kFades = 0.25f;  // seconds since it was taken out
    constexpr float kLine = 17, kTop = 16, kHeight = 9.5f, kLeft = 14;
    constexpr int kShown = 13;  // lines that fit
    constexpr float kEach = 0.082f;
    static constexpr const char* kCode[] = {
        "BOOT 0X7C00", "ROM CRC 9F3A41C2 OK", "RAM 512K OK", "LOAD KERNEL.SYS", "MAP 0XA000-0XBFFF", "IRQ 5 / DMA 3",
        "INIT RF.RX 433.92", "SYNC PLL ... LOCK", "MOUNT /KEYS", "KEYS 4096 READ", "SEED 7E11 D04B 92AC", "LOOP 256",
        "  R[I] = S[I] * 0X1F", "  R[I] = R[I] - K[I]", "NEXT", "AES.SBOX 256 OK", "TBL 00-3F OK", "TBL 40-7F OK",
        "TBL 80-FF OK", "SELFTEST 14/14", "EXEC MENU.BIN"};
    constexpr int kLines = int(std::size(kCode));
    const float typed = std::max(0.0f, (m.on - kFirst) / kEach);  // lines, the last in part
    const int whole = std::min(int(typed), kLines);
    const float out = 1 - Clamp((m.on - (kStarts - kFades)) / kFades);
    const float up = std::max(0.0f, std::min(typed, float(kLines)) - float(kShown));
    for (int i = 0; i <= std::min(whole, kLines - 1); i++) {
        const float y = kTop + kLine * (float(i) - up) + kLine / 2;
        if (y < kTop || float(i) > typed) continue;
        std::string line = kCode[i];
        const bool now = i == whole;
        if (now) line.resize(size_t(float(line.size()) * (typed - float(i))));
        const float wide = gpu::strokes::TextWidth(line.c_str(), kHeight);
        const float bright = (now ? 1.0f : 0.72f) * Clamp((y - kTop) / kLine) * out;
        if (!line.empty()) Text(s, line.c_str(), kLeft + wide / 2, y, kHeight, 1.0f, (now ? kPale : kGold) * bright);
        if (now || (whole == kLines && i == kLines - 1))  // the cursor
            Box(s, {kLeft + wide + 4, y - 5, kLeft + wide + 10, y + 5}, 1, kPale * (0.9f * out));
    }
    if (whole == 0) Box(s, {kLeft, kTop + 3, kLeft + 6, kTop + 13}, 1, kPale * (std::fmod(m.on, 0.2f) < 0.1f ? 0.9f : 0.2f));
}

// true while it does; inside is then the moment for the picture that comes after
bool Starting(const Moment& m, Moment& inside) {
    const bool used = m.use >= 0 || m.done >= 0;
    inside = m;
    inside.on = used ? 10.0f : m.on - kStarts + 0.3f;  // the glass is lit already
    return !used && m.on < kStarts;
}
}  // namespace

Image DecryptorLid(const Moment& m) {
    Moment inside;
    if (!Starting(m, inside)) return Decryptor(inside);
    Screen s(kSide, kSide);
    Glass(s);
    Boot(s, m);
    return Finish(s, m);
}

Image DecryptorWhole(const Moment& moment) {
    Moment m;
    const bool starts = Starting(moment, m);
    Screen s(kSide, kSide, 2);
    Glass(s);
    if (starts) {
        Boot(s, moment);
        return Finish(s, moment);
    }
    constexpr float kLeft = 11, kRight = 245, kDigit = 2.9f;  // seconds a digit takes, about
    static constexpr char kSigns[] = "0123456789ABCDEF";
    const float in = Ease((m.on - 0.30f) / 0.5f), t = float(std::fmod(m.time, 3600.0));
    const int found = int(std::count_if(m.code, m.code + 4, [](char c) { return c >= '0' && c <= '9'; }));
    const bool lock = m.code[0] != 0, done = lock && found == 4, busy = lock && !done;
    const float part = done ? 1 : busy ? std::min(m.decrypted, 0.99f) : 0;

    // what it does, and how far it is or the time
    const auto left = [&](const char* text, float y, float height, float half, Light c) {
        Text(s, text, kLeft + 1 + gpu::strokes::TextWidth(text, height) / 2, y, height, half, c);
    };
    left(done ? "UNLOCKED" : busy ? "DECRYPTING" : "READY", 17, 12, 1.15f, kGold * in);
    if (lock) {
        const std::string percent = std::to_string(int(part * 100)) + "%";
        Text(s, percent, kRight - 1 - gpu::strokes::TextWidth(percent.c_str(), 12) / 2, 17, 12, 1.15f, kPale * in);
    } else {
        Clock(s, m, kRight - 22, 17, 12, 1.15f, kPale * in);
    }
    Line(s, 128 - 117 * in, 29, 128 + 117 * in, 29, 0.6f, kGold * 0.5f);

    // the lock's four digits
    const float blink = done ? 0.75f + 0.25f * std::sin(t * 7) : 1;
    for (int i = 0; i < 4; i++) {
        const float x = kLeft + 59.4f * float(i), here = Ease((m.on - 0.35f - 0.06f * float(i)) / 0.3f);
        const Area a{x, 37, x + 55.8f, 84};
        const bool known = lock && i < found, next = busy && i == found;
        if (known) Box(s, a, 3, kGold * (0.26f * blink * here));
        Frame(s, a, 3, known ? 1.1f : 0.7f, (known ? kPale : kGold * (next ? 0.85f : 0.40f)) * here);
        const char digit[2] = {known ? m.code[i] : lock ? kSigns[int(Chance(uint32_t(m.time * 22), uint32_t(i)) * 9.99f)] : '-', 0};
        Text(s, digit, x + 27.9f, 60.5f, 30, known ? 2.3f : 1.5f, (known ? kPale : kGold * (next ? 0.75f : lock ? 0.40f : 0.30f)) * here);
    }

    // the stream it looks in: rows that move up through the marked one, those of the digits it has found brighter
    constexpr float kFirstRow = 99, kRow = 15.4f, kColumn = 19.75f;
    constexpr int kRows = 5, kColumns = 12, kMarked = 2;
    static thread_local double moved = 0, before = 0;
    moved += std::clamp(m.time - before, 0.0, 0.1) * (busy ? 9.0 : done ? 0.0 : 0.8);
    before = m.time;
    const uint32_t row = uint32_t(moved);
    for (int r = 0; r < kRows; r++) {
        for (int c = 0; c < kColumns; c++) {
            const char sign[2] = {kSigns[int(Chance(row + uint32_t(r), uint32_t(c) * 7 + 5) * 15.99f)], 0};
            const bool mine = lock && c / 3 < found, hot = r == kMarked;
            const Light light = (mine && hot ? kPale : kGold * (hot ? 0.75f : mine ? 0.62f : 0.34f)) * in;
            Text(s, sign, kLeft + 8.5f + kColumn * float(c), kFirstRow + kRow * float(r), 9.2f, hot ? 1.0f : 0.8f, light);
        }
    }
    const float marked = kFirstRow + kRow * kMarked;
    Frame(s, {kLeft - 1, marked - 8, kRight + 1, marked + 8}, 2, 0.7f, kGold * in);
    Line(s, kLeft, 172, kRight, 172, 0.6f, kGold * (0.45f * in));

    // the signal it listens to
    std::vector<Segment> wave;
    const float loud = busy ? 1.0f : 0.4f;
    Pt last{};
    for (int i = 0; i <= 78; i++) {
        const float x = kLeft + 3 * float(i), bell = std::sin(float(i) / 78 * kPi);
        const float y = 199 + bell * loud * (11 * std::sin(x * 0.085f + t * 5) + 6 * std::sin(x * 0.23f - t * 8.3f) + 3 * std::sin(x * 0.61f + t * 13)) * in;
        if (i) wave.push_back({last, {x, y}});
        last = {x, y};
    }
    Lines(s, wave, 0.8f, kGold * (0.9f * in));

    // how far it is
    for (int i = 0; i < 40; i++) {
        const float x = kLeft + 5.87f * float(i);
        const bool lit = part * 40 > float(i);
        const float idle = lock ? 0 : std::exp(-std::fabs(std::fmod(t * 20, 56.0f) - 8 - float(i)) * 0.5f);
        Box(s, {x, 229, x + 4, 243}, 0.8f, (lit ? kPale * 0.85f : kGold * (0.16f + 0.5f * idle)) * in);
    }
    return Finish(s, m);
}

}  // namespace game::gadget_art
