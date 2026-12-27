#include "game/terminal_art.h"

#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <tuple>
#include <utility>

namespace game::terminal_art {

namespace {

using namespace paint;

// the screens are wider than tall, so they are drawn 512 by 430 and stretched to their square texture
constexpr int kW = int(kSide), kH = 430;
constexpr float kWide = float(kW), kTall = float(kH);

constexpr Light kRed{0.92f, 0.07f, 0.06f};
constexpr Light kPink{1.0f, 0.55f, 0.50f};
constexpr Light kMaroon{0.17f, 0.010f, 0.014f};
constexpr Light kIce{0.70f, 0.93f, 1.0f};
constexpr Light kNavy{0.010f, 0.055f, 0.13f};
constexpr Light kWhite{1, 1, 1};
constexpr Light kGreen{0.30f, 0.95f, 0.42f};
constexpr Light kAmber{1.0f, 0.66f, 0.16f};

Light Mix(Light a, Light b, float t) {
    t = Clamp(t);
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}
void Add(Light& p, Light c, float k) { p = {p.r + c.r * k, p.g + c.g * k, p.b + c.b * k}; }
float Turns(double time, float each) { return float(std::fmod(time / each, 1.0)); }
float Hour(double time) { return float(std::fmod(time, 3600.0)); }

template <class Colour>
void Fill(Screen& s, Colour colour) {
    for (int y = 0; y < s.h; y++) {
        for (int x = 0; x < s.w; x++) s.px[size_t(y) * s.w + x] = colour(float(x) + 0.5f, float(y) + 0.5f);
    }
}

// ---- small type: every letter is drawn once at a size, then copied

struct Letter {
    int w = 0, h = 0;
    std::vector<float> ink;
};

constexpr char kCyr = char(0xC0);  // А, as one byte

// Russian written as one byte a letter, for the letters below: А to Я as Windows-1251 has them
std::string Ru(const char* utf8) {
    std::string out;
    for (const uint8_t* p = reinterpret_cast<const uint8_t*>(utf8); *p; p++) {
        uint32_t code = *p;
        if ((code & 0xE0) == 0xC0 && p[1]) code = (code & 0x1F) << 6 | (*++p & 0x3F);
        out += code >= 0x410 && code < 0x430 ? char(0xC0 + (code - 0x410)) : char(code);
    }
    return out;
}

// the signs a program has and the buttons' letters do not, in a box of 4 by 6
struct Extra {
    char c;
    std::vector<Segment> lines;
};

std::vector<Segment> Strokes(char c, float cx, float cy, float height) {
    static const std::vector<Extra> extras = {
        {':', {{{2, 1.6f}, {2, 1.7f}}, {{2, 4.5f}, {2, 4.6f}}}},
        {'<', {{{3.2f, 1}, {0.8f, 3}}, {{0.8f, 3}, {3.2f, 5}}}},
        {'>', {{{0.8f, 1}, {3.2f, 3}}, {{3.2f, 3}, {0.8f, 5}}}},
        {'(', {{{2.8f, 0}, {1.6f, 1.6f}}, {{1.6f, 1.6f}, {1.6f, 4.4f}}, {{1.6f, 4.4f}, {2.8f, 6}}}},
        {')', {{{1.2f, 0}, {2.4f, 1.6f}}, {{2.4f, 1.6f}, {2.4f, 4.4f}}, {{2.4f, 4.4f}, {1.2f, 6}}}},
        // the Russian letters that Latin ones do not look like (Ru)
        {kCyr + 1, {{{4, 0}, {0, 0}}, {{0, 0}, {0, 6}}, {{0, 6}, {3, 6}}, {{3, 6}, {4, 5}}, {{4, 5}, {4, 3.8f}},
                    {{4, 3.8f}, {3, 2.8f}}, {{3, 2.8f}, {0, 2.8f}}}},                                                // Б
        {kCyr + 3, {{{0, 6}, {0, 0}}, {{0, 0}, {4, 0}}}},                                                       // Г
        {kCyr + 4, {{{1, 0}, {3.4f, 0}}, {{1, 0}, {0.5f, 4.8f}}, {{3.4f, 0}, {3.4f, 4.8f}}, {{-0.2f, 4.8f}, {4.2f, 4.8f}},
                    {{-0.2f, 4.8f}, {-0.2f, 6}}, {{4.2f, 4.8f}, {4.2f, 6}}}},                                    // Д
        {kCyr + 7, {{{0, 0.8f}, {0.8f, 0}}, {{0.8f, 0}, {3.2f, 0}}, {{3.2f, 0}, {4, 0.8f}}, {{4, 0.8f}, {4, 2.2f}},
                    {{4, 2.2f}, {3.2f, 3}}, {{3.2f, 3}, {1.4f, 3}}, {{3.2f, 3}, {4, 3.8f}}, {{4, 3.8f}, {4, 5.2f}},
                    {{4, 5.2f}, {3.2f, 6}}, {{3.2f, 6}, {0.8f, 6}}, {{0.8f, 6}, {0, 5.2f}}}},                       // З
        {kCyr + 8, {{{0, 0}, {0, 6}}, {{0, 6}, {4, 0}}, {{4, 0}, {4, 6}}}},                                       // И
        {kCyr + 11, {{{0, 6}, {0.9f, 5.2f}}, {{0.9f, 5.2f}, {1.4f, 0}}, {{1.4f, 0}, {4, 0}}, {{4, 0}, {4, 6}}}},  // Л
        {kCyr + 15, {{{0, 6}, {0, 0}}, {{0, 0}, {4, 0}}, {{4, 0}, {4, 6}}}},                                      // П
        {kCyr + 23, {{{0, 0}, {0, 2.4f}}, {{0, 2.4f}, {0.8f, 3.2f}}, {{0.8f, 3.2f}, {4, 3.2f}}, {{4, 0}, {4, 6}}}},  // Ч
        {kCyr + 24, {{{0, 0}, {0, 6}}, {{2, 0}, {2, 6}}, {{4, 0}, {4, 6}}, {{0, 6}, {4, 6}}}},                    // Ш
        {kCyr + 27, {{{0, 0}, {0, 6}}, {{0, 6}, {2, 6}}, {{2, 6}, {2.8f, 5.2f}}, {{2.8f, 5.2f}, {2.8f, 3.7f}},
                     {{2.8f, 3.7f}, {2, 2.9f}}, {{2, 2.9f}, {0, 2.9f}}, {{4, 0}, {4, 6}}}},                              // Ы
        {kCyr + 28, {{{0, 0}, {0, 6}}, {{0, 6}, {3, 6}}, {{3, 6}, {4, 5}}, {{4, 5}, {4, 3.8f}}, {{4, 3.8f}, {3, 2.8f}},
                     {{3, 2.8f}, {0, 2.8f}}}},                                                                    // Ь
        {kCyr + 30, {{{0, 0}, {0, 6}}, {{0, 3}, {1.4f, 3}}, {{2.2f, 0}, {3.2f, 0}}, {{3.2f, 0}, {4, 1}}, {{4, 1}, {4, 5}},
                     {{4, 5}, {3.2f, 6}}, {{3.2f, 6}, {2.2f, 6}}, {{2.2f, 6}, {1.4f, 5}}, {{1.4f, 5}, {1.4f, 1}},
                     {{1.4f, 1}, {2.2f, 0}}}},                                                                    // Ю
    };
    // and those that do
    static constexpr char kLatin[32] = {'A', 0, 'B', 0, 0, 'E', 0, 0, 0, 0, 'K', 0, 'M', 'H', 'O', 0, 'P', 'C', 'T', 'Y', 0, 'X', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};  // А to Я
    if (uint8_t(c) >= uint8_t(kCyr) && kLatin[uint8_t(c) - uint8_t(kCyr)]) c = kLatin[uint8_t(c) - uint8_t(kCyr)];
    for (const Extra& e : extras) {
        if (e.c != c) continue;
        std::vector<Segment> out;
        float k = height / 6;
        auto at = [&](Pt p) { return Pt{cx + (p.x - 2) * k, cy + (p.y - 3) * k}; };
        for (const Segment& l : e.lines) out.push_back({at(l.a), at(l.b)});
        return out;
    }
    char text[2] = {c, 0};
    return gpu::strokes::TextStrokes(text, cx, cy, height);
}

const Letter& LetterOf(char c, float height, float half) {
    thread_local std::map<std::tuple<char, int, int>, Letter> letters;
    Letter& l = letters[{c, int(height * 8), int(half * 16)}];
    if (l.w) return l;
    l.w = int(height * 0.7f + half * 2) + 3, l.h = int(height + half * 2) + 3;
    l.ink.resize(size_t(l.w) * l.h);
    std::vector<Segment> lines = Strokes(c, float(l.w) / 2, float(l.h) / 2, height);
    for (int y = 0; y < l.h && !lines.empty(); y++) {
        for (int x = 0; x < l.w; x++) {
            float d = 1e9f;
            for (const Segment& s : lines) d = std::min(d, ToSegment(float(x) + 0.5f, float(y) + 0.5f, s));
            l.ink[size_t(y) * l.w + x] = Edge(d - half);
        }
    }
    return l;
}

float Step(float height) { return std::round(height * 0.86f); }

void Put(Screen& s, char c, float cx, float cy, float height, float half, Light colour) {
    if (c == ' ' || !c) return;
    const Letter& l = LetterOf(c, height, half);
    int left = int(std::lround(cx - float(l.w) / 2)), top = int(std::lround(cy - float(l.h) / 2));
    for (int y = std::max(0, -top); y < l.h && top + y < s.h; y++) {
        for (int x = std::max(0, -left); x < l.w && left + x < s.w; x++) {
            float k = l.ink[size_t(y) * l.w + x];
            if (k > 0) Add(s.px[size_t(top + y) * s.w + left + x], colour, k);
        }
    }
}

// from its left edge on
void Type(Screen& s, const std::string& text, float x, float cy, float height, float half, Light colour) {
    float each = Step(height);
    for (size_t i = 0; i < text.size(); i++) Put(s, text[i], x + each * (float(i) + 0.5f), cy, height, half, colour);
}

// a line of some machine's code, the same for the same number
std::string CodeLine(uint32_t n) {
    static constexpr const char* kWords[] = {"MOV", "XOR", "PUSH", "CALL", "JMP", "LEA", "CMP", "TEST", "SHL", "AND", "RET", "INT"};
    static constexpr const char* kPlaces[] = {"EAX", "EBX", "ECX", "EDX", "ESI", "EDI", "EBP", "ESP"};
    auto pick = [&](uint32_t k, uint32_t of) { return std::min(uint32_t(Chance(n, k) * float(of)), of - 1); };
    auto hex = [&](uint32_t k) { return pick(k, 0xFFFF); };
    const char* word = kWords[pick(2, 12)];
    uint32_t at = 0x4000 + n * 4 % 0xBFFF;
    char line[64];
    switch (pick(1, 6)) {
        case 0: std::snprintf(line, sizeof(line), "%04X: %s %s,[%04X]", at, word, kPlaces[pick(3, 8)], hex(4)); break;
        case 1: std::snprintf(line, sizeof(line), "%04X: %04X %04X %04X %04X %04X", at, hex(2), hex(3), hex(4), hex(5), hex(6)); break;
        case 2: std::snprintf(line, sizeof(line), "  <%02X/%02X> KEY(%04X) = %04X%04X;", pick(2, 255), pick(3, 255), hex(4), hex(5), hex(6)); break;
        case 3: std::snprintf(line, sizeof(line), "%04X: %s %s,%s", at, word, kPlaces[pick(3, 8)], kPlaces[pick(4, 8)]); break;
        case 4: std::snprintf(line, sizeof(line), "  Q[%02X] = (%04X + %04X) * %02X;", pick(2, 255), hex(3), hex(4), pick(5, 255)); break;
        default: std::snprintf(line, sizeof(line), "%04X: CALL %04X:%04X ;%02X %02X", at, hex(2), hex(3), pick(4, 255), pick(5, 255)); break;
    }
    return line;
}

// ---- signs

// how far a point is from a polygon's edge, below 0 in it
float ToPolygon(float x, float y, const Pt* p, size_t n) {
    float d = 1e9f;
    bool in = false;
    for (size_t i = 0, j = n - 1; i < n; j = i++) {
        d = std::min(d, ToSegment(x, y, {p[j], p[i]}));
        if ((p[i].y > y) != (p[j].y > y) && x < (p[j].x - p[i].x) * (y - p[i].y) / (p[j].y - p[i].y) + p[i].x) in = !in;
    }
    return in ? -d : d;
}

// the company's bird, traced from the game's own, in a box of 512
constexpr Pt kBird[] = {
    {302, 10},  {281, 24},  {271, 22},  {262, 38},  {249, 43},  {243, 60},  {231, 66},  {227, 86},  {213, 92},  {208, 114},
    {195, 120}, {190, 143}, {180, 152}, {179, 172}, {163, 186}, {158, 206}, {157, 224}, {165, 250}, {177, 272}, {185, 300},
    {187, 330}, {178, 348}, {160, 362}, {130, 376}, {100, 377}, {64, 367},  {88, 384},  {120, 391}, {156, 395}, {146, 412},
    {168, 406}, {188, 406}, {204, 398}, {213, 410}, {219, 432}, {226, 418}, {245, 440}, {275, 462}, {320, 482}, {372, 495},
    {340, 479}, {300, 455}, {265, 425}, {245, 395}, {235, 360}, {233, 330}, {240, 295}, {255, 268}, {280, 250}, {310, 240},
    {340, 240}, {360, 248}, {380, 270}, {395, 300}, {402, 330}, {405, 370}, {414, 345}, {418, 310}, {408, 272}, {398, 262},
    {392, 242}, {378, 232}, {368, 217}, {345, 207}, {320, 205}, {288, 214}, {300, 196}, {318, 185}, {336, 178}, {310, 168},
    {290, 167}, {272, 180}, {258, 200}, {247, 208}, {240, 190}, {243, 165}, {250, 140}, {258, 112}, {270, 84},  {281, 48},
};
constexpr int kField = 256;

// how far each place of the box is from the bird
const std::vector<float>& BirdField() {
    static const std::vector<float> field = [] {
        std::vector<float> f(size_t(kField) * kField);
        for (int y = 0; y < kField; y++) {
            for (int x = 0; x < kField; x++) f[size_t(y) * kField + x] = ToPolygon(float(x) * 2 + 1, float(y) * 2 + 1, kBird, std::size(kBird));
        }
        return f;
    }();
    return field;
}

// the bird size tall round a middle
float ToBird(float x, float y, float cx, float cy, float size) {
    float u = Clamp((x - cx) / size + 0.5f) * kField - 0.5f, v = Clamp((y - cy) / size + 0.5f) * kField - 0.5f;
    int x0 = std::clamp(int(u), 0, kField - 2), y0 = std::clamp(int(v), 0, kField - 2);
    float fx = Clamp(u - float(x0)), fy = Clamp(v - float(y0));
    const float* f = &BirdField()[size_t(y0) * kField + x0];
    float d = (f[0] * (1 - fx) + f[1] * fx) * (1 - fy) + (f[kField] * (1 - fx) + f[kField + 1] * fx) * fy;
    return d * size / 512;
}

// Q's sign as the game has it, in a box of 384: a ring and the tail across it, which slides in from 0 to 1
constexpr float kQBox = 384, kQRing = 129, kQMiddle = 180, kQThick = 21;
float ToQ(float x, float y, float cx, float cy, float size, float tail = 1) {
    static constexpr Pt kTail[] = {{176, 212}, {226, 211}, {266, 245}, {338, 327}, {288, 329}, {232, 268}};
    float k = kQBox / size, u = (x - cx) * k + kQBox / 2, v = (y - cy) * k + kQBox / 2;
    float d = std::fabs(std::hypot(u - kQBox / 2, v - kQMiddle) - kQRing) - kQThick, slide = (1 - tail) * 90;
    if (tail > 0) d = std::min(d, ToPolygon(u + slide, v + slide, kTail, std::size(kTail)));
    return d / k;
}

void Bird(Screen& s, float cx, float cy, float size, Light c, float glow, float far = 26) {
    float room = size / 2 + far;
    s.Add({cx - room, cy - room, cx + room, cy + room}, c, [&](float x, float y) {
        float d = ToBird(x, y, cx, cy, size), g = Clamp(1 - d / far);
        return Edge(d) + (d > 0 ? glow * g * g : 0);
    });
}

void Padlock(Screen& s, float cx, float cy, float size, float open, Light c) {
    float k = size / 24, up = open * 4 * k, half = 1.7f * k, wide = 5.6f * k;
    Box(s, {cx - 9 * k, cy - k, cx + 9 * k, cy + 12 * k}, 2 * k, c);
    Arc(s, cx, cy - 5 * k - up, wide, kPi, kPi, half, c);
    Line(s, cx - wide, cy - 5 * k - up, cx - wide, cy - k, half, c);
    Line(s, cx + wide, cy - 5 * k - up, cx + wide, cy - (open > 0 ? 3.4f * k + up : k), half, c);
}

void KeySign(Screen& s, float cx, float cy, float size, Light c) {
    float k = size / 24;
    Arc(s, cx - 6 * k, cy, 4.6f * k, 0, kTurn, 1.7f * k, c);
    Lines(s, {{{cx - 1.4f * k, cy}, {cx + 11 * k, cy}}, {{cx + 6 * k, cy}, {cx + 6 * k, cy + 4.4f * k}}, {{cx + 10.4f * k, cy}, {cx + 10.4f * k, cy + 5 * k}}},
          1.5f * k, c);
}

enum class Icon { Computer, Folder, Mail, Network, Lock };
constexpr Icon kIcons[] = {Icon::Computer, Icon::Folder, Icon::Mail, Icon::Network, Icon::Lock};  // down a desktop's left

void Draw(Screen& s, Icon icon, float cx, float cy, Light c) {
    switch (icon) {
        case Icon::Computer:
            Frame(s, {cx - 14, cy - 12, cx + 14, cy + 6}, 2, 1.5f, c);
            Box(s, {cx - 9, cy - 7, cx + 9, cy + 1}, 1, c * 0.45f);
            Box(s, {cx - 8, cy + 9, cx + 8, cy + 12}, 1, c);
            break;
        case Icon::Folder:
            Box(s, {cx - 14, cy - 11, cx - 2, cy - 7}, 2, c);
            Box(s, {cx - 14, cy - 6, cx + 14, cy + 11}, 2, c * 0.75f);
            break;
        case Icon::Mail:
            Frame(s, {cx - 14, cy - 10, cx + 14, cy + 10}, 2, 1.5f, c);
            Lines(s, {{{cx - 13, cy - 9}, {cx, cy + 2}}, {{cx, cy + 2}, {cx + 13, cy - 9}}}, 1.2f, c);
            break;
        case Icon::Network:
            Lines(s, {{{cx, cy - 8}, {cx - 11, cy + 8}}, {{cx, cy - 8}, {cx + 11, cy + 8}}, {{cx - 11, cy + 8}, {cx + 11, cy + 8}}}, 1.0f, c * 0.8f);
            Disc(s, cx, cy - 8, 4.5f, c, 0);
            Disc(s, cx - 11, cy + 8, 4.5f, c, 0);
            Disc(s, cx + 11, cy + 8, 4.5f, c, 0);
            break;
        case Icon::Lock: Padlock(s, cx, cy - 2, 24, 0, c); break;
    }
}

// ---- what a screen's glass does to its picture

struct Glitch {
    float tear = 0;   // how far its rows slip
    float split = 0;  // how far red and blue part
    float noise = 0;
};

// drawn wide, it is stretched to the texture's sides
Image Finish(const Screen& s, double time, float pace, Glitch g = {}, uint32_t wide = kSide, uint32_t tall = kSide) {
    Image out{wide, tall, std::vector<uint32_t>(size_t(wide) * tall)};
    const float kRows = float(tall);
    uint32_t tick = uint32_t(time * 24);
    float band = Turns(time, pace) * kRows * 1.4f - kRows * 0.2f;
    for (int y = 0; y < int(tall); y++) {
        float from = (float(y) + 0.5f) * float(s.h) / kRows - 0.5f;
        int y0 = std::clamp(int(from), 0, s.h - 1), y1 = std::min(y0 + 1, s.h - 1);
        float fy = Clamp(from - float(y0));
        int shift = 0, split = 0;
        if (g.tear > 0 || g.split > 0) {
            uint32_t strip = uint32_t(y / 7) + uint32_t(Chance(tick, 5) * 40);
            if (Chance(strip / 2, tick) < 0.15f + 0.4f * Clamp(g.tear / 60)) shift = int((Chance(strip, tick + 1) - 0.5f) * 2 * g.tear);
            split = int(g.split * (0.5f + Chance(tick, 9)));
        }
        float near = Clamp(1 - std::fabs(float(y) - band) / 46);
        float gain = (0.955f + 0.045f * std::cos(float(y) * kTurn / 4)) * (1 + 0.10f * near * near);
        auto mix = [&](float Light::* part, int x) {
            x = std::clamp(x, 0, s.w - 1);
            return s.px[size_t(y0) * s.w + x].*part * (1 - fy) + s.px[size_t(y1) * s.w + x].*part * fy;
        };
        for (int x = 0; x < int(wide); x++) {
            Light p{mix(&Light::r, x + shift + split), mix(&Light::g, x + shift), mix(&Light::b, x + shift - split)};
            if (g.noise > 0) {
                float n = Chance(uint32_t(x / 2) * 7919 + uint32_t(y / 2), tick) * g.noise;
                Add(p, kWhite, n * n);
            }
            float u = float(x) / float(wide) * 2 - 1, v = float(y) / kRows * 2 - 1;
            float k = gain * (1.0f - 0.16f * (u * u * u * u + v * v * v * v));
            auto byte = [&](float value) { return uint32_t(std::lround(255 * Clamp(value * k))); };
            out.px[size_t(y) * wide + x] = 0xFF000000 | byte(p.r) << 16 | byte(p.g) << 8 | byte(p.b);
        }
    }
    return out;
}

// a window: its body, its bar with a cross at its right
void Window(Screen& s, Area a, Light body, Light bar, Light rim, float bar_tall = 17) {
    Cover(s, {a.x0 + 4, a.y0 + 5, a.x1 + 6, a.y1 + 7}, 5, {0, 0, 0}, 0.30f);
    Cover(s, a, 4, body, 0.92f);
    Cover(s, {a.x0, a.y0, a.x1, a.y0 + bar_tall}, 4, bar, 0.95f);
    Frame(s, a, 4, 0.8f, rim);
    float cy = a.y0 + bar_tall / 2, x = a.x1 - 10;
    Lines(s, {{{x - 3, cy - 3}, {x + 3, cy + 3}}, {{x - 3, cy + 3}, {x + 3, cy - 3}}}, 0.8f, rim);
    Box(s, {a.x0 + 7, cy - 2, a.x0 + 7 + (a.x1 - a.x0) * 0.32f, cy + 2}, 1.5f, rim * 0.9f);
}

// lines of text too small to read, typed up to a share of them
void Writing(Screen& s, Area a, float each, uint32_t seed, float typed, Light c) {
    int rows = int((a.y1 - a.y0) / each);
    float left = typed * float(rows);
    for (int r = 0; r < rows && left > 0; r++, left -= 1) {
        uint32_t line = seed + uint32_t(r);
        if (Chance(line, 77) < 0.14f) continue;
        float x = a.x0, end = a.x0 + (a.x1 - a.x0) * (0.45f + 0.55f * Chance(line, 5)) * Clamp(left), y = a.y0 + each * float(r);
        for (uint32_t w = 0; x < end; w++) {
            float wide = 6 + 22 * Chance(line * 31, w);
            Box(s, {x, y, std::min(x + wide, end), y + each * 0.42f}, 1.2f, c * (0.75f + 0.25f * Chance(w, line)));
            x += wide + 4;
        }
    }
}

void Clock(Screen& s, const Scene& m, float x, float y, float height, float half, Light c) {
    char text[8];
    std::snprintf(text, sizeof(text), "%02d%c%02d", m.hour, std::fmod(m.time, 1.0) < 0.6 ? ':' : ' ', m.minute);
    Type(s, text, x, y, height, half, c);
}

// ---- the red desktop, and what the Q-Worm does to it

constexpr float kBirdX = 276, kBirdY = 222, kBirdSize = 400;

Screen RedDesk(const Scene& m) {
    static const Screen still = [] {
        Screen s(kW, kH);
        Fill(s, [](float x, float y) {
            float r = std::hypot((x - kWide * 0.55f) / kWide, (y - kTall * 0.5f) / kTall);
            Light c = Mix({0.42f, 0.022f, 0.026f}, kMaroon, r * 1.7f);
            return int(x) % 32 == 0 || int(y) % 32 == 0 ? c * 1.22f : c;
        });
        Bird(s, kBirdX, kBirdY, kBirdSize, {0.52f, 0.10f, 0.09f}, 0.22f, 40);
        for (int i = 0; i < 5; i++) {
            float y = 62 + 73 * float(i);
            Area cell{28, y - 22, 80, y + 22};
            Cover(s, cell, 6, {0.30f, 0.012f, 0.016f}, 0.7f);
            Frame(s, cell, 6, 0.8f, kRed * 0.7f);
            Draw(s, kIcons[i], 54, y, kPink * 0.95f);
            Box(s, {35, y + 27, 73, y + 30}, 1.5f, kPink * 0.5f);
        }
        Frame(s, {9, 9, kWide - 9, kTall - 9}, 5, 4, kRed);
        Frame(s, {17, 17, kWide - 17, kTall - 17}, 3, 0.7f, kRed * 0.55f);
        return s;
    }();
    Screen s = still;
    float t = Hour(m.time);
    float sweep = Turns(m.time, 5.5f) * 900 - 200;  // light passing over the bird
    s.Add({80, 20, 470, 424}, kPink, [&](float x, float y) {
        float near = Clamp(1 - std::fabs(x + y * 0.5f - sweep) / 60);
        return near > 0 ? 0.35f * near * near * Edge(ToBird(x, y, kBirdX, kBirdY, kBirdSize)) : 0;
    });
    Light body{0.30f, 0.020f, 0.026f}, bar{0.66f, 0.04f, 0.04f};
    Window(s, {128, 42, 344, 168}, body, bar, kPink * 0.9f);
    uint32_t page = uint32_t(m.time / 9);
    Writing(s, {140, 72, 330, 160}, 12, 40 + page * 13, std::min(Turns(m.time, 9) * 1.5f, 1.0f), kPink * 0.85f);
    Window(s, {286, 258, 478, 388}, body, bar, kPink * 0.9f);
    std::vector<Segment> graph;  // its load, which runs on
    Pt last{};
    for (int i = 0; i <= 42; i++) {
        float x = 296 + 4.1f * float(i), k = x * 0.05f + t * 1.6f;
        Pt next{x, 328 + 22 * std::sin(k) * std::sin(k * 0.37f + 1) + 9 * std::sin(k * 2.7f)};
        if (i) graph.push_back({last, next});
        last = next;
    }
    for (int i = 1; i < 4; i++) Line(s, 296, 276 + 26 * float(i), 468, 276 + 26 * float(i), 0.4f, kRed * 0.6f);
    Lines(s, graph, 1.2f, kPink);
    Disc(s, last.x, last.y, 2.6f, kWhite * 0.8f);
    for (int i = 0; i < 10; i++) {
        float x = 296 + 17.4f * float(i), lit = Chance(uint32_t(i), uint32_t(m.time * 3)) > 0.4f ? 0.85f : 0.25f;
        Box(s, {x, 373, x + 13, 379}, 1, kPink * lit);
    }
    Bird(s, 424, 72, 64, kPink * 0.95f, 0.25f, 10);
    Clock(s, m, 394, 122, 14, 1.0f, kPink);
    return s;
}

// seconds after the Q-Worm's use: its disc is in the computer, then the computer fails to read it, ...
constexpr float kFound = 1.9f, kDiscIn = kFound + 1.2f, kCode = kDiscIn + 0.45f, kTaken = kCode + 2.6f;

// the disc the computer finds
void FoundDisc(Screen& s, float t) {
    float in = Ease((t - kFound) / 0.25f);
    if (in <= 0) return;
    float cy = 224, half = 46 * in, cx = 198;
    Area box{152, cy - half, 360, cy + half};
    Cover(s, box, 6, {0.05f, 0.03f, 0.01f}, 0.94f * in);
    Frame(s, box, 6, 1.4f, kGold * in);
    if (in < 1) return;
    Arc(s, cx, cy, 28, 0, kTurn, 1.6f, kPale);
    Arc(s, cx, cy, 8, 0, kTurn, 1.6f, kPale);
    for (float side : {0.0f, kPi}) Arc(s, cx, cy, 18, t * 5 + side, 1.4f, 4, kGold * 0.8f);
    for (int i = 0; i < 12; i++) {
        float x = 240 + 9 * float(i);
        bool lit = Clamp((t - kFound - 0.3f) / 0.8f) * 12 > float(i);
        Box(s, {x, cy - 10, x + 6, cy + 10}, 1, lit ? kPale * 0.95f : kDeep * 0.6f);
    }
}

// worms crawl over the screen's cells to and fro, and what they have been over is MI6's
constexpr int kAcross = 16, kDown = 14, kWorms = 4;
constexpr float kCell = kWide / kAcross, kCellTall = kTall / kDown;

// seconds since a worm's head was on the cell, below 0 before it comes
float SinceWorm(int column, int row, float t) {
    constexpr int kRows[kWorms + 1] = {0, 4, 7, 11, 14};
    int worm = 0;
    while (row >= kRows[worm + 1]) worm++;
    int rows = kRows[worm + 1] - kRows[worm], r = row - kRows[worm];
    if (worm % 2) r = rows - 1 - r;  // up from its foot
    int order = r * kAcross + ((r + worm) % 2 ? kAcross - 1 - column : column);
    float crawl = kTaken - kCode - 0.75f;
    return t - kCode - 0.35f - 0.08f * float(worm) - float(order) / float(rows * kAcross) * crawl;
}

constexpr float kCodeRow = 15, kCodeLetter = 10.5f;

Screen HackedCode(const Scene& m) {
    float running = m.hack - kCode;
    Screen s(kW, kH);
    float since[kDown][kAcross];
    for (int r = 0; r < kDown; r++) {
        for (int c = 0; c < kAcross; c++) since[r][c] = SinceWorm(c, r, m.hack);
    }
    auto cell = [&](float x, float y) {
        return since[std::clamp(int(y / kCellTall), 0, kDown - 1)][std::clamp(int(x / kCell), 0, kAcross - 1)];
    };
    // the bird goes cell by cell, and Q's sign comes up where it was
    Fill(s, [&](float x, float y) {
        float w = cell(x, y), d = w < 0 ? ToBird(x, y, 256, 214, 390) : ToQ(x, y, 256, 214, 300);
        Light p = w < 0 ? Light{0.085f, 0.004f, 0.006f} : Light{0.040f, 0.024f, 0.006f};
        Add(p, w < 0 ? Light{0.34f, 0.020f, 0.022f} : Light{0.27f, 0.165f, 0.045f}, Edge(d));
        if (w >= 0) Add(p, kGold, 0.55f * Clamp(1 - w / 0.35f));
        return p;
    });
    // the code runs up faster and faster
    float gone = running * 14 + running * running * 9, each = Step(kCodeLetter);
    uint32_t first = uint32_t(gone);
    for (int r = 0; r < int(kTall / kCodeRow) + 2; r++) {
        uint32_t n = first + uint32_t(r);
        float y = (float(r) - (gone - float(first))) * kCodeRow + 8;
        std::string line = CodeLine(n);
        line.resize(48, ' ');
        char hex[8];
        std::snprintf(hex, sizeof(hex), "%04X", uint32_t(Chance(n, 33) * 65535));
        line += hex;
        bool strong = Chance(n, 91) > 0.72f;
        for (size_t i = 0; i < line.size(); i++) {
            float x = 16 + each * (float(i) + 0.5f);
            bool ours = cell(x, y) >= 0;
            Light c = strong ? (ours ? kPale : kPink) : (ours ? kGold : kRed) * 0.72f;
            Put(s, line[i], x, y, kCodeLetter, 0.75f, i < 48 ? c : c * 0.7f);
        }
    }
    // the worms
    constexpr float kBody = 0.34f;  // seconds from head to tail
    for (int r = 0; r < kDown; r++) {
        for (int c = 0; c < kAcross; c++) {
            float w = since[r][c];
            if (w < 0 || w > kBody) continue;
            float k = 1 - w / kBody, pad = 2 + 9 * (1 - k);
            Area a{float(c) * kCell + pad, float(r) * kCellTall + pad, float(c + 1) * kCell - pad, float(r + 1) * kCellTall - pad};
            Cover(s, a, 5, Mix(kGold, {1, 0.96f, 0.82f}, k * k), 0.9f);
        }
    }
    // how far it is
    float done = Clamp(running / (kTaken - kCode));
    Area box{146, 322, 366, 388};
    Cover(s, box, 6, {0.03f, 0.018f, 0.005f}, 0.93f);
    Frame(s, box, 6, 1.4f, kGold);
    char number[8];
    std::snprintf(number, sizeof(number), "%03d", int(done * 100));
    Text(s, number, 256, 345, 22, 2.0f, kPale);
    for (int i = 0; i < 20; i++) {
        float x = 158 + 9.9f * float(i);
        Box(s, {x, 368, x + 7.5f, 378}, 1, float(i) < done * 20 ? kPale * 0.95f : kDeep * 0.5f);
    }
    return s;
}

Screen Taken(const Scene& m) {
    constexpr float kX = 256, kY = 188, kSize = 250, kScale = kSize / kQBox, kRing = kQRing * kScale, kMiddle = kY + (kQMiddle - kQBox / 2) * kScale;
    float t = m.hack - kTaken, beat = 0.5f + 0.5f * std::sin(Hour(m.time) * 2.4f);
    Screen s(kW, kH);
    Fill(s, [&](float x, float y) {
        return Mix({0.115f, 0.068f, 0.016f}, {0.022f, 0.013f, 0.004f}, std::hypot(x - kX, y - kY) / 330);
    });
    float gone = float(std::fmod(m.time * 2.2, 100000.0));  // its code is ours now, far behind
    uint32_t first = uint32_t(gone);
    for (int r = 0; r < int(kTall / kCodeRow) + 2; r++) {
        float y = (float(r) - (gone - float(first))) * kCodeRow + 8;
        Type(s, CodeLine(first + uint32_t(r)), 16, y, kCodeLetter, 0.7f, kGold * 0.13f);
    }
    for (int i = 0; i < 4; i++) {  // rings that run out from the sign
        float out = t - 0.16f * float(i), r = 40 + 420 * out;
        if (out > 0 && r < 460) Arc(s, kX, kMiddle, r, 0, kTurn, 2.5f, kPale * (0.7f * Clamp(1 - r / 460)));
    }
    float slow = Turns(m.time, 3.4f);
    if (t > 1.5f) Arc(s, kX, kMiddle, kRing + 22 + 130 * slow, 0, kTurn, 1.2f, kGold * (0.4f * (1 - slow)));
    for (uint32_t i = 0; i < 42 && t < 1.6f; i++) {  // sparks
        float a = Chance(i, 1) * kTurn, r = 60 + (120 + 260 * Chance(i, 2)) * std::sqrt(std::max(t, 0.0f));
        float fade = Clamp(1 - t / (0.8f + 0.8f * Chance(i, 3))), x = kX + std::cos(a) * r, y = kMiddle + std::sin(a) * r;
        if (fade > 0) Box(s, {x - 3, y - 3, x + 3, y + 3}, 1, kPale * fade);
    }
    // the dial round it
    float in = Ease((t - 0.35f) / 0.6f), turn = Hour(m.time) * 0.35f;
    for (int i = 0; i < 48 && float(i) / 48 < in; i++) {
        float a = float(i) * kTurn / 48 + turn, from = kRing + 27, to = from + (i % 4 ? 5 : 11);
        Line(s, kX + std::cos(a) * from, kMiddle + std::sin(a) * from, kX + std::cos(a) * to, kMiddle + std::sin(a) * to, 0.9f,
             kGold * (i % 4 ? 0.45f : 0.9f));
    }
    for (float side : {0.0f, kPi}) Arc(s, kX, kMiddle, kRing + 46, side - turn * 1.7f, 1.2f * in, 2.0f, kGold);
    // Q's sign draws itself, then beats as the game's does
    float drawn = Ease(t / 0.45f), tail = Ease((t - 0.35f) / 0.2f), light = 0.80f + 0.20f * beat;
    s.Add({kX - 170, kY - 170, kX + 170, kY + 170}, kPale, [&](float x, float y) {
        if (drawn < 1 && Wrap(std::atan2(y - kMiddle, x - kX) + kPi / 2) > drawn * kTurn) return 0.0f;
        float d = ToQ(x, y, kX, kY, kSize, tail), g = Clamp(1 - d / 30);
        return light * Edge(d) + (d > 0 ? (0.14f + 0.16f * beat) * g * g : 0);
    });
    // what was locked is open
    for (int i = 0; i < 5; i++) {
        float open = Ease((t - 0.7f - 0.16f * float(i)) / 0.22f), x = kX + 52 * float(i - 2);
        Area a{x - 21, 352, x + 21, 396};
        Cover(s, a, 5, open > 0 ? kGold * 0.35f : kMaroon, 0.8f);
        Frame(s, a, 5, 1.1f, Mix(kRed * 0.8f, kGold, open));
        Padlock(s, x, 374, 22, open, Mix(kRed, kPale, open));
    }
    float flash = Clamp(1 - t / 0.45f);
    for (Light& p : s.px) {
        if (flash > 0) p = Mix(p, {1, 0.93f, 0.74f}, flash * flash);
    }
    return s;
}

// a field of six-sided cells: how far a point is from its cell's edge, and which cell that is
std::pair<float, uint32_t> Hexes(float x, float y, float size) {
    constexpr float kRow = 0.866f;
    float u = x / size, v = y / (size * kRow), best = 1e9f, next = 1e9f;
    int row = int(std::floor(v + 0.5f));
    uint32_t which = 0;
    for (int r = row - 1; r <= row + 1; r++) {
        float off = r & 1 ? 0.5f : 0.0f;
        int column = int(std::floor(u - off + 0.5f));
        for (int c = column - 1; c <= column + 1; c++) {
            float d = std::hypot(u - float(c) - off, (v - float(r)) * kRow);
            if (d < best) {
                next = best, best = d, which = uint32_t(c * 131 + r * 977 + 100000);
            } else {
                next = std::min(next, d);
            }
        }
    }
    return {(next - best) * size / 2, which};
}

// dark letters on a lit bar
void Printed(Screen& s, const char* text, float x, float cy, float height, float half, Light c, float gap = 8) {
    float each = Step(height) + gap;
    for (size_t i = 0; text[i]; i++) {
        for (const Segment& l : Strokes(text[i], x + each * (float(i) + 0.5f), cy, height)) {
            for (int k = 0; k <= 8; k++) {
                float u = float(k) / 8, px = l.a.x + (l.b.x - l.a.x) * u, py = l.a.y + (l.b.y - l.a.y) * u;
                Cover(s, {px - half, py - half, px + half, py + half}, half, c);
            }
        }
    }
}

// ---- the space station's, in the last mission's opening

constexpr Light kSky{0.36f, 0.78f, 1.0f};

// blue glass, lit from one side
void Station(Screen& s, float lit_x, float lit_y) {
    Fill(s, [&](float x, float y) {
        Light c = Mix({0.05f, 0.36f, 0.66f}, {0.012f, 0.060f, 0.13f}, std::hypot((x - lit_x) / kWide, (y - lit_y) / kTall) * 1.5f);
        if (int(x) % 32 == 0 || int(y) % 32 == 0) Add(c, kSky, 0.03f);
        return c;
    });
}

// the land, 64 places round the world and 24 from the north down to the south
constexpr const char* kLand[] = {
    "              #  ######                        #                ",
    "      #    ## ###########          #      #  ####    ##         ",
    " ################ ######      ##  ## ########################## ",
    " ################  ###   #   ###################################",
    "  # ############# ##        # ##############################  # ",
    "        ##########  ##      ### #########################  ##   ",
    "         ###########       ############################   #     ",
    "          #########         ########## ################# #      ",
    "          ########         ### # ###### ################ ##     ",
    "          #######          ##    ######################  #      ",
    "           #### #         ##########  #################         ",
    "            ##  #         ############## #### ########          ",
    "             ###  #       ########## ###   ##  ###  #           ",
    "               ##         ############      #  ##   #           ",
    "                #####      ############     #   #  ##           ",
    "                 #######     ########           # ## #          ",
    "                 #########    ######             ## # ##        ",
    "                  ########    ######              #   ##        ",
    "                   #######    ###### #              ######      ",
    "                   ######      ####  #             #########    ",
    "                   #####       ####                #########    ",
    "                   ####         ##                  #   ###   # ",
    "                   ###                                   #   #  ",
    "                   ##                                           ",
};
constexpr int kLandWide = 64, kLandTall = int(std::size(kLand));

}  // namespace

Image Desktop(const Scene& m) {
    if (m.hack < 0) return Finish(RedDesk(m), m.time, 5);
    if (m.hack < kCode) {
        float rise = Clamp((m.hack - kFound) / (kDiscIn - kFound)), in = m.hack >= kDiscIn ? 1.0f : 0.0f;
        bool jolt = in > 0 || Chance(uint32_t(m.hack * 11), 3) < 0.15f + 0.45f * rise;
        Screen s = RedDesk(m);
        FoundDisc(s, m.hack);
        return Finish(s, m.time, 5, {jolt ? 14 * rise + 110 * in : 0, jolt ? 5 * rise + 12 * in : 0, 0.9f * in});
    }
    if (m.hack < kTaken) {
        float start = Clamp(1 - (m.hack - kCode) / 0.35f), end = Clamp(1 - (kTaken - m.hack) / 0.25f), k = start + end;
        return Finish(HackedCode(m), m.time, 1.5f, {50 * k, 8 * k, 0.5f * k});
    }
    float after = Clamp(1 - (m.hack - kTaken) / 0.5f);
    return Finish(Taken(m), m.time, 4, {24 * after, 6 * after, 0});
}

Image Mail(const Scene& m) {
    float t = Hour(m.time);
    Screen s(kW, kH);
    Fill(s, [&](float x, float y) {  // a light sky, as the game's
        Light c = Mix({0.34f, 0.60f, 0.86f}, {0.60f, 0.80f, 0.95f}, y / kTall);
        float cloud = std::sin(x * 0.012f + t * 0.10f + std::sin(y * 0.021f) * 1.3f) * std::sin(y * 0.026f - x * 0.006f + t * 0.06f);
        return Mix(c, {0.78f, 0.90f, 0.98f}, 0.55f * Clamp(cloud));
    });
    for (int i = 0; i < 5; i++) {
        float y = 46 + 74 * float(i);
        Cover(s, {24, y - 21, 72, y + 21}, 7, {0.10f, 0.33f, 0.56f}, kIcons[i] == Icon::Mail ? 0.95f : 0.55f);
        Draw(s, kIcons[i], 48, y, kWhite * 0.9f);
    }
    Cover(s, {0, kTall - 24, kWide, kTall}, 0, {0.05f, 0.20f, 0.34f}, 0.9f);
    Bird(s, 22, kTall - 12, 22, kIce * 0.95f, 0);
    Clock(s, m, kWide - 64, kTall - 12, 11, 0.8f, kIce);
    Area a{96, 50, 482, 378};
    Window(s, a, {0.045f, 0.26f, 0.47f}, kNavy, kIce * 0.8f, 26);
    Cover(s, {a.x0 + 1, a.y0 + 27, a.x1 - 1, a.y0 + 78}, 0, {0.03f, 0.17f, 0.32f}, 0.95f);
    Draw(s, Icon::Mail, a.x0 + 28, a.y0 + 52, kIce);
    Box(s, {a.x0 + 56, a.y0 + 40, a.x0 + 190, a.y0 + 46}, 2, kIce * 0.9f);
    Box(s, {a.x0 + 56, a.y0 + 56, a.x0 + 270, a.y0 + 61}, 2, kIce * 0.5f);
    bool open = m.opened >= 0 && m.code[0];
    float in = open ? Ease(m.opened / 0.45f) : 0;
    Light ink = kIce * (0.62f - 0.2f * in);
    Writing(s, {a.x0 + 18, a.y0 + 94, a.x1 - 18, a.y0 + 180}, 14, 811, 1, ink);
    Writing(s, {a.x0 + 18, a.y0 + (open ? 262.0f : 194.0f), a.x1 - 18, a.y1 - 12}, 14, 947, 1, ink);
    if (!open) return Finish(s, m.time, 6);
    // the code in it, marked
    float cy = a.y0 + 218;
    Area mark{a.x0 + 16, cy - 30 * in, a.x1 - 16, cy + 30 * in};
    Cover(s, mark, 6, {0.02f, 0.11f, 0.20f}, 0.96f);
    Frame(s, mark, 6, 1.6f, kIce * (0.75f + 0.25f * std::sin(t * 4)));
    if (in >= 1) KeySign(s, a.x0 + 62, cy - 3, 44, kIce);
    for (int i = 0; i < 4; i++) {
        float since = m.opened - 0.45f - 0.13f * float(i), x = a.x0 + 138 + 58 * float(i);
        if (since < 0) continue;
        char text[2] = {since >= 0.12f ? m.code[i] : char('0' + int(Chance(uint32_t(m.time * 25), uint32_t(i)) * 9.99f)), 0};
        Frame(s, {x - 21, cy - 21, x + 21, cy + 21}, 4, 0.9f, kIce * 0.55f);
        Text(s, text, x, cy, 26, 2.3f, kWhite);
    }
    return Finish(s, m.time, 6);
}

Image Phoenix(const Scene& m) {
    constexpr float kX = 258, kY = 212, kSize = 372;
    float t = Hour(m.time), sweep = Turns(m.time, 6) * 1000 - 220;
    Screen s(kW, kH);
    Fill(s, [&](float x, float y) {
        Light c = Mix({0.16f, 0.56f, 0.93f}, {0.035f, 0.25f, 0.56f}, std::hypot((x - kX) / kWide, (y - kY) / kTall) * 1.45f);
        auto [edge, which] = Hexes(x + t * 3, y + t * 1.6f, 46);
        float lit = 0.5f + 0.5f * std::sin(t * (0.5f + Chance(which, 4)) + Chance(which, 2) * kTurn);
        Add(c, {0.25f, 0.55f, 0.75f}, 0.10f * lit * lit * lit + 0.16f * Edge(edge - 0.8f));
        return c;
    });
    for (uint32_t i = 0; i < 26; i++) {  // embers that rise
        float life = Turns(m.time + 40 * Chance(i, 1), 5 + 5 * Chance(i, 2)), x = 40 + 440 * Chance(i, 3) + 14 * std::sin(life * 9 + float(i));
        Disc(s, x, kTall * (1.05f - 1.1f * life), 1.4f + 1.4f * Chance(i, 4), kIce * (0.55f * std::sin(life * kPi)), 6);
    }
    s.Add({40, 0, 480, kTall}, {0.95f, 0.98f, 1}, [&](float x, float y) {
        float d = ToBird(x, y, kX, kY, kSize), g = Clamp(1 - d / 34), near = Clamp(1 - std::fabs(x + y * 0.5f - sweep) / 70);
        Light& p = s.px[size_t(y) * kW + size_t(x)];  // the bird itself is white, not the sky with light on it
        p = Mix(p, Mix({0.80f, 0.87f, 0.92f}, kWhite, near * near), Edge(d));
        return (d > 0 ? (0.15f + 0.06f * std::sin(t * 1.3f)) * g * g : 0);
    });
    return Finish(s, m.time, 7);
}

Image Maker(const Scene& m) {
    constexpr Light kSign{0.12f, 0.74f, 0.96f};
    float t = Hour(m.time);
    Screen s(kW, kH);
    Fill(s, [&](float x, float y) {
        Light c = Mix({0.015f, 0.34f, 0.70f}, {0.03f, 0.50f, 0.82f}, 1.1f - (x + y) / (kWide + kTall) * 1.4f);
        auto [edge, which] = Hexes(x + 30, y + 14, 168);
        float fade = Clamp(1.25f - (x + y * 0.8f) / 620), lit = 0.55f + 0.45f * std::sin(t * 0.8f + Chance(which, 6) * kTurn);
        Add(c, {0.02f, 0.42f, 0.50f}, fade * lit * Clamp((edge - 7) * 0.4f));
        Add(c, {0.10f, 0.50f, 0.60f}, fade * 0.5f * Edge(std::fabs(edge - 7) - 1.0f));
        return c;
    });
    Text(s, "MA", 412, 318, 74, 8.5f, kSign);  // after a small d
    Arc(s, 279, 333, 22, 0, kTurn, 8.5f, kSign);
    Line(s, 302, 281, 302, 355, 8.5f, kSign);
    return Finish(s, m.time, 8);
}

Image Cameras(const Scene& m) {
    float t = Hour(m.time);
    Screen s(kW, kH);
    Fill(s, [&](float x, float y) {
        Light c = Mix({0.09f, 0.52f, 0.82f}, {0.05f, 0.16f, 0.29f}, 0.1f + y / kTall * 1.1f);
        Add(c, {0.10f, 0.38f, 0.50f}, 0.7f * Clamp(1 - std::hypot(x - kWide, y) / 300));
        return c;
    });
    constexpr Light kRule{0.18f, 0.55f, 0.74f};
    for (float y : {46.0f, 108.0f, 324.0f}) Line(s, 0, y, kWide, y, 0.8f, kRule);
    Line(s, 18, 0, 18, 324, 0.8f, kRule);
    Line(s, 280, 108, 280, 324, 0.8f, kRule);
    Line(s, 280, 214, kWide, 214, 0.8f, kRule);
    Line(s, 404, 214, 404, kTall, 0.8f, kRule);
    Cover(s, {38, 60, 420, 95}, 5, {0.34f, 0.86f, 0.96f}, 0.95f);
    Printed(s, "CAMERAS ACTIVE", 48, 77.5f, 17, 1.5f, {0.02f, 0.12f, 0.24f});
    if (std::fmod(m.time, 1.2) < 0.8) Cover(s, {392, 70, 407, 85}, 7.5f, {0.85f, 0.10f, 0.08f});
    // the sign, whose camera turns
    Cover(s, {36, 122, 264, 312}, 6, {0.07f, 0.52f, 0.72f}, 0.95f);
    Frame(s, {41, 127, 259, 307}, 4, 1.6f, kIce * 0.9f);
    float turn = -0.62f + 0.22f * std::sin(t * 0.7f), ca = std::cos(turn), sa = std::sin(turn);
    auto at = [&](Pt p) { return Pt{156 + p.x * ca - p.y * sa, 222 + p.x * sa + p.y * ca}; };
    auto part = [&](Pt a, Pt b) {
        Pt p[] = {at(a), at({b.x, a.y}), at(b), at({a.x, b.y})};
        s.Add({41, 127, 259, 307}, kIce * 0.95f, [&](float x, float y) { return Edge(ToPolygon(x, y, p, std::size(p))); });
    };
    Box(s, {147, 136, 163, 197}, 1, kIce * 0.9f);
    part({-44, -24}, {54, 24});
    part({-63, -14}, {-47, 14});
    part({-73, -24}, {-66, 24});
    Pt eye = at({-78, 0});
    for (int i = 1; i <= 3; i++) {  // what it sees
        float shown = Clamp(1.4f - std::fabs(Turns(m.time, 1.6f) * 4 - float(i)));
        Arc(s, eye.x, eye.y, 10 * float(i), turn + kPi - 0.5f, 1.0f, 1.4f, kWhite * shown);
    }
    uint32_t page = uint32_t(m.time / 4);
    Writing(s, {296, 124, 494, 206}, 13, 60 + page, std::min(Turns(m.time, 4) * 2.4f, 1.0f), kIce);
    Writing(s, {296, 230, 392, 316}, 13, 333, 1, kIce * 0.8f);
    Clock(s, m, 420, 262, 17, 1.2f, kIce);
    Writing(s, {32, 340, 386, 416}, 14, 70 + page / 2, 1, kIce * 0.8f);
    Text(s, "A", 458, 372, 54, 6, Light{0.42f, 0.93f, 1.0f} * (0.8f + 0.2f * std::sin(t * 2)));
    for (int i = 0; i < 10; i++) {
        float x = 36 + 10 * float(i);
        Box(s, {x, 18, x + 7, 30}, 1, kIce * (float(i) < 10 * Turns(m.time, 3) ? 0.9f : 0.25f));
    }
    return Finish(s, m.time, 5);
}

Image Console(const Scene& m) {
    constexpr Light kCyan{0.30f, 0.82f, 0.95f};
    constexpr float kX = 356, kY = 168, kR = 82;  // the world
    float t = Hour(m.time);
    Screen s(kW, kH);
    Fill(s, [&](float x, float y) {
        Light c = Mix({0.02f, 0.34f, 0.50f}, {0.0f, 0.10f, 0.19f}, std::hypot((x - 256) / kWide, (y - 200) / kTall) * 1.5f);
        if (int(x) % 24 == 0 || int(y) % 24 == 0) Add(c, kCyan, 0.045f);
        return c;
    });
    Type(s, "NIGHTFIRE", 60, 34, 22, 2.0f, kWhite * 0.95f);
    Clock(s, m, 396, 34, 15, 1.1f, kCyan);
    Line(s, 24, 56, 488, 56, 0.9f, kCyan * 0.8f);
    float run = 24 + Turns(m.time, 3) * 464;
    Line(s, run, 56, std::min(run + 40, 488.0f), 56, 1.8f, kWhite * 0.9f);
    // two columns of data that run up, as the game's
    constexpr float kRow = 14, kLetter = 9.5f;
    float gone = float(std::fmod(m.time * 6, 100000.0));
    uint32_t first = uint32_t(gone);
    for (int r = 0; r < 20; r++) {
        uint32_t n = first + uint32_t(r);
        float y = 64 + (float(r) - (gone - float(first))) * kRow, edge = Clamp(std::min(y - 60, 326 - y) / 14);
        if (edge <= 0 || Chance(n, 7) < 0.12f) continue;
        auto word = [&](uint32_t k) {
            char hex[8];
            std::snprintf(hex, sizeof(hex), "%04X ", uint32_t(Chance(n, k) * 65535));
            return std::string(hex);
        };
        Type(s, word(1), 30, y, kLetter, 0.7f, kCyan * (0.75f * edge));
        std::string data;
        for (uint32_t k = 0, words = 1 + uint32_t(Chance(n, 2) * 2.99f); k < words; k++) data += word(10 + k);
        Type(s, data, 84, y, kLetter, 0.7f, (Chance(n, 8) > 0.82f ? kWhite : kCyan) * edge);
    }
    Line(s, 226, 66, 226, 326, 0.7f, kCyan * 0.5f);
    // the world turns under the platform
    Disc(s, kX, kY, kR, Light{0.02f, 0.20f, 0.32f}, 22);
    Arc(s, kX, kY, kR, 0, kTurn, 1.4f, kWhite * 0.85f);
    for (int i = 0; i < 6; i++) {
        float wide = std::cos(std::fmod(t * 0.28f + float(i) * kPi / 6, kPi)) * kR;
        std::vector<Segment> lines;
        auto point = [&](int k) {
            float a = -kPi / 2 + kPi * float(k) / 14;
            return Pt{kX + wide * std::cos(a), kY + kR * std::sin(a)};
        };
        for (int k = 0; k < 14; k++) lines.push_back({point(k), point(k + 1)});
        Lines(s, lines, 0.6f, kCyan * 0.55f);
    }
    for (float v : {-0.6f, -0.3f, 0.0f, 0.3f, 0.6f}) {
        float half = std::sqrt(1 - v * v) * kR;
        Line(s, kX - half, kY + v * kR, kX + half, kY + v * kR, 0.6f, kCyan * (v == 0 ? 0.8f : 0.45f));
    }
    auto orbit = [&](float a) { return Pt{kX + std::cos(a) * kR * 1.5f, kY + std::sin(a) * kR * 0.46f - std::cos(a) * 22}; };
    auto hidden = [&](float a) { return std::sin(a) < 0 && std::hypot(orbit(a).x - kX, orbit(a).y - kY) < kR; };
    std::vector<Segment> path;
    for (int k = 0; k < 48; k++) {
        float a = kTurn * float(k) / 48;
        if (!hidden(a)) path.push_back({orbit(a), orbit(a + kTurn / 48)});
    }
    Lines(s, path, 0.8f, kCyan * 0.9f);
    // the places it aims at, one after another
    constexpr Pt kTargets[] = {{0.55f, -0.50f}, {-0.35f, -0.28f}, {0.2f, 0.2f}, {-0.55f, 0.38f}, {0.5f, 0.55f}};
    constexpr float kEach = 2.2f;
    int now = int(std::fmod(m.time / kEach, double(std::size(kTargets))));
    float around = t * 0.55f;
    Pt platform = orbit(around);
    for (int i = 0; i < int(std::size(kTargets)); i++) {
        float x = kX + kTargets[i].x * kR, y = kY + kTargets[i].y * kR;
        Disc(s, x, y, i == now ? 3.6f : 2.4f, i == now ? kWhite : kCyan);
        if (i != now) continue;
        float close = Ease(Turns(m.time, kEach) * 4), away = 26 - 14 * close;
        std::vector<Segment> marks;
        for (float sx : {-1.0f, 1.0f}) {
            for (float sy : {-1.0f, 1.0f}) {
                Pt c{x + sx * away, y + sy * away};
                marks.push_back({c, {c.x - sx * 6, c.y}});
                marks.push_back({c, {c.x, c.y - sy * 6}});
            }
        }
        Lines(s, marks, 1.3f, kWhite);
        if (close >= 1 && !hidden(around)) Line(s, platform.x, platform.y, x, y, 0.7f, kWhite * 0.6f);
    }
    if (!hidden(around)) {
        auto [x, y] = platform;
        Box(s, {x - 4, y - 5, x + 4, y + 5}, 1, kWhite);
        for (float side : {-11.5f, 11.5f}) Box(s, {x + side - 5.5f, y - 3, x + side + 5.5f, y + 3}, 1, kIce * 0.8f);
        Disc(s, x, y, 2, kWhite, 14);
    }
    // its missiles, one after another made ready
    for (int i = 0; i < 8; i++) {
        float x = 251 + 31 * float(i), full = Clamp(Turns(m.time, 17.6f) * 9 - float(i));
        Light c = full >= 1 ? kWhite * 0.95f : kCyan * 0.7f;
        Lines(s, {{{x, 278}, {x - 4, 286}}, {{x, 278}, {x + 4, 286}}, {{x - 4, 286}, {x - 4, 305}}, {{x + 4, 286}, {x + 4, 305}},
                  {{x - 4, 300}, {x - 8, 308}}, {{x + 4, 300}, {x + 8, 308}}, {{x - 8, 308}, {x + 8, 308}}}, 0.9f, c);
        Box(s, {x - 10, 314, x + 10, 319}, 1, kCyan * 0.25f);
        if (full > 0) Box(s, {x - 10, 314, x - 10 + 20 * full, 319}, 1, c);
    }
    // all of it going over, and the game's white block at its foot
    Line(s, 24, 338, 488, 338, 0.9f, kCyan * 0.8f);
    float sent = Turns(m.time, 14) * 38;
    for (int i = 0; i < 38; i++) {
        float x = 106 + 9.4f * float(i);
        Box(s, {x, 360, x + 6.5f, 378}, 1, float(i) < sent ? kIce : kCyan * 0.22f);
    }
    Writing(s, {106, 390, 440, 412}, 11, 500 + uint32_t(m.time / 2), 1, kCyan * 0.7f);
    if (std::fmod(m.time, 1.0) < 0.6) Box(s, {62, 358, 86, 380}, 1, kWhite);
    return Finish(s, m.time, 4);
}

Image Orbit(const Scene& m) {
    float t = Hour(m.time);
    Screen s(kW, kH);
    Station(s, 60, 150);
    // beside and under the chart, as the game has them
    Line(s, 416, 0, 416, 334, 1.0f, kSky * 0.7f);
    for (float y : {72.0f, 150.0f}) Line(s, 416, y, kWide, y, 0.9f, kSky * 0.6f);
    Line(s, 38, 334, kWide, 334, 1.0f, kSky * 0.7f);
    Line(s, 38, 0, 38, 350, 1.0f, kSky * 0.7f);
    Cover(s, {38, 328, 184, 350}, 2, kSky, 0.95f);
    for (int i = 0; i < 8; i++) Cover(s, {48 + 16 * float(i), 335, 59 + 16 * float(i), 343}, 1, {0.02f, 0.14f, 0.28f}, i <= int(Turns(m.time, 4) * 9) ? 0.9f : 0.3f);
    Type(s, "D0732:CODE", 76, 392, 34, 3.2f, kIce * 0.95f);
    Writing(s, {428, 14, 504, 66}, 11, 40 + uint32_t(m.time / 3), std::min(Turns(m.time, 3) * 2, 1.0f), kSky);
    for (int i = 0; i < 4; i++) {
        float high = 0.25f + 0.6f * std::fabs(std::sin(t * (0.7f + 0.23f * float(i)) + float(i) * 1.7f)), x = 432 + 18 * float(i);
        Box(s, {x, 140 - 56 * high, x + 11, 140}, 1, kSky * 0.8f);
    }
    Writing(s, {428, 164, 504, 322}, 12, 90 + uint32_t(m.time / 7), 1, kSky * 0.6f);

    // the chart: circles round a place at its left, what comes in over them, and a beam that sweeps it
    constexpr Area kChart{56, 14, 356, 306};
    constexpr float kX = 62, kY = 158, kRings[] = {54, 112, 172, 236, 256};
    Screen c(kW, kH);
    float beam = kPi * (Turns(m.time, 4) - 0.5f);  // from its top to its foot
    Fill(c, [&](float x, float y) {
        float r = std::hypot(x - kX, y - kY), behind = Wrap(beam - std::atan2(y - kY, x - kX)) / kTurn;
        Light l = Mix({0.10f, 0.50f, 0.84f}, {0.025f, 0.12f, 0.25f}, r / 330);
        Add(l, kSky, 0.34f * std::pow(1 - behind, 9.0f) * Clamp((262 - r) / 8));
        return l;
    });
    for (float r : kRings) Arc(c, kX, kY, r, 0, kTurn, r > 200 ? 1.5f : 1.1f, kIce * 0.75f);
    for (int i = -12; i <= 12; i++) {
        float a = float(i) * kTurn / 48, in = i % 4 ? 246.0f : 236.0f;
        Line(c, kX + std::cos(a) * in, kY + std::sin(a) * in, kX + std::cos(a) * 256, kY + std::sin(a) * 256, 0.7f, kIce * 0.7f);
    }
    Line(c, kX, kY, kX + std::cos(beam) * 256, kY + std::sin(beam) * 256, 0.9f, kIce * 0.8f);
    // the eight missiles in a group, each with its numbers, and the station that sends them
    float sent = Turns(m.time, 24), gx = 222 - 14 * sent, gy = 112 + 8 * sent;
    Pt station{kX + 78, kY - 22};
    std::vector<Segment> way;
    for (int k = 0; k < 12; k++) {
        float a = float(k) / 12, b = a + 0.5f / 12, off = 0.04f * Turns(m.time, 1);
        auto at = [&](float u) { return Pt{station.x + (gx - 16 - station.x) * (u + off), station.y + (gy + 6 - station.y) * (u + off)}; };
        way.push_back({at(a), at(b)});
    }
    Lines(c, way, 0.9f, kWhite * 0.8f);
    Disc(c, kX, kY, 4, kWhite, 8);
    Line(c, kX, kY, station.x, station.y, 0.8f, kIce * 0.6f);
    Box(c, {station.x - 4, station.y - 5, station.x + 4, station.y + 5}, 1, kWhite);
    for (float side : {-11.0f, 11.0f}) Box(c, {station.x + side - 5, station.y - 3, station.x + side + 5, station.y + 3}, 1, kIce * 0.85f);
    constexpr Pt kGroup[] = {{-8, -5}, {-8, 11}, {10, -13}, {10, 10}, {26, -10}, {27, 7}, {42, -3}, {43, 13}};
    for (int i = 0; i < int(std::size(kGroup)); i++) {
        float x = gx + kGroup[i].x, y = gy + kGroup[i].y, hit = Wrap(beam - std::atan2(y - kY, x - kX)) / kTurn;
        Disc(c, x, y, 3.2f, kWhite * (0.65f + 0.35f * (1 - hit)), 6);
        bool up = i % 2 == 0;
        Writing(c, {x - 3, up ? y - 13 - 6 * float(i / 2 % 2) : y + 8, x + 20, up ? y - 4 : y + 16}, 8, 800 + uint32_t(i), 1, kIce * 0.7f);
    }
    float close = 1 + 0.06f * std::sin(t * 4);
    std::vector<Segment> marks;
    for (float sx : {-1.0f, 1.0f}) {
        for (float sy : {-1.0f, 1.0f}) {
            Pt p{gx + 18 + sx * 46 * close, gy + sy * 36 * close};
            marks.push_back({p, {p.x - sx * 10, p.y}});
            marks.push_back({p, {p.x, p.y - sy * 10}});
        }
    }
    Lines(c, marks, 1.4f, kWhite * 0.9f);
    for (int y = int(kChart.y0); y < int(kChart.y1); y++) {
        for (int x = int(kChart.x0); x < int(kChart.x1); x++) s.px[size_t(y) * kW + x] = c.px[size_t(y) * kW + x];
    }
    Frame(s, kChart, 2, 1.3f, kIce * 0.8f);
    Writing(s, {70, 314, 330, 322}, 9, 12, 1, kIce * 0.7f);
    return Finish(s, m.time, 5);
}

Image Target(const Scene& m) {
    constexpr float kEach = 4;  // seconds for each of the three targets
    constexpr Pt kPlaces[] = {{0.275f, 0.28f}, {0.497f, 0.20f}, {0.835f, 0.31f}};  // of the world's width and height
    int now = int(std::fmod(m.time / kEach, 3.0));
    float in = Turns(m.time, kEach) * kEach, t = Hour(m.time);
    Screen s(kW, kH);
    Station(s, 470, 60);
    Line(s, 16, 0, 16, kTall, 1.0f, kSky * 0.7f);
    for (float y : {40.0f, 108.0f, 214.0f}) Line(s, 0, y, kWide, y, 1.0f, kSky * 0.7f);
    Line(s, 279, 108, 279, 214, 1.0f, kSky * 0.7f);
    Cover(s, {16, 0, 104, 22}, 2, kSky, 0.9f);
    Printed(s, "SAFE", 30, 11, 8, 0.8f, {0.02f, 0.14f, 0.28f});
    for (int i = 0; i < 24; i++) Box(s, {124 + 15 * float(i), 12, 134 + 15 * float(i), 24}, 1, kSky * (float(i) < 24 * Turns(m.time, 6) ? 0.75f : 0.15f));
    Cover(s, {34, 60, 414, 95}, 5, Light{0.42f, 0.86f, 1.0f} * (0.88f + 0.12f * std::sin(t * 5)), 0.95f);
    Printed(s, "CONFIRM TARGET", 46, 77.5f, 18, 1.6f, {0.02f, 0.12f, 0.24f});
    // a clock that runs out for each target, and their names
    Disc(s, 66, 146, 30, kSky * 0.25f, 0);
    float left = 1 - in / kEach;
    s.Add({34, 114, 98, 178}, kSky * 0.85f, [&](float x, float y) {
        return Edge(std::hypot(x - 66, y - 146) - 30) * (Wrap(std::atan2(y - 146, x - 66) + kPi / 2) / kTurn < left ? 1.0f : 0.0f);
    });
    Arc(s, 66, 146, 30, 0, kTurn, 1.0f, kIce * 0.8f);
    Writing(s, {40, 186, 96, 208}, 10, 31, 1, kIce * 0.8f);
    for (int i = 0; i < 3; i++) {
        float y = 130 + 31 * float(i);
        if (i == now) Cover(s, {116, y - 13, 270, y + 13}, 3, kSky, 0.30f);
        char name[] = "X: TRAG A";
        name[0] = char('X' + i), name[8] = char('A' + i);
        Type(s, name, 122, y, 15, i == now ? 1.8f : 1.3f, i == now ? kWhite : kIce * 0.7f);
    }
    // the missile's plan
    Writing(s, {296, 118, 496, 208}, 9, 300 + uint32_t(m.time * 3), 1, kSky * 0.65f);

    // the world on two circles, the land in dots
    constexpr float kR = 100, kLeft = 138, kRight = 290, kY = 324, kWest = kLeft - kR + 4, kEast = kRight + kR - 4;
    auto away = [&](float x, float y) { return std::min(std::hypot(x - kLeft, y - kY), std::hypot(x - kRight, y - kY)) - kR; };
    s.Add({kWest - 12, kY - kR - 8, kEast + 12, kY + kR + 8}, {0.02f, 0.14f, 0.26f}, [&](float x, float y) { return Edge(away(x, y)); });
    s.Add({kWest - 12, kY - kR - 8, kEast + 12, kY + kR + 8}, kIce * 0.8f, [&](float x, float y) { return Edge(std::fabs(away(x, y)) - 1.1f); });
    auto half = [&](float y) { return std::sqrt(std::max(kR * kR - (y - kY) * (y - kY), 0.0f)); };
    auto across = [&](float u, float y) { return kLeft - half(y) + (kRight - kLeft + 2 * half(y)) * u; };
    std::vector<Segment> net;
    for (int i = 1; i < 6; i++) {
        float y = kY - kR + 2 * kR * float(i) / 6;
        net.push_back({{across(0, y), y}, {across(1, y), y}});
    }
    for (int i = 1; i < 12; i++) {
        for (int k = 1; k < 11; k++) {
            float y0 = kY - kR + 2 * kR * float(k) / 12, y1 = y0 + 2 * kR / 12, u = float(i) / 12;
            if (away(across(u, y0), y0) < 0 && away(across(u, y1), y1) < 0) net.push_back({{across(u, y0), y0}, {across(u, y1), y1}});
        }
    }
    Lines(s, net, 0.4f, kSky * 0.28f);
    for (int row = 0; row < kLandTall; row++) {
        for (int column = 0; column < kLandWide; column++) {
            if (kLand[row][column] != '#') continue;
            float y = kY - kR * 0.86f + 1.72f * kR * (float(row) + 0.5f) / kLandTall, x = across((float(column) + 0.5f) / kLandWide, y);
            if (away(x, y) < -3) Disc(s, x, y, 1.9f, kIce * 0.8f, 0);
        }
    }
    for (int i = 0; i < 3; i++) {
        float y = kY - kR + 2 * kR * kPlaces[i].y, x = across(kPlaces[i].x, y);
        Disc(s, x, y, 3, kWhite * (i == now ? 1.0f : 0.5f), 6);
        if (i != now) continue;
        float shut = 1 - Ease(in * 2), r = 13 + 40 * shut;
        Line(s, x, kY - kR, x, y - r, 0.6f, kWhite * 0.5f);
        Line(s, x, y + r, x, kY + kR, 0.6f, kWhite * 0.5f);
        Line(s, 38, y, x - r, y, 0.6f, kWhite * 0.5f);
        Line(s, x + r, y, 400, y, 0.6f, kWhite * 0.5f);
        for (int k = 0; k < 4; k++) Arc(s, x, y, r, t + float(k) * kTurn / 4, 0.9f, 1.4f, kWhite);
        float ping = Turns(m.time, 1);
        if (shut <= 0) Arc(s, x, y, 4 + 20 * ping, 0, kTurn, 0.8f, kWhite * (0.7f * (1 - ping)));
    }
    Clock(s, m, 420, 288, 15, 1.2f, kIce);
    Line(s, 410, 308, 410, 342, 1.0f, kSky * 0.8f);
    Line(s, 410, 324, kWide, 324, 1.0f, kSky * 0.8f);
    char letter[] = {char('A' + now), 0};
    Text(s, letter, 458, 376, 54, 6, Light{0.42f, 0.93f, 1.0f} * (0.8f + 0.2f * std::sin(t * 3)));
    return Finish(s, m.time, 6);
}

// ---- the bases' computers in the matches, Industrial Espionage's

namespace {

struct Side {
    Light deep, dark;  // the screen's ground, from its middle out
    Light lit;         // its bars and rings
    Light pale;        // its writing
    bool phoenix;
};
constexpr Side kPhoenixSide{{0.36f, 0.025f, 0.20f}, {0.055f, 0.004f, 0.045f}, {1.0f, 0.30f, 0.66f}, {1.0f, 0.78f, 0.90f}, true};
constexpr Side kMi6Side{{0.03f, 0.20f, 0.50f}, {0.004f, 0.030f, 0.10f}, {0.30f, 0.68f, 1.0f}, kIce, false};

// the data drive as the blueprint's pickup and its icon have it: a gold case, its top right corner cut off, a pale
// block on its lower half and pins along its foot; size is its side
void Drive(Screen& s, float cx, float cy, float size, float shine) {
    float k = size / 16, x0 = cx - 7.7f * k, y0 = cy - 7.7f * k, x1 = cx + 7.7f * k, y1 = cy + 7.7f * k, cut = 3.4f * k;
    const Pt kCase[] = {{x0, y0}, {x1 - cut, y0}, {x1, y0 + cut}, {x1, y1}, {x0, y1}};
    Area around{x0 - 2, y0 - 2, x1 + 2, y1 + 2};
    s.Add(around, kDeep, [&](float x, float y) { return Edge(ToPolygon(x, y, kCase, std::size(kCase)) + 1.2f); });
    s.Add(around, kGold, [&](float x, float y) {
        float d = ToPolygon(x, y, kCase, std::size(kCase));
        return Edge(d + 1.2f) * Clamp(0.55f + 0.45f * (1 - (y - y0) / (y1 - y0)));
    });
    s.Add(around, kPale, [&](float x, float y) { return Edge(std::fabs(ToPolygon(x, y, kCase, std::size(kCase))) - 0.9f) * 0.8f; });
    Area block{cx - 5 * k, cy + 0.6f * k, cx + 5 * k, y1 - 0.9f * k};
    Cover(s, block, 1.2f * k, kPale * 0.95f);
    for (int i = 0; i < 3; i++) Box(s, {block.x0 + 1.5f * k, block.y0 + (1.4f + 1.9f * float(i)) * k, block.x1 - 1.5f * k, block.y0 + (2.0f + 1.9f * float(i)) * k}, 0.4f * k, kDeep * 0.6f);
    for (int i = 0; i < 9; i++) {
        float x = cx - 4.4f * k + float(i) * 1.1f * k;
        Box(s, {x, y1, x + 0.55f * k, y1 + 1.1f * k}, 0.2f * k, kDeep * 1.3f);
    }
    float sweep = x0 + (x1 - x0 + 40) * shine - 20;  // light passing over it
    s.Add(around, kWhite, [&](float x, float y) {
        float near = Clamp(1 - std::fabs(x + (y - y0) * 0.6f - sweep) / 9);
        return near > 0 ? 0.45f * near * near * Edge(ToPolygon(x, y, kCase, std::size(kCase)) + 1.2f) : 0;
    });
}

Image Base(const Scene& m, const Side& side, bool taken) {
    float t = Hour(m.time);
    Light hot = taken ? Mix(side.lit, {1.0f, 0.12f, 0.10f}, 0.55f + 0.45f * std::sin(t * 9)) : side.lit;
    Screen s(kW, kH);
    Fill(s, [&](float x, float y) {
        Light c = Mix(side.deep, side.dark, std::hypot((x - 176) / kWide, (y - 236) / kTall) * 1.6f);
        if (int(x) % 32 == 0 || int(y) % 32 == 0) Add(c, side.lit, 0.035f);
        return c;
    });
    constexpr float kX = 176, kY = 238;  // the rings' middle, as the game's
    // the rings round the drive, parts of them turning each its own way
    for (float r : {72.0f, 104.0f, 136.0f, 160.0f}) Arc(s, kX, kY, r, 0, kTurn, 0.6f, side.lit * 0.30f);
    for (int i = 0; i < 4; i++) {
        float r = 72 + 32 * float(i) - (i == 3 ? 8 : 0), way = i % 2 ? -1.0f : 1.0f, speed = 0.35f + 0.18f * float(i);
        for (int k = 0; k < 3; k++) Arc(s, kX, kY, r, way * t * speed + float(k) * kTurn / 3, 0.55f + 0.2f * float(i % 2), 1.3f, hot * 0.85f);
    }
    for (int i = 0; i < 48; i++) {
        float a = float(i) * kTurn / 48, in = i % 4 ? 166.0f : 160.0f;
        Line(s, kX + std::cos(a) * in, kY + std::sin(a) * in, kX + std::cos(a) * 172, kY + std::sin(a) * 172, 0.5f, side.lit * 0.55f);
    }
    // the drive in its frame, which the title's line comes down to
    Area frame{kX - 58, kY - 58, kX + 58, kY + 58};
    Cover(s, frame, 4, side.dark, 0.85f);
    Frame(s, frame, 4, 1.3f, hot);
    std::vector<Segment> corners;
    for (float sx : {-1.0f, 1.0f}) {
        for (float sy : {-1.0f, 1.0f}) {
            Pt c{kX + sx * 68, kY + sy * 68};
            corners.push_back({c, {c.x - sx * 14, c.y}});
            corners.push_back({c, {c.x, c.y - sy * 14}});
        }
    }
    Lines(s, corners, 1.4f, side.pale * 0.9f);
    Lines(s, {{{64, 64}, {64, 120}}, {{64, 120}, {frame.x0, 120}}, {{frame.x0, 120}, {frame.x0, frame.y0}}}, 0.9f, side.lit * 0.8f);
    if (!taken) {
        Drive(s, kX, kY + 2 * std::sin(t * 2.2f), 84, Turns(m.time, 3.5f));
    } else {  // where it was, and a mark that it is gone
        bool on = std::fmod(m.time, 0.8) < 0.5;
        std::vector<Segment> dashes;
        for (int i = 0; i < 16; i++) {
            float a = float(i) / 16, b = a + 0.5f / 16;
            auto at = [&](float u) {  // round the square, from its top left corner
                const Pt c[] = {{kX - 40, kY - 40}, {kX + 40, kY - 40}, {kX + 40, kY + 40}, {kX - 40, kY + 40}, {kX - 40, kY - 40}};
                int e = int(u * 4);
                float f = u * 4 - float(e);
                return Pt{c[e].x + (c[e + 1].x - c[e].x) * f, c[e].y + (c[e + 1].y - c[e].y) * f};
            };
            dashes.push_back({at(a), at(std::min(b, 0.999f))});
        }
        Lines(s, dashes, 1.1f, side.pale * 0.7f);
        if (on) Text(s, "!", kX, kY, 46, 4, {1.0f, 0.30f, 0.25f});
    }
    // its title, as the game's: dark letters on a lit bar
    Cover(s, {26, 24, 294, 58}, 4, hot, 0.95f);
    Printed(s, taken ? "DATA BREACH" : "DATA DOWNLOAD", 36, 41, 13, 1.3f, side.dark);
    if (std::fmod(m.time, 1.1) < 0.7 || taken) Disc(s, 312, 41, 7, taken ? Light{1.0f, 0.2f, 0.15f} : side.pale, 8);
    Clock(s, m, 420, 41, 15, 1.1f, side.pale);
    // what it sends: lines too small to read, and the share sent
    Line(s, 338, 76, 490, 76, 0.8f, side.lit * 0.7f);
    uint32_t page = uint32_t(m.time / 5);
    Writing(s, {344, 90, 490, 184}, 12, (side.phoenix ? 70 : 170) + page, std::min(Turns(m.time, 5) * 1.8f, 1.0f), side.pale * 0.85f);
    Line(s, 338, 196, 490, 196, 0.8f, side.lit * 0.7f);
    float gone = float(std::fmod(m.time * 4, 100000.0));
    uint32_t first = uint32_t(gone);
    for (int r = 0; r < 8; r++) {
        uint32_t n = first + uint32_t(r);
        float y = 212 + (float(r) - (gone - float(first))) * 13, edge = Clamp(std::min(y - 204, 304 - y) / 10);
        if (edge <= 0) continue;
        char hex[24];
        std::snprintf(hex, sizeof(hex), "%04X %04X", uint32_t(Chance(n, 3) * 65535), uint32_t(Chance(n, 4) * 65535));
        Type(s, hex, 344, y, 9.5f, 0.7f, side.pale * (0.7f * edge));
    }
    float share = taken ? 1 - Clamp(Turns(m.time, 2.4f) * 1.2f) : Clamp(Turns(m.time, 7) * 1.15f);
    for (int i = 0; i < 16; i++) {
        float x = 344 + 9.2f * float(i);
        Box(s, {x, 322, x + 6.5f, 340}, 1, float(i) < share * 16 ? hot : side.lit * 0.2f);
    }
    char sent[8];
    std::snprintf(sent, sizeof(sent), "%3d%%", int(share * 100 + 0.5f));
    Type(s, sent, 430, 360, 15, 1.1f, side.pale);
    // whose base it is
    if (side.phoenix) {
        Bird(s, 60, 372, 64, side.pale * 0.9f, 0.25f, 10);
    } else {
        Text(s, "MI6", 62, 372, 26, 2.4f, side.pale * 0.9f);
    }
    Writing(s, {104, 352, 300, 392}, 11, side.phoenix ? 901 : 907, 1, side.lit * 0.6f);
    float jolt = taken && std::fmod(m.time, 2.3) < 0.18 ? 1.0f : 0.0f;
    return Finish(s, m.time, 5, {18 * jolt, 4 * jolt, 0.2f * jolt});
}

}  // namespace

Image PhoenixBase(const Scene& m) { return Base(m, kPhoenixSide, m.taken[0]); }
Image Mi6Base(const Scene& m) { return Base(m, kMi6Side, m.taken[1]); }

// ---- Sub Pen's computers as one atlas a base: every kind of screen on the submarine's consoles in a region of its
// own, upright, for the map's screen quads to be pointed at (kPenScreens). The berth and the sonar are the first
// drawings of them, whole and the right way round; the rest are new, in the same style and colours.

namespace {
namespace pen {

// the ground of each panel: its base's colours, darker out from its middle, and a faint grid
void Ground(Screen& s, const Side& side) {
    float cx = float(s.w) * 0.4f, cy = float(s.h) * 0.45f;
    Fill(s, [&](float x, float y) {
        Light c = Mix(side.deep, side.dark, std::hypot((x - cx) / float(s.w), (y - cy) / float(s.h)) * 1.5f);
        if (int(x) % 32 == 0 || int(y) % 32 == 0) Add(c, side.lit, 0.03f);
        return c;
    });
}

// a title on a lit bar, in Russian as the base is Soviet
void Title(Screen& s, const Side& side, const char* title, float x0, float y0, float x1, float tall, float letter) {
    Cover(s, {x0, y0, x1, y0 + tall}, 3, side.lit, 0.95f);
    Printed(s, Ru(title).c_str(), x0 + 8, y0 + tall / 2, letter, letter * 0.11f, side.dark);
}

// a submarine from its side, bow at the right: where its hull's top and foot are at x
struct Hull {
    float x0, x1, cy, half;
    float Half(float x) const {
        float u = (x - x0) / (x1 - x0);
        if (u < 0 || u > 1) return -1;
        if (u > 0.86f) return half * std::sqrt(Clamp(1 - std::pow((u - 0.86f) / 0.14f, 2.0f)));  // its round bow
        if (u < 0.24f) return half * (0.18f + 0.82f * Ease(u / 0.24f));                         // the stern narrows
        return half;
    }
    std::vector<Pt> Outline() const {
        std::vector<Pt> p;
        for (int i = 0; i <= 48; i++) {
            float x = x0 + (x1 - x0) * float(i) / 48;
            p.push_back({x, cy - std::max(Half(x), 0.0f)});
        }
        for (int i = 48; i >= 0; i--) {
            float x = x0 + (x1 - x0) * float(i) / 48;
            p.push_back({x, cy + std::max(Half(x), 0.0f)});
        }
        return p;
    }
};

// the boat drawn as its plans are: hull, frames, sail and periscope, planes and screw
void Boat(Screen& s, const Hull& hull, const Side& side, float t, float k) {
    Light lit = side.lit, pale = side.pale;
    std::vector<Pt> outline = hull.Outline();
    Area around{hull.x0 - 4, hull.cy - hull.half - 4, hull.x1 + 4, hull.cy + hull.half + 4};
    s.Add(around, side.dark, [&](float x, float y) { return 0.8f * Edge(ToPolygon(x, y, outline.data(), outline.size()) + 0.5f); });
    float len = hull.x1 - hull.x0;
    for (float u : {0.23f, 0.42f, 0.6f, 0.81f}) {
        float x = hull.x0 + len * u;
        Line(s, x, hull.cy - hull.Half(x) + 2, x, hull.cy + hull.Half(x) - 2, 0.5f * k, lit * 0.55f);
    }
    Line(s, hull.x0 + len * 0.12f, hull.cy + 3 * k, hull.x1 - len * 0.06f, hull.cy + 3 * k, 0.5f * k, lit * 0.5f);
    float sx = hull.x0 + len * 0.66f, sw = len * 0.1f;
    Area sail{sx, hull.cy - hull.half - 22 * k, sx + sw, hull.cy - hull.half + 1};
    Cover(s, sail, 2, side.dark, 0.85f);
    Frame(s, sail, 2, 0.8f * k, lit);
    float scope = (4 + 6 * Ease(0.5f + 0.5f * std::sin(t * 0.4f))) * k, px = sx + sw * 0.3f;
    Line(s, px, sail.y0, px, sail.y0 - scope, 0.8f * k, pale * 0.9f);
    Line(s, px - 3 * k, sail.y0 - scope, px + 4 * k, sail.y0 - scope, 0.8f * k, pale * 0.9f);
    float ax = hull.x0 + 16 * k, bx = hull.x0 + 6 * k, fin = 12 * k;
    Lines(s, {{{ax, hull.cy - 3 * k}, {bx, hull.cy - fin}}, {{bx, hull.cy - fin}, {hull.x0, hull.cy - fin}},
              {{ax, hull.cy + 3 * k}, {bx, hull.cy + fin}}, {{bx, hull.cy + fin}, {hull.x0, hull.cy + fin}}},
          0.7f * k, lit * 0.9f);
    float screw = std::cos(t * 1.6f);
    Line(s, hull.x0 - 10 * k, hull.cy, hull.x0, hull.cy, 0.8f * k, lit);
    Line(s, hull.x0 - 12 * k, hull.cy - 10 * k * screw, hull.x0 - 12 * k, hull.cy + 10 * k * screw, 1.3f * k, pale * 0.9f);
    s.Add(around, lit, [&](float x, float y) { return Edge(std::fabs(ToPolygon(x, y, outline.data(), outline.size())) - 0.8f * k); });
}

// a warship from its side, bow at the left, as the game's has it
const std::vector<Pt>& Warship() {
    static const std::vector<Pt> ship = {
        {0, -6}, {14, -6}, {15, -9}, {19, -9}, {19, -7}, {26, -7}, {27, -11}, {33, -11}, {34, -16}, {41, -16}, {42, -21},
        {45, -21}, {45, -34}, {46.5f, -34}, {46.5f, -27}, {50, -27}, {50, -25}, {46.5f, -25}, {46.5f, -21}, {50, -21},
        {51, -16}, {58, -16}, {59, -12}, {64, -12}, {65, -17}, {69, -17}, {70, -12}, {78, -12}, {79, -9}, {84, -9},
        {85, -12}, {88, -12}, {88, -9}, {100, -9}, {99, -4}, {95, 0}, {8, 0}};
    return ship;
}

// covers what is under it with a colour: its left at x, its waterline at y, size its length
void Ship(Screen& s, float x, float y, float size, Light c, float part = 1) {
    std::vector<Pt> p;
    for (const Pt& q : Warship()) p.push_back({x + q.x * size / 100, y + q.y * size / 100});
    for (int py = std::max(0, int(y - size * 0.36f)); py < std::min(s.h, int(y + 3)); py++) {
        for (int px = std::max(0, int(x - 2)); px < std::min(s.w, int(x + size + 3)); px++) {
            float k = part * Edge(ToPolygon(float(px) + 0.5f, float(py) + 0.5f, p.data(), p.size()));
            Light& l = s.px[size_t(py) * s.w + px];
            l = Mix(l, c, k);
        }
    }
}

// a warning triangle with its mark
void Sign(Screen& s, float cx, float top, float size, bool on, const Side& side) {
    const Pt p[] = {{cx, top}, {cx + size * 0.55f, top + size}, {cx - size * 0.55f, top + size}};
    Light c = on ? side.pale : side.lit * 0.4f;
    s.Add({cx - size, top - 2, cx + size, top + size + 2}, c, [&](float x, float y) { return Edge(std::fabs(ToPolygon(x, y, p, 3)) - size / 36); });
    if (on) Text(s, "!", cx, top + size * 0.64f, size * 0.42f, size / 30, side.pale);
}

void Stripes(Screen& s, Area a, float t, float each, const Side& side) {
    s.Add(a, side.lit, [&](float x, float y) {
        float stripe = std::fmod(x + y - t * each * 2, each * 2);
        return (stripe < 0 ? stripe + each * 2 : stripe) < each ? 0.55f * Edge(BoxDistance(x, y, a, 2)) : 0.0f;
    });
    Frame(s, a, 2, 0.7f, side.lit * 0.8f);
}

// a torpedo tube's round gauge: loaded or how far
void TubeGauge(Screen& s, float cx, float cy, float r, float share, const Side& side) {
    Arc(s, cx, cy, r, 0, kTurn, r / 14, share >= 1 ? side.pale : side.lit * 0.6f);
    Arc(s, cx, cy, r * 0.64f, -kPi / 2, share * kTurn, r / 6, share >= 1 ? side.pale * 0.9f : side.lit * 0.8f);
}

float Loading(double time) { return Turns(time, 12) * 5; }  // tubes 1 to 4 load in turn, then all are fired

// ---- the big wall monitor, 640 by 496: the submarine in its berth, its ballast and its torpedo tubes

Screen Berth(const Scene& m, const Side& side) {
    float t = Hour(m.time);
    Screen s(640, 496);
    Ground(s, side);
    Title(s, side, "ПРИЧАЛ 07", 16, 14, 270, 32, 15);  // berth
    Clock(s, m, 520, 30, 17, 1.2f, side.pale);
    Light lit = side.lit, pale = side.pale;

    // the pen: its walls, its water rising and falling, and the boat
    float tide = 150 + 2 * std::sin(t * 0.6f);
    Lines(s, {{{16, 92}, {16, 250}}, {{624, 92}, {624, 250}}, {{16, 250}, {624, 250}}}, 0.8f, lit * 0.6f);
    for (int i = 0; i < 9; i++) Line(s, 16 + 76 * float(i), 250, 16 + 76 * float(i), 258, 0.6f, lit * 0.4f);
    s.Add({17, tide, 623, 249}, lit, [&](float, float y) { return 0.04f + 0.06f * Clamp((y - tide) / 90); });
    std::vector<Segment> waves;
    for (int i = 0; i < 101; i++) {
        float xa = 17 + float(i) * 6, xb = std::min(xa + 6, 623.0f);
        auto wy = [&](float x) { return tide + 1.8f * std::sin(x * 0.07f - t * 2.2f); };
        waves.push_back({{xa, wy(xa)}, {xb, wy(xb)}});
    }
    Lines(s, waves, 0.7f, lit * 0.6f);
    Boat(s, {150, 600, tide + 2, 24}, side, t, 1.3f);
    Writing(s, {26, 64, 140, 136}, 11, 300, 1, pale * 0.55f);
    // the mooring lines
    Lines(s, {{{16, 112}, {190, tide - 14}}, {{624, 112}, {560, tide - 18}}}, 0.6f, pale * 0.45f);

    // the ballast: three tanks filling and emptying in turn, and how deep the boat lies
    constexpr Area kBallast{24, 280, 306, 422};
    Frame(s, kBallast, 4, 0.9f, lit * 0.8f);
    Type(s, Ru("БАЛЛАСТ"), 36, 298, 13, 1.1f, pale);
    for (int i = 0; i < 3; i++) {
        float x0 = 160 - 46 * float(3 - i) + 18, x1 = x0 + 32, top = 316, foot = 410;
        float full = 0.5f + 0.42f * std::sin(t * 0.5f + float(i) * 2.1f), level = foot - (foot - top) * full;
        Frame(s, {x0, top, x1, foot}, 3, 0.8f, lit * 0.7f);
        Cover(s, {x0 + 3, level, x1 - 3, foot - 3}, 1, lit * 0.6f, 0.9f);
        Line(s, x0 + 3, level, x1 - 3, level, 0.7f, pale * 0.85f);
    }
    for (int i = 0; i < 12; i++) {
        float y = 402 - 7.6f * float(i), deep = (tide - 148) / 4;
        Box(s, {190, y, 292, y + 4}, 1, float(i) < 6 + deep * 3 ? lit * 0.85f : lit * 0.2f);
    }

    // the torpedo tubes, loading one after another
    constexpr Area kTubes{334, 280, 616, 422};
    Frame(s, kTubes, 4, 0.9f, lit * 0.8f);
    Type(s, Ru("ТОРПЕДЫ"), 346, 298, 13, 1.1f, pale);
    float loading = Loading(m.time);
    for (int i = 0; i < 4; i++) {
        float cx = 380 + 64 * float(i);
        TubeGauge(s, cx, 356, 22, Clamp(loading - float(i)), side);
        Put(s, char('1' + i), cx, 400, 12, 0.9f, lit * 0.8f);
    }

    // below: a warning that blinks, its stripes and its word, and the pen's water level
    bool on = std::fmod(m.time, 1.2) < 0.8;
    Sign(s, 40, 438, 36, on, side);
    Stripes(s, {72, 442, 120, 472}, t, 8, side);
    Type(s, Ru("ОПАСНОСТЬ"), 132, 457, 15, 1.2f, on ? pale : lit * 0.6f);  // danger
    for (int i = 0; i < 28; i++) {
        float x = 330 + 10.4f * float(i);
        Box(s, {x, 448, x + 6.5f, 466}, 1, float(i) < 14 + (tide - 148) * 3 ? lit * 0.8f : lit * 0.18f);
    }
    return s;
}

// ---- the small monitors, 512 by 410

// The sonar, as first drawn: the round chart with the beam, the contact's shape and numbers, its pitch and ping, and
// the waterfall
Screen Sonar(const Scene& m, const Side& side) {
    float t = Hour(m.time);
    Screen s(512, 410);
    Ground(s, side);
    Light lit = side.lit, pale = side.pale;
    Title(s, side, "ГИДРОЛОКАТОР", 16, 10, 248, 24, 11);  // sonar

    constexpr float kX = 372, kY = 192, kR = 120;
    float beam = Wrap(t * kTurn / 5);
    s.Add({kX - kR, kY - kR, kX + kR, kY + kR}, lit, [&](float x, float y) {
        float r = std::hypot(x - kX, y - kY);
        if (r > kR) return 0.0f;
        float behind = Wrap(beam - std::atan2(y - kY, x - kX)) / kTurn;
        return 0.05f + 0.06f * (1 - r / kR) + 0.30f * std::pow(1 - behind, 10.0f);
    });
    for (float r : {30.0f, 60.0f, 90.0f}) Arc(s, kX, kY, r, 0, kTurn, 0.6f, lit * 0.45f);
    Arc(s, kX, kY, kR, 0, kTurn, 1.2f, lit * 0.9f);
    Lines(s, {{{kX - kR, kY}, {kX + kR, kY}}, {{kX, kY - kR}, {kX, kY + kR}}}, 0.5f, lit * 0.35f);
    std::vector<Segment> ticks;
    for (int i = 0; i < 72; i++) {
        float a = float(i) * kTurn / 72, in = i % 6 ? kR - 5 : kR - 11;
        ticks.push_back({{kX + std::cos(a) * in, kY + std::sin(a) * in}, {kX + std::cos(a) * kR, kY + std::sin(a) * kR}});
    }
    Lines(s, ticks, 0.5f, lit * 0.7f);
    Line(s, kX, kY, kX + std::cos(beam) * kR, kY + std::sin(beam) * kR, 0.9f, pale * 0.9f);
    struct Contact {
        float r, a, drift;
    };
    constexpr Contact kHeard[] = {{88, -0.9f, 0.010f}, {50, 2.2f, -0.016f}, {105, 3.6f, 0.006f}, {72, 4.9f, -0.008f}, {32, 0.7f, 0.02f}};
    float fx = 0, fy = 0;
    for (int i = 0; i < int(std::size(kHeard)); i++) {
        float a = kHeard[i].a + kHeard[i].drift * t, r = kHeard[i].r + 4 * std::sin(t * 0.1f + float(i));
        float x = kX + std::cos(a) * r, y = kY + std::sin(a) * r, since = Wrap(beam - a) / kTurn;
        Disc(s, x, y, 3, pale * (0.25f + 0.75f * std::pow(1 - since, 2.0f)), 6);
        if (i == 0) fx = x, fy = y;
    }
    std::vector<Segment> marks;
    for (float sx : {-1.0f, 1.0f}) {
        for (float sy : {-1.0f, 1.0f}) {
            Pt p{fx + sx * 11, fy + sy * 11};
            marks.push_back({p, {p.x - sx * 6, p.y}});
            marks.push_back({p, {p.x, p.y - sy * 6}});
        }
    }
    Lines(s, marks, 0.8f, pale);
    Line(s, kX, kY, fx, fy, 0.5f, pale * 0.4f);
    Disc(s, kX, kY, 3, pale, 5);

    constexpr Area kKind{16, 50, 232, 148};
    Cover(s, kKind, 3, lit, 0.9f);
    Ship(s, 26, 128, 196, side.dark);
    Cover(s, {20, 129, 228, 144}, 2, side.dark, 0.35f);
    char line[24];
    int bearing = int(std::lround(Wrap(kHeard[0].a + kHeard[0].drift * t + kPi / 2) / kTurn * 360)) % 360;
    float range = (kHeard[0].r + 4 * std::sin(t * 0.1f)) / 25;
    std::snprintf(line, sizeof(line), "%s %03d", Ru("ПЕЛ").c_str(), bearing);  // bearing
    Type(s, line, 22, 172, 15, 1.1f, pale);
    std::snprintf(line, sizeof(line), "%s %.1f", Ru("ДИСТ").c_str(), range);  // range
    Type(s, line, 22, 198, 15, 1.1f, pale);
    std::snprintf(line, sizeof(line), "%s %02d", Ru("СКОР").c_str(), 12 + int(3 * std::sin(t * 0.07f)));  // speed
    Type(s, line, 22, 224, 15, 1.1f, pale);
    Writing(s, {22, 240, 228, 262}, 10, 520 + uint32_t(m.time / 6), 1, lit * 0.55f);

    Frame(s, {16, 276, 232, 402}, 3, 0.8f, lit * 0.7f);
    for (int i = 0; i < 16; i++) {
        float x = 28 + 12.4f * float(i), loud = i == 4 || i == 11 ? 1.0f : 0.55f;
        float high = 0.2f + 0.7f * std::fabs(std::sin(t * (1.1f + 0.31f * float(i)) + float(i) * 1.3f)) * loud;
        Box(s, {x, 344 - 56 * high, x + 8, 344}, 1, loud > 0.9f ? pale * 0.9f : lit * 0.8f);
    }
    float ping = Turns(m.time, 5);
    std::vector<Segment> wave;
    for (int i = 0; i < 100; i++) {
        float xa = 24 + 2 * float(i), xb = xa + 2;
        auto wy = [&](float x) {
            float u = (x - 24) / 200, k = 0;
            for (float at : {ping, ping - 0.38f}) {
                float d = (u - at) * 30;
                k += (at == ping ? 1.0f : 0.45f) * std::exp(-d * d);
            }
            return 374 - 18 * k * std::sin(x * 0.9f) - 1.2f * (Chance(uint32_t(x), uint32_t(m.time * 10)) - 0.5f);
        };
        wave.push_back({{xa, wy(xa)}, {xb, wy(xb)}});
    }
    Lines(s, wave, 0.7f, pale * 0.85f);

    constexpr Area kFall{252, 326, 496, 400};
    float run = float(std::fmod(m.time * 12, 100000.0));
    s.Add(kFall, lit, [&](float x, float y) {
        if (x < kFall.x0 || x > kFall.x1 || y < kFall.y0 || y > kFall.y1) return 0.0f;
        float row = std::floor(y - kFall.y0 - run), u = (x - kFall.x0) / (kFall.x1 - kFall.x0);
        float k = 0.10f * Chance(uint32_t(int(x) / 2), uint32_t(int(row) & 0xFFFFF));
        const float kTraces[][3] = {{0.22f, 0.05f, 0.8f}, {0.58f, 0.03f, 0.6f}, {0.80f, 0.04f, 0.45f}};
        for (auto& tr : kTraces) {
            float at = tr[0] + tr[1] * std::sin(row * 0.021f + tr[0] * 9), d = (u - at) * 160;
            k += tr[2] * std::exp(-d * d) * (0.75f + 0.25f * Chance(uint32_t(int(row) & 0xFFFFF), 7));
        }
        return k;
    });
    Frame(s, kFall, 1, 0.8f, lit * 0.85f);
    return s;
}

// The periscope: the sea through its round glass, a ship on the horizon, the cross with its marks, and the bearing
Screen Periscope(const Scene& m, const Side& side) {
    float t = Hour(m.time);
    Screen s(512, 410);
    Ground(s, side);
    Light lit = side.lit, pale = side.pale;
    Title(s, side, "ПЕРИСКОП", 16, 10, 196, 24, 11);  // periscope
    Type(s, "x6", 452, 22, 15, 1.2f, pale);
    constexpr float kX = 256, kY = 214, kR = 150;
    float sway = 3 * std::sin(t * 0.7f), horizon = kY + 10 + sway;
    float look = std::fmod(t * 6, 360.0f);  // where it looks, slowly round
    // the sky and the sea, and the waves that come at it
    s.Add({kX - kR, kY - kR, kX + kR, kY + kR}, lit, [&](float x, float y) {
        float r = std::hypot(x - kX, y - kY);
        if (r > kR) return 0.0f;
        float rim = Clamp((kR - r) / 3);
        if (y < horizon) return rim * (0.10f + 0.12f * Clamp((y - (kY - kR)) / kR));
        float wave = 0.5f + 0.5f * std::sin((x + look * 4) * 0.05f + y * 0.4f - t * 1.5f);
        return rim * (0.20f + 0.10f * wave * Clamp((y - horizon) / 40));
    });
    // the ship, drifting across the horizon
    float sx = kX - kR + std::fmod(t * 9, 2 * kR + 160) - 80;
    Ship(s, sx, horizon + 2, 120, side.dark, 0.9f);
    Line(s, kX - kR, horizon, kX + kR, horizon, 0.6f, pale * 0.5f);
    // the glass's rim and what is outside it
    s.Add({0, 40, 512, 410}, side.dark, [&](float x, float y) { return Clamp((std::hypot(x - kX, y - kY) - kR) / 2) * 0.85f; });
    Arc(s, kX, kY, kR, 0, kTurn, 1.6f, lit * 0.9f);
    Arc(s, kX, kY, kR + 8, 0, kTurn, 0.6f, lit * 0.4f);
    // the cross and its marks
    Lines(s, {{{kX - kR, kY}, {kX - 18, kY}}, {{kX + 18, kY}, {kX + kR, kY}}, {{kX, kY - kR}, {kX, kY - 18}}, {{kX, kY + 18}, {kX, kY + kR}}},
          0.7f, pale * 0.85f);
    std::vector<Segment> marks;
    for (int i = -6; i <= 6; i++) {
        if (!i) continue;
        float d = 20 * float(i), l = i % 2 ? 4.0f : 8.0f;
        marks.push_back({{kX + d, kY - l}, {kX + d, kY + l}});
        marks.push_back({{kX - l, kY + d}, {kX + l, kY + d}});
    }
    Lines(s, marks, 0.6f, pale * 0.7f);
    // the bearing along its foot, as a tape that runs
    constexpr Area kTape{56, 376, 456, 400};
    Frame(s, kTape, 2, 0.7f, lit * 0.8f);
    for (int d = -30; d <= 30; d++) {
        float deg = std::floor(look) + float(d), x = 256 + (deg - look) * 6.6f;
        if (x < kTape.x0 + 4 || x > kTape.x1 - 4) continue;
        int whole = (int(deg) % 360 + 360) % 360;
        Line(s, x, kTape.y0, x, kTape.y0 + (whole % 5 ? 4.0f : 8.0f), 0.6f, lit * 0.8f);
        if (whole % 10 == 0) {
            char n[8];
            std::snprintf(n, sizeof(n), "%03d", whole);
            Text(s, n, x, 392, 8, 0.7f, pale * 0.85f);
        }
    }
    const Pt kMark[] = {{256, 372}, {262, 364}, {250, 364}};
    s.Add({248, 362, 264, 374}, pale, [&](float x, float y) { return Edge(ToPolygon(x, y, kMark, 3)); });
    // the range by the side
    char line[16];
    std::snprintf(line, sizeof(line), "%s %.1f", Ru("ДИСТ").c_str(), 4.2f + 0.4f * std::sin(t * 0.05f));
    Type(s, line, 16, 72, 11, 0.9f, pale * 0.8f);
    return s;
}

// The torpedo room: four tubes, each with what is in it, a status, and the round gauges of the first drawing
Screen Torpedoes(const Scene& m, const Side& side) {
    float t = Hour(m.time);
    Screen s(512, 410);
    Ground(s, side);
    Light lit = side.lit, pale = side.pale;
    Title(s, side, "ТОРПЕДЫ", 16, 10, 186, 24, 11);  // torpedoes
    float loading = Loading(m.time), fired = Clamp((loading - 4) * 3);
    for (int i = 0; i < 4; i++) {
        float y = 66 + 58 * float(i), share = Clamp(loading - float(i));
        Area tube{60, y, 330, y + 38};
        Put(s, char('1' + i), 34, y + 19, 16, 1.2f, lit * 0.9f);
        Frame(s, tube, 18, 0.9f, lit * 0.8f);
        // its door, at the bow
        float door = fired > 0 ? 1.0f : 0.0f;
        Line(s, tube.x1 + 4, y + 4 + 15 * door, tube.x1 + 4, y + 34 - 15 * door, 1.4f, door > 0 ? pale : lit * 0.7f);
        // the torpedo slides in as it loads, and out when fired
        float at = 64 + (1 - Ease(share)) * -230 + fired * 300;
        Area body{at, y + 9, at + 230, y + 29};
        if (share > 0 && at < tube.x1) {
            Area seen{std::max(body.x0, tube.x0 + 3), body.y0, std::min(body.x1, tube.x1 - 3), body.y1};
            if (seen.x1 > seen.x0) Cover(s, seen, 9, share >= 1 ? lit * 0.75f : lit * 0.4f, 0.9f);
            if (body.x0 > tube.x0) Lines(s, {{{body.x0, y + 10}, {body.x0 - 8, y + 5}}, {{body.x0, y + 28}, {body.x0 - 8, y + 33}}}, 0.8f, lit * 0.8f);
        }
        const char* state = fired > 0 ? "ПУСК" : share >= 1 ? "ГОТОВ" : share > 0 ? "ЗАГР" : "ПУСТ";  // fired, ready, loading, empty
        bool ready = share >= 1 && fired <= 0;
        if (ready) Cover(s, {352, y + 6, 470, y + 32}, 3, lit, 0.9f);
        if (ready) {
            Printed(s, Ru(state).c_str(), 358, y + 19, 12, 1.3f, side.dark, 4);
        } else {
            Type(s, Ru(state), 360, y + 19, 14, 1.1f, pale * 0.85f);
        }
        Box(s, {352, y + 34, 352 + 118 * share, y + 37}, 1, pale * 0.7f);
    }
    for (int i = 0; i < 4; i++) TubeGauge(s, 96 + 106 * float(i), 340, 20, Clamp(loading - float(i)), side);
    for (int i = 0; i < 4; i++) Put(s, char('1' + i), 96 + 106 * float(i), 380, 11, 0.9f, lit * 0.8f);
    (void)t;
    return s;
}

// Ballast and depth: the depth tape, the boat with its tanks, the list's gauge
Screen Ballast(const Scene& m, const Side& side) {
    float t = Hour(m.time);
    Screen s(512, 410);
    Ground(s, side);
    Light lit = side.lit, pale = side.pale;
    Title(s, side, "БАЛЛАСТ", 16, 10, 186, 24, 11);  // ballast
    float depth = 120 + 14 * std::sin(t * 0.05f);
    // the depth: a tape that runs and the number
    constexpr Area kTape{24, 54, 96, 396};
    Frame(s, kTape, 3, 0.8f, lit * 0.8f);
    for (int d = -20; d <= 20; d++) {
        float metres = std::floor(depth / 2) * 2 + float(d) * 2, y = 225 + (metres - depth) * 8.5f;
        if (y < kTape.y0 + 4 || y > kTape.y1 - 4) continue;
        int whole = int(metres);
        Line(s, kTape.x1 - (whole % 10 ? 8.0f : 16.0f), y, kTape.x1, y, 0.6f, lit * 0.8f);
        if (whole % 10 == 0) {
            char n[8];
            std::snprintf(n, sizeof(n), "%d", whole);
            Text(s, n, 46, y, 10, 0.8f, pale * 0.8f);
        }
    }
    Line(s, kTape.x1, 225, 116, 225, 0.8f, pale * 0.8f);
    char line[16];
    std::snprintf(line, sizeof(line), "%3d", int(depth));
    Type(s, Ru("ГЛУБИНА"), 118, 62, 13, 1.1f, pale * 0.85f);  // depth
    Type(s, line, 116, 112, 44, 3.2f, pale);
    Type(s, "M", 236, 124, 18, 1.4f, pale * 0.8f);
    // the boat with its three tanks, filling and emptying
    Hull hull{280, 494, 92, 26};
    Boat(s, hull, side, t, 1.0f);
    for (int i = 0; i < 3; i++) {
        float x0 = 322 + 54 * float(i), x1 = x0 + 40, top = hull.cy - 14, foot = hull.cy + 18;
        float full = 0.5f + 0.42f * std::sin(t * 0.5f + float(i) * 2.1f), level = foot - (foot - top) * full;
        Frame(s, {x0, top, x1, foot}, 2, 0.6f, pale * 0.6f);
        Cover(s, {x0 + 2, level, x1 - 2, foot - 2}, 1, lit * 0.6f, 0.8f);
        Put(s, char('1' + i), (x0 + x1) / 2, foot + 14, 10, 0.8f, lit * 0.8f);
        // and their bars below
        Frame(s, {x0, 196, x1, 300}, 2, 0.7f, lit * 0.6f);
        for (int k = 0; k < 10; k++) {
            float y = 290 - 9.6f * float(k);
            Box(s, {x0 + 5, y, x1 - 5, y + 5}, 1, float(k) < full * 10 ? lit * 0.85f : lit * 0.18f);
        }
    }
    // the list: a half dial and its needle
    constexpr float kX = 380, kY = 392, kR = 66;
    Arc(s, kX, kY, kR, kPi, kPi, 1.0f, lit * 0.8f);
    for (int i = 0; i <= 12; i++) {
        float a = kPi + kPi * float(i) / 12;
        Line(s, kX + std::cos(a) * (kR - (i % 3 ? 5.0f : 10.0f)), kY + std::sin(a) * (kR - (i % 3 ? 5.0f : 10.0f)), kX + std::cos(a) * kR,
             kY + std::sin(a) * kR, 0.6f, lit * 0.8f);
    }
    float list = 1.5f * kPi + 0.25f * std::sin(t * 0.3f);
    Line(s, kX, kY, kX + std::cos(list) * (kR - 12), kY + std::sin(list) * (kR - 12), 1.1f, pale);
    Disc(s, kX, kY, 3, pale, 4);
    Type(s, Ru("КРЕН"), 112, 330, 12, 1.0f, pale * 0.85f);  // list
    std::snprintf(line, sizeof(line), "%+.1f", (list - 1.5f * kPi) * 57.3f);
    Type(s, line, 112, 356, 15, 1.2f, pale);
    return s;
}

// The reactor: its core with the rods, its power, the heat over time and the pumps
Screen Reactor(const Scene& m, const Side& side) {
    float t = Hour(m.time);
    Screen s(512, 410);
    Ground(s, side);
    Light lit = side.lit, pale = side.pale;
    Title(s, side, "РЕАКТОР", 16, 10, 186, 24, 11);  // reactor
    // the core from above: rods in a ring, each glowing as it works
    constexpr float kX = 132, kY = 170, kR = 104;
    Arc(s, kX, kY, kR, 0, kTurn, 1.4f, lit * 0.9f);
    Arc(s, kX, kY, kR + 7, 0, kTurn, 0.6f, lit * 0.4f);
    for (int gy = -4; gy <= 4; gy++) {
        for (int gx = -4; gx <= 4; gx++) {
            float x = kX + 21 * float(gx), y = kY + 21 * float(gy);
            if (std::hypot(x - kX, y - kY) > kR - 14) continue;
            float glow = 0.35f + 0.65f * (0.5f + 0.5f * std::sin(t * (0.6f + 0.07f * float(gx * 3 + gy)) + float(gx * 7 + gy * 3)));
            bool rod = (gx + gy) % 3 == 0;
            if (rod) {
                Frame(s, {x - 7, y - 7, x + 7, y + 7}, 2, 0.7f, pale * 0.8f);
            } else {
                Disc(s, x, y, 6, lit * glow, 4);
            }
        }
    }
    // its power
    float power = 0.82f + 0.06f * std::sin(t * 0.21f);
    char line[16];
    std::snprintf(line, sizeof(line), "%d%%", int(power * 100 + 0.5f));
    Type(s, line, 272, 78, 40, 2.8f, pale);
    Frame(s, {272, 110, 494, 130}, 2, 0.8f, lit * 0.8f);
    Cover(s, {275, 113, 275 + 216 * power, 127}, 1, lit * 0.8f, 0.9f);
    // the heat over the last minutes, running to the left
    constexpr Area kGraph{272, 160, 494, 270};
    Frame(s, kGraph, 2, 0.8f, lit * 0.7f);
    Type(s, Ru("ТЕМП"), 278, 174, 10, 0.8f, pale * 0.8f);
    for (int i = 1; i < 4; i++) Line(s, kGraph.x0, kGraph.y0 + 27.5f * float(i), kGraph.x1, kGraph.y0 + 27.5f * float(i), 0.4f, lit * 0.25f);
    std::vector<Segment> heat;
    auto hy = [&](float x) {
        float u = (x - kGraph.x0) * 0.05f + t * 0.8f;
        return 222 - 22 * std::sin(u * 0.3f) - 9 * std::sin(u * 1.1f) - 4 * (Chance(uint32_t(u), 3) - 0.5f);
    };
    for (float x = kGraph.x0 + 2; x < kGraph.x1 - 2; x += 3) heat.push_back({{x, hy(x)}, {x + 3, hy(x + 3)}});
    Lines(s, heat, 0.8f, pale * 0.9f);
    // the pumps, turning
    for (int i = 0; i < 3; i++) {
        float cx = 64 + 92 * float(i), cy = 336, a = t * (4 + float(i)) + float(i);
        Arc(s, cx, cy, 30, 0, kTurn, 1.0f, lit * 0.8f);
        for (int b = 0; b < 3; b++) {
            float ab = a + float(b) * kTurn / 3;
            Line(s, cx, cy, cx + std::cos(ab) * 24, cy + std::sin(ab) * 24, 1.6f, lit * 0.7f);
        }
        Disc(s, cx, cy, 4, pale, 4);
        Put(s, char('1' + i), cx, cy + 46, 10, 0.8f, lit * 0.8f);
    }
    Type(s, Ru("НАСОСЫ"), 300, 316, 12, 1.0f, pale * 0.85f);  // pumps
    Type(s, Ru("ДАВЛ"), 300, 348, 12, 1.0f, pale * 0.7f);       // pressure
    std::snprintf(line, sizeof(line), "%.1f", 15.6f + 0.3f * std::sin(t * 0.4f));
    Type(s, line, 380, 348, 14, 1.1f, pale);
    Writing(s, {300, 370, 494, 400}, 10, 640, 1, lit * 0.5f);
    return s;
}

// ---- the desks' flat screens, 512 by 331

// The chart: the coast and its depths, the route, the boat on it and the contact
Screen Chart(const Scene& m, const Side& side) {
    float t = Hour(m.time);
    Screen s(512, 331);
    Ground(s, side);
    Light lit = side.lit, pale = side.pale;
    Title(s, side, "КАРТА", 16, 10, 146, 24, 11);  // chart
    constexpr Area kSea{16, 44, 496, 318};
    auto land = [](float x, float y) {
        return std::sin(x * 0.018f + 1.3f) * 0.6f + std::sin(y * 0.024f - 0.4f) * 0.5f + std::sin((x + y) * 0.011f) * 0.6f +
               0.25f * std::sin(x * 0.05f) * std::sin(y * 0.06f) - (x - 260) * 0.004f;
    };
    s.Add(kSea, lit, [&](float x, float y) {
        if (x < kSea.x0 || x > kSea.x1 || y < kSea.y0 || y > kSea.y1) return 0.0f;
        float v = land(x, y), k = 0;
        if (v > 0.9f) k += 0.22f;
        for (float c : {0.9f, 0.55f, 0.2f}) k += (c == 0.9f ? 0.8f : 0.3f) * Clamp(1 - std::fabs(v - c) / 0.02f);
        return k;
    });
    for (int i = 1; i < 6; i++) Line(s, kSea.x0 + 80 * float(i), kSea.y0, kSea.x0 + 80 * float(i), kSea.y1, 0.4f, lit * 0.2f);
    for (int i = 1; i < 4; i++) Line(s, kSea.x0, kSea.y0 + 68 * float(i), kSea.x1, kSea.y0 + 68 * float(i), 0.4f, lit * 0.2f);
    Frame(s, kSea, 2, 0.8f, lit * 0.8f);
    // the route out of the pen, its points, and where the boat is on it
    const Pt kRoute[] = {{60, 270}, {130, 240}, {210, 250}, {280, 200}, {360, 170}, {430, 110}};
    for (size_t i = 0; i + 1 < std::size(kRoute); i++) {
        Pt a = kRoute[i], b = kRoute[i + 1];
        float len = std::hypot(b.x - a.x, b.y - a.y);
        for (float d = 0; d < len; d += 9) {
            float u0 = d / len, u1 = std::min(1.0f, (d + 5) / len);
            Line(s, a.x + (b.x - a.x) * u0, a.y + (b.y - a.y) * u0, a.x + (b.x - a.x) * u1, a.y + (b.y - a.y) * u1, 0.7f, pale * 0.7f);
        }
        Arc(s, b.x, b.y, 5, 0, kTurn, 0.7f, lit * 0.9f);
    }
    float along = Turns(m.time, 40) * float(std::size(kRoute) - 1);
    size_t leg = size_t(along);
    float u = along - float(leg);
    Pt a = kRoute[leg], b = kRoute[leg + 1];
    float bx = a.x + (b.x - a.x) * u, by = a.y + (b.y - a.y) * u, head = std::atan2(b.y - a.y, b.x - a.x);
    const Pt kBoat[] = {{bx + std::cos(head) * 10, by + std::sin(head) * 10}, {bx + std::cos(head + 2.5f) * 7, by + std::sin(head + 2.5f) * 7},
                        {bx + std::cos(head - 2.5f) * 7, by + std::sin(head - 2.5f) * 7}};
    bool on = std::fmod(m.time, 1.0) < 0.7;
    s.Add({bx - 12, by - 12, bx + 12, by + 12}, on ? pale : lit, [&](float x, float y) { return Edge(ToPolygon(x, y, kBoat, 3)); });
    // the contact, and the pen it left
    float cx = 400 + 10 * std::sin(t * 0.03f), cy = 250 + 6 * std::cos(t * 0.04f);
    Lines(s, {{{cx - 6, cy - 6}, {cx + 6, cy + 6}}, {{cx - 6, cy + 6}, {cx + 6, cy - 6}}}, 0.9f, pale);
    Arc(s, cx, cy, 13 + 4 * Turns(m.time, 2), 0, kTurn, 0.6f, pale * (1 - Turns(m.time, 2)));
    Frame(s, {38, 260, 70, 286}, 2, 0.8f, pale * 0.8f);
    char line[24];
    std::snprintf(line, sizeof(line), "%s %03d", Ru("КУРС").c_str(), int(Wrap(head + kPi / 2) / kTurn * 360));
    Type(s, line, 340, 296, 13, 1.0f, pale);
    return s;
}

// The contact: its shape and numbers, what it sounds like
Screen Contact(const Scene& m, const Side& side) {
    float t = Hour(m.time);
    Screen s(512, 331);
    Ground(s, side);
    Light lit = side.lit, pale = side.pale;
    Title(s, side, "КОНТАКТ", 16, 10, 186, 24, 11);  // contact
    Cover(s, {16, 46, 270, 160}, 3, lit, 0.9f);
    Ship(s, 28, 140, 230, side.dark);
    Cover(s, {20, 141, 266, 156}, 2, side.dark, 0.35f);
    char line[24];
    std::snprintf(line, sizeof(line), "%s %03d", Ru("ПЕЛ").c_str(), int(45 + 8 * std::sin(t * 0.02f) + 360) % 360);
    Type(s, line, 290, 66, 18, 1.3f, pale);
    std::snprintf(line, sizeof(line), "%s %.1f", Ru("ДИСТ").c_str(), 3.7f + 0.3f * std::sin(t * 0.04f));
    Type(s, line, 290, 98, 18, 1.3f, pale);
    std::snprintf(line, sizeof(line), "%s %02d", Ru("СКОР").c_str(), 12 + int(3 * std::sin(t * 0.07f)));
    Type(s, line, 290, 130, 18, 1.3f, pale);
    Writing(s, {290, 148, 496, 172}, 10, 700, 1, lit * 0.55f);
    Frame(s, {16, 186, 496, 318}, 3, 0.8f, lit * 0.7f);
    for (int i = 0; i < 30; i++) {
        float x = 28 + 15.6f * float(i), loud = i == 7 || i == 19 ? 1.0f : 0.55f;
        float high = 0.2f + 0.7f * std::fabs(std::sin(t * (1.1f + 0.31f * float(i)) + float(i) * 1.3f)) * loud;
        Box(s, {x, 262 - 64 * high, x + 10, 262}, 1, loud > 0.9f ? pale * 0.9f : lit * 0.8f);
    }
    float ping = Turns(m.time, 5);
    std::vector<Segment> wave;
    for (int i = 0; i < 230; i++) {
        float xa = 26 + 2 * float(i), xb = xa + 2;
        auto wy = [&](float x) {
            float u = (x - 26) / 460, d = (u - ping) * 30;
            return 292 - 16 * std::exp(-d * d) * std::sin(x * 0.9f) - 1.2f * (Chance(uint32_t(x), uint32_t(m.time * 10)) - 0.5f);
        };
        wave.push_back({{xa, wy(xa)}, {xb, wy(xb)}});
    }
    Lines(s, wave, 0.7f, pale * 0.85f);
    return s;
}

// ---- the little panels, 240 by 198: few things, large

Screen Small(const Side& side) {
    Screen s(240, 198);
    Ground(s, side);
    Frame(s, {6, 6, 234, 192}, 6, 1.2f, side.lit * 0.6f);
    return s;
}

Screen Depth(const Scene& m, const Side& side) {
    Screen s = Small(side);
    Type(s, Ru("ГЛУБИНА"), 22, 34, 18, 1.6f, side.pale * 0.8f);
    char line[8];
    std::snprintf(line, sizeof(line), "%3d", int(120 + 14 * std::sin(Hour(m.time) * 0.05f)));
    Type(s, line, 24, 110, 62, 4.6f, side.pale);
    for (int i = 0; i < 12; i++) Box(s, {22 + 17 * float(i), 160, 34 + 17 * float(i), 172}, 2, i < 7 ? side.lit * 0.85f : side.lit * 0.2f);
    return s;
}

Screen Levels(const Scene& m, const Side& side) {
    Screen s = Small(side);
    float t = Hour(m.time);
    for (int i = 0; i < 8; i++) {
        float x = 24 + 25 * float(i), high = 0.2f + 0.75f * std::fabs(std::sin(t * (0.9f + 0.27f * float(i)) + float(i)));
        for (int k = 0; k < 9; k++) {
            float y = 164 - 15 * float(k);
            Box(s, {x, y, x + 18, y + 10}, 2, float(k) < high * 9 ? (k > 6 ? side.pale : side.lit * 0.85f) : side.lit * 0.15f);
        }
    }
    Line(s, 18, 178, 222, 178, 1.0f, side.lit * 0.7f);
    return s;
}

Screen Warning(const Scene& m, const Side& side) {
    Screen s = Small(side);
    bool on = std::fmod(m.time, 1.2) < 0.8;
    Sign(s, 120, 22, 86, on, side);
    Stripes(s, {20, 124, 220, 146}, Hour(m.time), 12, side);
    Type(s, Ru("ОПАСНОСТЬ"), 28, 170, 22, 1.8f, on ? side.pale : side.lit * 0.6f);
    return s;
}

Screen Wave(const Scene& m, const Side& side) {
    Screen s = Small(side);
    float t = Hour(m.time);
    Type(s, Ru("РАДИО"), 22, 32, 18, 1.6f, side.pale * 0.8f);  // radio
    for (int i = 1; i < 6; i++) Line(s, 40 * float(i), 52, 40 * float(i), 180, 0.5f, side.lit * 0.2f);
    Line(s, 14, 116, 226, 116, 0.5f, side.lit * 0.3f);
    std::vector<Segment> wave;
    auto wy = [&](float x) { return 116 - 44 * std::sin(x * 0.07f - t * 6) * (0.6f + 0.4f * std::sin(x * 0.013f + t)); };
    for (float x = 14; x < 226; x += 2) wave.push_back({{x, wy(x)}, {x + 2, wy(x + 2)}});
    Lines(s, wave, 1.6f, side.pale * 0.9f);
    return s;
}

Screen Course(const Scene& m, const Side& side) {
    Screen s = Small(side);
    float course = 225 + 6 * std::sin(Hour(m.time) * 0.04f);
    constexpr float kX = 120, kY = 150, kR = 118;
    Arc(s, kX, kY, kR - 26, kPi * 1.15f, kPi * 0.7f, 1.2f, side.lit * 0.8f);
    for (int d = -30; d <= 30; d += 5) {
        float deg = std::floor(course / 5) * 5 + float(d), a = 1.5f * kPi + (deg - course) * 0.03f;
        if (a < kPi * 1.15f || a > kPi * 1.85f) continue;
        int whole = (int(deg) % 360 + 360) % 360;
        float in = kR - (whole % 10 ? 34.0f : 42.0f);
        Line(s, kX + std::cos(a) * in, kY + std::sin(a) * in, kX + std::cos(a) * (kR - 26), kY + std::sin(a) * (kR - 26), 1.0f, side.lit * 0.9f);
        if (whole % 30 == 0) {
            char n[8];
            std::snprintf(n, sizeof(n), "%03d", whole);
            Text(s, n, kX + std::cos(a) * (kR - 58), kY + std::sin(a) * (kR - 58), 11, 1.0f, side.pale * 0.8f);
        }
    }
    const Pt kMark[] = {{kX, kY - kR + 30}, {kX + 8, kY - kR + 16}, {kX - 8, kY - kR + 16}};
    s.Add({kX - 10, kY - kR + 12, kX + 10, kY - kR + 32}, side.pale, [&](float x, float y) { return Edge(ToPolygon(x, y, kMark, 3)); });
    char line[16];
    std::snprintf(line, sizeof(line), "%s %03d", Ru("КУРС").c_str(), int(course));
    Type(s, line, 40, 170, 24, 2.0f, side.pale);
    return s;
}

Screen Tubes(const Scene& m, const Side& side) {
    Screen s = Small(side);
    float loading = Loading(m.time);
    Type(s, Ru("ТОРПЕДЫ"), 22, 32, 18, 1.6f, side.pale * 0.8f);
    for (int i = 0; i < 4; i++) {
        float cx = 72 + 96 * float(i % 2), cy = 82 + 66 * float(i / 2);
        TubeGauge(s, cx, cy, 26, Clamp(loading - float(i)), side);
        Put(s, char('1' + i), cx, cy, 16, 1.4f, side.pale * 0.85f);
    }
    return s;
}

// ---- the atlas

using Draw = Screen (*)(const Scene&, const Side&);
constexpr Draw kDraw[] = {Berth, Sonar, Periscope, Torpedoes, Ballast, Reactor, Chart, Contact, Depth, Levels, Warning, Wave, Course, Tubes};
static_assert(std::size(kDraw) == size_t(PenPanel::kCount));

// a finished panel made smaller into its region: each texel the mean of those it covers
void Into(Image& atlas, const Image& panel, const PenRegion& r) {
    for (int y = 0; y < r.h; y++) {
        float fy0 = float(y) * float(panel.height) / float(r.h), fy1 = float(y + 1) * float(panel.height) / float(r.h);
        for (int x = 0; x < r.w; x++) {
            float fx0 = float(x) * float(panel.width) / float(r.w), fx1 = float(x + 1) * float(panel.width) / float(r.w);
            float sum[3] = {}, weight = 0;
            for (int py = int(fy0); py < int(std::ceil(fy1)) && py < int(panel.height); py++) {
                float wy = std::min(fy1, float(py + 1)) - std::max(fy0, float(py));
                for (int px = int(fx0); px < int(std::ceil(fx1)) && px < int(panel.width); px++) {
                    float w = wy * (std::min(fx1, float(px + 1)) - std::max(fx0, float(px)));
                    uint32_t c = panel.px[size_t(py) * panel.width + px];
                    sum[0] += w * float(c >> 16 & 0xFF), sum[1] += w * float(c >> 8 & 0xFF), sum[2] += w * float(c & 0xFF);
                    weight += w;
                }
            }
            auto byte = [&](float v) { return uint32_t(std::lround(v / std::max(weight, 1e-6f))); };
            atlas.px[size_t(r.y + y) * atlas.width + r.x + x] = 0xFF000000 | byte(sum[0]) << 16 | byte(sum[1]) << 8 | byte(sum[2]);
        }
    }
}

Image Atlas(const Scene& m, const Side& side) {
    Image atlas{kPenAtlas, kPenAtlas, std::vector<uint32_t>(size_t(kPenAtlas) * kPenAtlas, 0xFF000000)};
    for (size_t i = 0; i < std::size(kDraw); i++) {
        Screen s = kDraw[i](m, side);
        Image panel = Finish(s, m.time + double(i) * 0.37, 5, {}, uint32_t(s.w), uint32_t(s.h));
        Into(atlas, panel, kPenRegions[i]);
    }
    return atlas;
}

}  // namespace pen
}  // namespace

Image PhoenixPenAtlas(const Scene& m) { return pen::Atlas(m, kPhoenixSide); }
Image Mi6PenAtlas(const Scene& m) { return pen::Atlas(m, kMi6Side); }

// in the game's own texels, 128 a side: its walls as it has them, from outside in
Image FloorPlan(const Scene& m) {
    constexpr float k = 4;
    constexpr Light kWall{0.62f, 0.90f, 0.88f}, kNote{0.20f, 0.86f, 0.82f};
    float t = Hour(m.time), sweep = Turns(m.time, 9) * 700 - 90;
    Screen s(512, 512);
    Fill(s, [&](float x, float y) {
        Light c = Mix({0.055f, 0.23f, 0.25f}, {0.025f, 0.12f, 0.15f}, std::hypot(x - 300, y - 200) / 460);
        float gx = std::fabs(std::fmod(x, 32.0f) - 16) - 16, gy = std::fabs(std::fmod(y, 32.0f) - 16) - 16;
        Add(c, {0.10f, 0.34f, 0.35f}, 0.30f * Edge(-std::max(gx, gy) - 0.6f));
        float near = Clamp(1 - std::fabs(y - sweep) / 60);
        Add(c, {0.06f, 0.26f, 0.27f}, y < sweep ? near * near * 0.8f : 0);
        return c;
    });
    auto path = [&](std::initializer_list<Pt> points, float half, Light c) {
        std::vector<Segment> lines;
        const Pt* last = nullptr;
        for (const Pt& p : points) {
            if (last) lines.push_back({{last->x * k, last->y * k}, {p.x * k, p.y * k}});
            last = &p;
        }
        Lines(s, lines, half, c);
    };
    auto block = [&](float x0, float y0, float x1, float y1, float light) {
        Area a{x0 * k, y0 * k, x1 * k, y1 * k};
        Box(s, a, 2, Light{0.42f, 0.62f, 0.62f} * light);
        Frame(s, a, 2, 0.8f, kWall * light);
    };
    auto note = [&](float x0, float y0, float x1, float y1, uint32_t seed) {
        Writing(s, {x0 * k, y0 * k, x1 * k, y1 * k}, 9, seed, 1, kNote * (0.75f + 0.15f * std::sin(t * 1.1f + float(seed))));
    };
    // the west wing
    path({{33, 25}, {33, 9}, {15.5f, 9}, {1.5f, 21}, {1.5f, 72}, {15.5f, 84.5f}, {33, 84.5f}, {33, 65}, {42.5f, 56.5f}, {52, 56.5f}}, 1.6f, kWall * 0.85f);
    path({{33, 27}, {42.5f, 36.5f}, {49, 36.5f}}, 1.6f, kWall * 0.85f);
    Arc(s, 16.8f * k, 47 * k, 8.4f * k, 0, kTurn, 1.4f, kWall * 0.8f);
    path({{8, 40}, {25.5f, 49.5f}, {30, 43.5f}}, 1.4f, kWall * 0.8f);
    path({{15.5f, 84.5f}, {15.5f, 67.5f}, {33, 67.5f}}, 1.6f, kWall * 0.8f);
    block(16, 68, 20, 84, 0.75f);
    block(20, 68, 30, 70.5f, 0.75f);
    // the rooms between
    path({{34.5f, 32}, {34.5f, 55.5f}, {52, 55.5f}}, 1.3f, kWall * 0.7f);
    path({{42.5f, 31}, {42.5f, 14}, {52.5f, 14}, {52.5f, 12.5f}, {102.5f, 12.5f}, {102.5f, 76.5f}, {52.5f, 76.5f}, {52.5f, 19.5f}, {46.5f, 19.5f}, {46.5f, 31}, {34.5f, 31}},
         1.6f, kWall);
    path({{49.5f, 21.5f}, {106.5f, 21.5f}, {106.5f, 15.5f}, {95, 15.5f}, {95, 3.5f}, {70, 3.5f}, {70, 21.5f}}, 1.2f, kWall * 0.7f);
    path({{49.5f, 21.5f}, {49.5f, 71.5f}, {113.5f, 71.5f}, {113.5f, 21.5f}, {111.5f, 21.5f}, {111.5f, 11.5f}, {63, 11.5f}}, 1.2f, kWall * 0.7f);
    // the tower's middle, its pillars and lifts
    for (float y : {32.3f, 46.3f, 60.3f}) {
        for (float x : {64.5f, 79.5f, 90.5f}) {
            if (y == 46.3f && x == 79.5f) continue;
            block(x - 3.2f, y - 3.2f, x + 3.2f, y + 3.2f, x == 64.5f && y != 46.3f ? 1.25f : 0.7f);
        }
    }
    block(69.5f, 20, 86, 23, 1.35f);
    block(102.5f, 38.5f, 105.5f, 54.5f, 0.8f);
    block(102.5f, 58, 107, 64.5f, 0.8f);
    block(61, 72, 67.5f, 76, 0.8f);
    block(72, 69, 88, 71.5f, 0.55f);
    // the east wing below, where the marker is
    path({{67, 77}, {67, 84}, {58.5f, 92.8f}, {40, 92.8f}, {40, 111}, {52, 124.4f}, {103.5f, 124.4f}, {115.5f, 111}, {115.5f, 92.8f}, {97, 92.8f}, {87.5f, 83}, {87.5f, 77}},
         1.9f, kWall * 1.1f);
    Arc(s, 78 * k, 109 * k, 7.7f * k, 0, kTurn, 1.7f, kWall * 1.1f);
    path({{75, 96.5f}, {80, 99}, {85.5f, 99}}, 1.7f, kWall);
    path({{80, 99}, {78, 106}, {73.5f, 115.5f}}, 1.7f, kWall);
    block(98, 97, 101.8f, 110.8f, 1.3f);
    block(101.8f, 106.2f, 115.5f, 110.8f, 1.3f);
    // what is written on it
    note(35, 48.5f, 48, 55, 11), note(53, 37, 61, 54, 23), note(72, 24, 86, 30, 31), note(64, 4, 95, 9, 37);
    note(71, 64, 85, 68, 41), note(73, 81, 83, 84.5f, 43), note(107, 58, 124, 65, 47), note(115, 33, 124, 42, 53);
    note(106, 96, 113, 103, 59), note(3, 25, 13, 33, 61), note(21, 72, 31, 82, 67), note(64, 114, 71, 118, 71), note(6, 90, 34, 122, 73);
    // the marker, with a ring that goes out from it
    float beat = Turns(m.time, 1.8f), mx = 62 * k, my = 101.8f * k;
    Cover(s, {mx - 19, my - 19, mx + 19, my + 19}, 6, {0.25f, 0.86f, 0.10f}, 0.95f);
    Disc(s, mx, my, 2, {0.12f, 0.40f, 0.05f}, 46);
    Arc(s, mx, my, 24 + 36 * beat, 0, kTurn, 1.4f, Light{0.35f, 0.95f, 0.20f} * (1 - beat));
    return Finish(s, m.time, 8);
}

Image GreenPanel(const Scene& m) {
    Screen s(128, 128);
    Fill(s, [&](float x, float y) {
        float fine = 0.02f + 0.012f * Chance(uint32_t(x), uint32_t(y));
        return Light{fine, fine, fine * 1.1f};
    });
    constexpr Area kGlass{8, 33, 122, 118};
    Cover(s, {kGlass.x0 - 3, kGlass.y0 - 3, kGlass.x1 + 3, kGlass.y1 + 3}, 4, {0.07f, 0.08f, 0.07f});
    for (float y = kGlass.y0; y < kGlass.y1; y++) {
        Cover(s, {kGlass.x0, y, kGlass.x1, y + 1}, 0, Mix({0.62f, 0.78f, 0.22f}, {0.52f, 0.68f, 0.20f}, (y - kGlass.y0) / (kGlass.y1 - kGlass.y0)));
    }
    constexpr Light kInkGreen{0.10f, 0.20f, 0.08f};
    Cover(s, {14, 39, 116, 52}, 1.5f, {0.06f, 0.24f, 0.52f});
    auto mark = [&](float x0, float y0, float x1, float y1) { Cover(s, {x0, y0, x1, y1}, 0.6f, kInkGreen, 0.85f); };
    uint32_t page = uint32_t(m.time / 6);
    for (int i = 0; i < 5; i++) Box(s, {18 + 12 * float(i), 43, 27 + 12 * float(i), 48}, 0.8f, Light{0.5f, 0.6f, 0.4f});
    for (int row = 0; row < 5; row++) {
        float y = 60 + 10.5f * float(row);
        for (float x = 16, end = 50 + 12 * Chance(uint32_t(row), 3); x < end;) {
            float wide = 5 + 9 * Chance(uint32_t(row) * 7 + page, uint32_t(x));
            mark(x, y, std::min(x + wide, end), y + 4);
            x += wide + 3;
        }
    }
    for (int i = 0; i < 6; i++) {  // a gauge of bars
        float tall = 8 + 34 * (0.5f + 0.5f * std::sin(Hour(m.time) * (0.6f + 0.13f * float(i)) + float(i) * 1.9f));
        mark(72 + 7.2f * float(i), 108 - tall, 77 + 7.2f * float(i), 108);
    }
    mark(70, 110, 116, 111.5f);
    bool lit = std::fmod(m.time, 2.0) < 1.6;
    Disc(s, 118, 8, 4.5f, Light{0.85f, 0.03f, 0.04f} * (lit ? 1.0f : 0.35f), lit ? 6.0f : 0.0f);
    return Finish(s, m.time, 9, {}, 128, 128);
}

Image Keys(const Scene&) {
    // in the places of the game's: three columns of four keys, a dark well at their right
    constexpr int kAcrossPx = 128, kDownPx = 256, kWellLeft = 98, kWellWide = 23;
    Screen s(kAcrossPx, kDownPx);
    Fill(s, [&](float x, float y) {
        float shade = 0.13f + 0.05f * std::sin(y * 0.02f + 1);
        float edge = std::min({x, y, float(kAcrossPx) - x, float(kDownPx) - y});
        if (edge < 5) return Mix({0.42f, 0.44f, 0.46f}, {0.10f, 0.10f, 0.11f}, edge / 5);
        return Light{shade, shade * 1.02f, shade * 1.06f};
    });
    for (int y = 15; y < 242; y++) {
        for (int x = 0; x < kWellWide; x++) {
            s.px[size_t(y) * kAcrossPx + kWellLeft + x] = kWhite * (0.015f + 0.05f * std::sin(float(x) / kWellWide * kPi));
        }
    }
    constexpr char kSigns[4][4] = {"789", "456", "123", "0C "};
    constexpr float kTop[4] = {15, 74, 133, 190};
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 3; c++) {
            Area a{11 + 29.8f * float(c), kTop[r], 35 + 29.8f * float(c), kTop[r] + 50};
            Cover(s, {a.x0 - 1.5f, a.y0 - 1.5f, a.x1 + 1.5f, a.y1 + 1.5f}, 4, {0.01f, 0.01f, 0.01f});
            for (float y = a.y0; y < a.y1; y++) {
                Cover(s, {a.x0, y, a.x1, y + 1}, 0, Mix({0.30f, 0.31f, 0.34f}, {0.10f, 0.105f, 0.12f}, (y - a.y0) / (a.y1 - a.y0)));
            }
            Line(s, a.x0 + 1.5f, a.y0 + 0.8f, a.x1 - 1.5f, a.y0 + 0.8f, 0.5f, kWhite * 0.30f);
            if (kSigns[r][c] == ' ') continue;
            float cx = (a.x0 + a.x1) / 2, cy = (a.y0 + a.y1) / 2;
            std::vector<Segment> lines = Strokes(kSigns[r][c], cx, cy, 22);
            for (Segment& l : lines) l.a.y = cy + (l.a.y - cy) * 1.35f, l.b.y = cy + (l.b.y - cy) * 1.35f;
            Lines(s, lines, 1.7f, {0.10f, 0.62f, 0.13f});
        }
    }
    Image out{kAcrossPx, kDownPx, {}};
    auto byte = [](float v) { return uint32_t(std::lround(255 * Clamp(v))); };
    for (const Light& p : s.px) out.px.push_back(0xFF000000 | byte(p.r) << 16 | byte(p.g) << 8 | byte(p.b));
    return out;
}

// ---- Double Cross: the radio and communications rooms in Mayhew's house, and the radio desk in the bunker under it.
// One picture serves every panel of a kind, stretched to each, so they are drawn as the game's are laid out.

namespace {

// the game's world map, 64 by 32, a bit a place (bit x of row y): its land, kept where it is and drawn sharp
constexpr uint64_t kWorld[32] = {
    0x0000000000000000ULL, 0x0000000001870000ULL, 0x0000000007FB4000ULL, 0x0000000003FC8000ULL, 0x0001C00003F00200ULL,
    0x0007F00003E30800ULL, 0x00FFFE0E01E643FCULL, 0x1FFFFFEF00643FFCULL, 0x0FFFFFFD80023FCCULL, 0x003FFFFC00067F00ULL,
    0x011FFFFFA00FFE00ULL, 0x003FFFFFC003BE00ULL, 0x001FFFB660037E00ULL, 0x0007FFB80001FE00ULL, 0x0023FFF0E000FC00ULL,
    0x0003FFFFF0001800ULL, 0x0003FC6FF8001000ULL, 0x0000CC6FF800C000ULL, 0x0000C01FF8078000ULL, 0x0000003FF01E0000ULL,
    0x0002401F803F0000ULL, 0x0020000F00FF0000ULL, 0x0000001F007E0000ULL, 0x0038002F007C0000ULL, 0x007E0027003C0000ULL,
    0x007E0006001C0000ULL, 0x00600000000E0000ULL, 0x0000000000060000ULL, 0x0400000000020000ULL, 0x0000000000020000ULL,
    0x0800000000000000ULL, 0x0000000000000000ULL};
constexpr int kMapW = 512, kMapH = 256;
constexpr float kMapCell = float(kMapW) / 64;  // texels for each of the map's bits

// how much land is at each texel, 0 to 1, smooth between the bits; made once
const std::vector<float>& LandField() {
    static const std::vector<float> field = [] {
        auto bit = [](int x, int y) { return x >= 0 && x < 64 && y >= 0 && y < 32 && (kWorld[y] >> x & 1) ? 1.0f : 0.0f; };
        auto soft = [&](int x, int y) {
            return 0.4f * bit(x, y) + 0.1f * (bit(x - 1, y) + bit(x + 1, y) + bit(x, y - 1) + bit(x, y + 1)) +
                   0.05f * (bit(x - 1, y - 1) + bit(x + 1, y - 1) + bit(x - 1, y + 1) + bit(x + 1, y + 1));
        };
        std::vector<float> f(size_t(kMapW) * kMapH);
        for (int y = 0; y < kMapH; y++) {
            for (int x = 0; x < kMapW; x++) {
                float u = (float(x) + 0.5f) / kMapCell - 0.5f, v = (float(y) + 0.5f) / kMapCell - 0.5f;
                int x0 = int(std::floor(u)), y0 = int(std::floor(v));
                float tx = u - float(x0), ty = v - float(y0);
                float top = soft(x0, y0) * (1 - tx) + soft(x0 + 1, y0) * tx, foot = soft(x0, y0 + 1) * (1 - tx) + soft(x0 + 1, y0 + 1) * tx;
                f[size_t(y) * kMapW + x] = top * (1 - ty) + foot * ty;
            }
        }
        return f;
    }();
    return field;
}

constexpr Light kSea{0.40f, 0.34f, 0.68f};       // the game's violet blue
constexpr Light kSeaDeep{0.17f, 0.12f, 0.38f};
constexpr Light kCoast{0.42f, 0.96f, 0.96f};     // and its cyan land
constexpr Light kMark{1.0f, 0.93f, 0.55f};

// the places it follows, on the map's 64 by 32: the house near Tokyo first
struct Place {
    float u, v;
    const char* where;  // as its readout shows it
};
constexpr Place kPlaces[] = {
    {56.6f, 10.4f, "35.68N 139.69E"},  // Tokyo
    {31.3f, 7.2f, "51.50N 000.12W"},   // London
    {32.6f, 8.5f, "48.85N 002.35E"},   // Paris
    {17.2f, 9.6f, "38.90N 077.03W"},   // Washington
    {48.4f, 17.2f, "06.20S 106.84E"},  // a ship off Java
    {5.2f, 14.6f, "21.30N 157.85W"},   // Hawaii
};

Pt OnMap(const Place& p) { return {p.u * kMapCell, p.v * kMapCell}; }

// corner marks round a place, closing in
void Brackets(Screen& s, float cx, float cy, float half, float arm, float thick, Light c) {
    std::vector<Segment> marks;
    for (float sx : {-1.0f, 1.0f}) {
        for (float sy : {-1.0f, 1.0f}) {
            Pt p{cx + sx * half, cy + sy * half * 0.8f};
            marks.push_back({p, {p.x - sx * arm, p.y}});
            marks.push_back({p, {p.x, p.y - sy * arm}});
        }
    }
    Lines(s, marks, thick, c);
}

}  // namespace

Image WorldMap(const Scene& m) {
    const std::vector<float>& land = LandField();
    Screen s(kMapW, kMapH);
    float sweep = Turns(m.time, 7) * (kMapW + 120) - 60;  // a scan that runs across it
    Fill(s, [&](float x, float y) {
        int i = int(y) * kMapW + int(x);
        float l = land[size_t(i)];
        Light c = Mix(kSea, kSeaDeep, std::hypot((x - 256) / 512, (y - 128) / 256) * 1.5f);
        if (int(y) / 2 % 2) c = c * 0.80f;  // the screen's lines, as the game's has them
        // land: a field of lit dots, a soft fill, a bright coast
        float in = Clamp((l - 0.34f) * 6), coast = Clamp(1 - std::fabs(l - 0.40f) * 14);
        float dx = std::fmod(x, 4.0f) - 2, dy = std::fmod(y, 4.0f) - 2, dot = Clamp(1.6f - std::hypot(dx, dy));
        c = Mix(c, kCoast * 0.62f, in * 0.70f);
        Add(c, kCoast, in * dot * 0.14f + coast * 0.45f);  // faint: small on the screen, strong dots make stripes
        // what the scan has passed lights up and fades
        float behind = sweep - x;
        if (behind > 0) Add(c, kCoast, (0.10f + 0.35f * in) * std::exp(-behind / 55));
        return c;
    });
    // its grid, with marks along the edges
    for (int i = 1; i < 8; i++) Line(s, float(i) * 64, 0, float(i) * 64, kMapH, 0.45f, kCoast * 0.16f);
    for (int i = 1; i < 4; i++) Line(s, 0, float(i) * 64, kMapW, float(i) * 64, 0.45f, kCoast * 0.16f);
    Line(s, 0, 128, kMapW, 128, 0.6f, kCoast * 0.22f);  // the equator
    for (int i = 0; i <= 64; i++) {
        float x = float(i) * 8, tall = i % 8 ? 3.0f : 7.0f;
        Line(s, x, 0, x, tall, 0.5f, kCoast * 0.5f);
        Line(s, x, kMapH - tall, x, kMapH, 0.5f, kCoast * 0.5f);
    }
    Line(s, sweep, 0, sweep, kMapH, 1.0f, kCoast * 0.9f);

    // the house sends to the others: a curve to each, with what it sends running along it
    Pt home = OnMap(kPlaces[0]);
    for (size_t k = 1; k < std::size(kPlaces); k++) {
        Pt to = OnMap(kPlaces[k]);
        Pt mid{(home.x + to.x) / 2, std::min(home.y, to.y) - 0.18f * std::fabs(to.x - home.x) - 10};
        float run = Turns(m.time + double(k) * 0.37, 2.6f);
        std::vector<Segment> way, dash;
        Pt last = home;
        for (int i = 1; i <= 40; i++) {
            float u = float(i) / 40, a = 1 - u;
            Pt p{a * a * home.x + 2 * a * u * mid.x + u * u * to.x, a * a * home.y + 2 * a * u * mid.y + u * u * to.y};
            way.push_back({last, p});
            if (std::fabs(u - run) < 0.06f) dash.push_back({last, p});
            last = p;
        }
        Lines(s, way, 0.5f, kCoast * 0.35f);
        Lines(s, dash, 1.1f, kMark);
    }
    // each place blinks, with a ring going out from it
    for (size_t k = 0; k < std::size(kPlaces); k++) {
        Pt p = OnMap(kPlaces[k]);
        float beat = Turns(m.time + double(k) * 0.29, 1.4f);
        Arc(s, p.x, p.y, 3 + 14 * beat, 0, kTurn, 0.7f, kMark * (0.7f * (1 - beat)));
        Disc(s, p.x, p.y, k ? 2.2f : 3.0f, (k ? kMark : kWhite) * (beat < 0.6f ? 1.0f : 0.45f), 5);
    }
    // one is followed at a time: marks close in on it and its place is read out
    int now = int(m.time / 3.5) % int(std::size(kPlaces));
    float since = float(std::fmod(m.time, 3.5));
    Pt p = OnMap(kPlaces[now]);
    float close = 1 - Ease(since / 0.5f);
    Brackets(s, p.x, p.y, 11 + 40 * close, 5, 1.0f, kWhite * 0.95f);
    float bx = p.x < 360 ? p.x + 18 : p.x - 150, by = p.y < 200 ? p.y + 14 : p.y - 40;
    Cover(s, {bx, by, bx + 132, by + 26}, 2, kSeaDeep, 0.8f);
    Frame(s, {bx, by, bx + 132, by + 26}, 2, 0.6f, kCoast * 0.8f);
    std::string where = kPlaces[now].where;
    Type(s, where.substr(0, size_t(std::min(Clamp((since - 0.4f) / 0.8f), 1.0f) * float(where.size()))), bx + 5, by + 9, 9, 0.8f, kCoast);
    Writing(s, {bx + 6, by + 17, bx + 126, by + 24}, 7, 300 + uint32_t(now), 1, kCoast * 0.5f);

    // a header at its top left, the clock at its foot
    Cover(s, {8, 10, 118, 28}, 2, kCoast, 0.9f);
    char line[32];
    std::snprintf(line, sizeof(line), "TRK %02d/%02d", now + 1, int(std::size(kPlaces)));
    Printed(s, line, 13, 19, 10, 1.0f, kSeaDeep, 1.5f);
    Clock(s, m, 430, 240, 12, 1.0f, kCoast * 0.9f);
    float blink = std::fmod(m.time, 1.0) < 0.5 ? 1.0f : 0.3f;
    Disc(s, 418, 240, 3, Light{1.0f, 0.3f, 0.25f} * blink, 4);
    return Finish(s, m.time, 6, {}, kMapW, kMapH);
}

namespace {

// ---- liquid crystal: dark ink on a lit panel, with the faint shapes of the segments that are off

constexpr Light kLcd{0.66f, 0.78f, 0.36f};  // the game's yellow green
constexpr Light kInk{0.10f, 0.17f, 0.08f};

// a digit of seven segments, with a slant, in a box from its top left: lines of ink
void Segments(std::vector<Segment>& out, char c, float x, float y, float w, float h) {
    static constexpr uint8_t kOn[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};  // a b c d e f g
    uint8_t on = c >= '0' && c <= '9' ? kOn[c - '0'] : c == '-' ? 0x40 : c == '#' ? 0x7F : 0;  // '#': all of them
    if (c == 'A') on = 0x77;
    if (c == 'E') on = 0x79;
    float slant = w * 0.12f;
    auto at = [&](float u, float v) { return Pt{x + u * w + (1 - v) * slant, y + v * h}; };
    const Segment kParts[7] = {
        {at(0.1f, 0), at(0.9f, 0)},        {at(1, 0.06f), at(1, 0.44f)},    {at(1, 0.56f), at(1, 0.94f)}, {at(0.1f, 1), at(0.9f, 1)},
        {at(0, 0.56f), at(0, 0.94f)},      {at(0, 0.06f), at(0, 0.44f)},    {at(0.1f, 0.5f), at(0.9f, 0.5f)}};
    for (int i = 0; i < 7; i++) {
        if (on >> i & 1) out.push_back(kParts[i]);
    }
}

// all of a line of digits, and the same with every segment on, for the faint ones
void SevenLine(Screen& ink, Screen& ghost, const std::string& text, float x, float y, float w, float h, float gap, float half) {
    std::vector<Segment> lit, all;
    for (char c : text) {
        if (c == '.' || c == ':') {
            float px = x - gap * 0.5f - w * 0.06f;
            if (c == '.') Disc(ink, px, y + h - half * 0.4f, half * 1.5f, kWhite, 0);
            else Disc(ink, px, y + h * 0.3f, half, kWhite, 0), Disc(ink, px, y + h * 0.7f, half, kWhite, 0);
            continue;
        }
        if (c != ' ') Segments(lit, c, x, y, w, h);
        Segments(all, '#', x, y, w, h);
        x += w + gap;
    }
    Lines(ink, lit, half, kWhite);
    Lines(ghost, all, half, kWhite);
}

// what is drawn on the ink screen darkens the panel; the panel's own light is from Fill
Image Liquid(const Screen& panel, const Screen& ink, const Screen& ghost, Area glass, Light dark, float faint) {
    Image out{uint32_t(panel.w), uint32_t(panel.h), std::vector<uint32_t>(panel.px.size())};
    auto byte = [](float v) { return uint32_t(std::lround(255 * Clamp(v))); };
    for (int y = 0; y < panel.h; y++) {
        for (int x = 0; x < panel.w; x++) {
            size_t i = size_t(y) * panel.w + x;
            Light p = panel.px[i];
            bool in = float(x) >= glass.x0 && float(x) < glass.x1 && float(y) >= glass.y0 && float(y) < glass.y1;
            if (in) {
                float k = Clamp(ink.px[i].g), f = Clamp(ghost.px[i].g) * faint;
                p = Mix(p, dark, std::max(k * 0.92f, f));
                // the cells of the crystal, faintly
                if (int(x) % 3 == 0 || int(y) % 3 == 0) p = p * 0.97f;
                // ink's shadow on the panel behind the glass
                size_t back = size_t(std::min(y + 2, panel.h - 1)) * panel.w + std::min(x + 2, panel.w - 1);
                p = p * (1 - 0.10f * Clamp(ink.px[back].g));
            }
            out.px[i] = 0xFF000000 | byte(p.r) << 16 | byte(p.g) << 8 | byte(p.b);
        }
    }
    return out;
}

}  // namespace

// The radio sets' and fax machine's panel, laid out as the game's: a black bezel with a red light, the lit glass with a
// blue bar at its top. A receiver that hunts across the band, its signal, what it hears, and a line of what comes in.
Image Receiver(const Scene& m) {
    constexpr int kS = 256;
    constexpr Area kGlass{16, 56, 248, 244};
    Screen panel(kS, kS), ink(kS, kS), ghost(kS, kS);
    Fill(panel, [&](float x, float y) {
        float d = BoxDistance(x, y, kGlass, 6);
        if (d > 0) return Mix(Light{0.11f, 0.11f, 0.12f}, Light{0.03f, 0.03f, 0.04f}, d / 10);
        float u = (x - kGlass.x0) / (kGlass.x1 - kGlass.x0), v = (y - kGlass.y0) / (kGlass.y1 - kGlass.y0);
        return kLcd * (1.04f - 0.10f * (u * u + v * v)) * Clamp(-d / 2.5f + 0.4f);
    });
    // the red light: on while it holds a station
    constexpr float kEach = 3.2f;
    int step = int(m.time / kEach);
    float in_step = float(std::fmod(m.time, double(kEach)));
    bool held = in_step > 1.0f;
    Disc(panel, 236, 22, 7, held ? Light{1.0f, 0.12f, 0.10f} : Light{0.30f, 0.03f, 0.03f}, held ? 8 : 2);
    Disc(panel, 233, 19, 2, kWhite * (held ? 0.7f : 0.15f), 0);
    // its blue bar
    Cover(panel, {kGlass.x0 + 4, kGlass.y0 + 4, kGlass.x1 - 4, kGlass.y0 + 26}, 2, {0.10f, 0.20f, 0.62f});
    char line[48];
    std::snprintf(line, sizeof(line), "RX CH%02d", 1 + step % 24);
    Type(panel, line, kGlass.x0 + 10, kGlass.y0 + 15, 11, 1.1f, Light{0.80f, 0.88f, 1.0f});
    for (int i = 0; i < 5; i++) {  // the band it hunts in
        bool on = i == int(in_step * 5 / kEach);
        Box(panel, {150 + 16 * float(i), kGlass.y0 + 11, 161 + 16 * float(i), kGlass.y0 + 19}, 1, Light{0.80f, 0.88f, 1.0f} * (on ? 1.0f : 0.3f));
    }
    // the frequency: hunting through the digits, then held
    uint32_t khz = 118000 + uint32_t(Chance(uint32_t(step), 3) * 18000) / 25 * 25;
    if (!held) khz = 118000 + (uint32_t(m.time * 977) % 18000) / 25 * 25;
    std::snprintf(line, sizeof(line), "%3u.%03u", khz / 1000, khz % 1000);
    SevenLine(ink, ghost, line, 30, 98, 26, 50, 7, 3.0f);
    Type(ink, "MHZ", 196, 165, 10, 1.0f, kWhite);
    Type(ink, held ? "LOCK" : "SCAN", 30, 165, 10, 1.0f, kWhite);
    // how strong it is
    float strength = held ? 0.65f + 0.3f * std::sin(float(m.time) * 3.1f) * 0.5f : 0.15f + 0.2f * Chance(uint32_t(m.time * 12), 1);
    for (int i = 0; i < 8; i++) {
        float x = 30 + 11 * float(i), tall = 6 + 3.2f * float(i);
        Box(i < int(strength * 9) ? ink : ghost, {x, 230 - tall, x + 7, 230}, 0.5f, kWhite);
    }
    // what it hears, bar by bar
    for (int i = 0; i < 20; i++) {
        float x = 130 + 5.4f * float(i), f = float(i) / 19;
        float high = held ? 0.25f + 0.7f * std::exp(-std::pow((f - 0.5f) * 4, 2.0f)) * (0.6f + 0.4f * std::sin(float(m.time) * 7 + float(i)))
                          : 0.1f + 0.5f * Chance(uint32_t(m.time * 10) + uint32_t(i) * 13, 5);
        Box(ink, {x, 230 - 44 * Clamp(high), x + 3.6f, 230}, 0.3f, kWhite);
        Box(ghost, {x, 186, x + 3.6f, 230}, 0.3f, kWhite);
    }
    // a line of what comes in, running past
    float run = float(std::fmod(m.time * 40, 2000.0));
    for (int i = 0; i < 12; i++) {
        float x = 236 - std::fmod(run + float(i) * 22, 264.0f);
        if (x < 24 || x > 232) continue;
        char pair[3];
        std::snprintf(pair, sizeof(pair), "%02X", uint32_t(Chance(uint32_t((run + float(i) * 22) / 264) * 12 + uint32_t(i), 9) * 255));
        if (held) Type(ink, pair, x, 182, 7, 0.75f, kWhite);
    }
    return Liquid(panel, ink, ghost, kGlass, kInk, 0.10f);
}

// A cyan panel under a dark blue rim, as the game's: a tuner's dial, a pointer that drifts and a level that moves
Image Tuner(const Scene& m) {
    constexpr int kS = 128;
    constexpr Area kGlass{8, 8, 120, 120};
    Screen panel(kS, kS), ink(kS, kS), ghost(kS, kS);
    Fill(panel, [&](float x, float y) {
        float d = BoxDistance(x, y, kGlass, 4);
        if (d > 0) return Mix(Light{0.12f, 0.24f, 0.70f}, Light{0.04f, 0.08f, 0.30f}, d / 8);
        return Light{0.22f, 0.86f, 1.0f} * (1.02f - 0.0006f * ((x - 40) * (x - 40) + (y - 40) * (y - 40)) / 10);
    });
    float drift = 0.5f + 0.42f * std::sin(float(m.time) * 0.35f);
    char line[16];
    std::snprintf(line, sizeof(line), "%5.1f", 88.0 + drift * 20);
    SevenLine(ink, ghost, line, 20, 24, 15, 28, 4, 1.8f);
    for (int i = 0; i <= 20; i++) {
        float x = 16 + 4.8f * float(i);
        Line(ink, x, 70, x, i % 5 ? 74.0f : 78.0f, 0.5f, kWhite);
    }
    Line(ink, 16 + 96 * drift, 66, 16 + 96 * drift, 84, 1.2f, kWhite);
    float level = 0.4f + 0.5f * Chance(uint32_t(m.time * 8), 2);
    Box(ink, {16, 96, 16 + 96 * level, 104}, 0.5f, kWhite);
    Box(ghost, {16, 96, 112, 104}, 0.5f, kWhite);
    return Liquid(panel, ink, ghost, kGlass, {0.02f, 0.10f, 0.32f}, 0.09f);
}

// The video recorder's glowing window, as the game's: its channel, its tape's counter, and a blue sign that it plays
Image Recorder(const Scene& m) {
    constexpr int kW2 = 256, kH2 = 128;
    constexpr Light kGlow{0.62f, 0.86f, 0.90f};
    Screen s(kW2, kH2), ghost(kW2, kH2);
    Fill(s, [&](float, float y) { return Light{0.012f, 0.016f, 0.02f} * (1 + 0.5f * Clamp((y - 24) / 100)); });
    // the counter runs as it plays; the channel changes now and then
    double played = std::fmod(m.time, 36000.0);
    int seconds = int(played);
    char line[16];
    std::snprintf(line, sizeof(line), "%d", 1 + int(m.time / 40) % 9);
    Screen ink(kW2, kH2);
    SevenLine(ink, ghost, line, 10, 42, 18, 42, 5, 2.6f);
    std::snprintf(line, sizeof(line), "%d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
    SevenLine(ink, ghost, line, 50, 42, 18, 42, 9, 2.6f);
    for (size_t i = 0; i < s.px.size(); i++) {
        Add(s.px[i], kGlow, Clamp(ink.px[i].g) + 0.05f * Clamp(ghost.px[i].g));
    }
    // a soft glow round what is lit
    Screen soft = s;
    for (int y = 2; y < kH2 - 2; y++) {
        for (int x = 2; x < kW2 - 2; x++) {
            float k = 0;
            for (int d = -2; d <= 2; d++) k += ink.px[size_t(y + d) * kW2 + x].g + ink.px[size_t(y) * kW2 + x + d].g;
            Add(soft.px[size_t(y) * kW2 + x], kGlow, 0.035f * k);
        }
    }
    s = soft;
    // two reels turning, and the blue sign with what it does
    for (float cx : {66.0f, 106.0f}) {
        float a = float(m.time) * 2.6f;
        Arc(s, cx, 104, 9, 0, kTurn, 0.8f, kGlow * 0.7f);
        for (int k = 0; k < 3; k++) {
            float b = a + float(k) * kTurn / 3;
            Line(s, cx, 104, cx + std::cos(b) * 7, 104 + std::sin(b) * 7, 0.7f, kGlow * 0.7f);
        }
    }
    Line(s, 75, 113, 97, 113, 0.6f, kGlow * 0.5f);
    constexpr Area kSign{196, 36, 248, 78};
    Cover(s, kSign, 8, {0.20f, 0.34f, 0.80f});
    Frame(s, kSign, 8, 0.8f, Light{0.55f, 0.70f, 1.0f});
    float pulse = 0.75f + 0.25f * std::sin(float(m.time) * 3);
    Lines(s, {{{214, 46}, {214, 68}}, {{214, 68}, {234, 57}}, {{234, 57}, {214, 46}}}, 1.8f, kWhite * pulse);
    if (std::fmod(m.time, 1.0) < 0.6) Disc(s, 186, 46, 3, {1.0f, 0.15f, 0.12f}, 4);
    Image out{kW2, kH2, std::vector<uint32_t>(s.px.size())};
    auto byte = [](float v) { return uint32_t(std::lround(255 * Clamp(v))); };
    for (size_t i = 0; i < s.px.size(); i++) out.px[i] = 0xFF000000 | byte(s.px[i].r) << 16 | byte(s.px[i].g) << 8 | byte(s.px[i].b);
    return out;
}

// The remote's touch screen beside the comms room's desk, as the game's: its power key, the source it picks, the twelve
// sources and three memories, and the time. One is lit, and now and then another is touched.
Image Remote(const Scene& m) {
    constexpr int kS = 256;
    constexpr Light kTeal{0.50f, 0.80f, 0.74f}, kFace{0.66f, 0.93f, 0.88f}, kDark{0.07f, 0.26f, 0.24f};
    Screen s(kS, kS);
    Fill(s, [&](float x, float y) {
        Light c = kTeal * (1.02f - 0.12f * std::hypot((x - 110) / 256, (y - 90) / 256));
        if (x < 6 || x > 250) c = c * 0.75f;
        return c;
    });
    static constexpr const char* kKeys[15] = {"AUDIO", "TUNER", "CD", "DVD", "LD", "TAPE", "SAT", "CABLE", "TV", "VCR1", "VCR2", "AUX", "M1", "M2", "M3"};
    int chosen = int(Chance(uint32_t(m.time / 6), 4) * 12);
    float since = float(std::fmod(m.time, 6.0));
    auto Key = [&](Area a, const char* name, bool lit, float pressed) {
        Cover(s, {a.x0 + 2, a.y0 + 3, a.x1 + 2, a.y1 + 3}, 6, kDark, 0.45f);  // its shadow
        Area f{a.x0 + pressed, a.y0 + pressed, a.x1 + pressed, a.y1 + pressed};
        Cover(s, f, 6, lit ? kDark : kFace);
        Frame(s, f, 6, 1.1f, kDark);
        Line(s, f.x0 + 6, f.y0 + 2.5f, f.x1 - 6, f.y0 + 2.5f, 0.6f, kWhite * (lit ? 0.1f : 0.35f));
        float w = (Step(11) + 0.5f) * float(std::strlen(name));
        if (lit) Type(s, name, (f.x0 + f.x1) / 2 - w / 2, (f.y0 + f.y1) / 2, 11, 1.2f, kFace);
        else Printed(s, name, (f.x0 + f.x1) / 2 - w / 2, (f.y0 + f.y1) / 2, 11, 0.9f, kDark, 0.5f);
    };
    Key({16, 22, 84, 48}, "POWER", false, 0);
    Line(s, 16, 54, 84, 54, 1.2f, kDark * 0.8f);
    // the source it picks, on a black bar with its corner cut
    std::vector<Pt> bar = {{108, 50}, {124, 30}, {242, 30}, {242, 50}};
    for (int y = 28; y < 52; y++) {
        for (int x = 104; x < 244; x++) {
            Light& p = s.px[size_t(y) * kS + x];
            p = Mix(p, {0.02f, 0.03f, 0.03f}, Edge(ToPolygon(float(x) + 0.5f, float(y) + 0.5f, bar.data(), bar.size())));
        }
    }
    std::string source = std::string("SOURCE ") + kKeys[chosen];
    Type(s, source, 128, 40, 10, 1.0f, kFace);
    char clock[24];
    std::snprintf(clock, sizeof(clock), "%s %d:%02d  1/1", m.hour < 12 ? "AM" : "PM", (m.hour + 11) % 12 + 1, m.minute);
    Printed(s, clock, 132, 16, 9, 0.7f, kDark, 0.5f);
    for (int i = 0; i < 15; i++) {
        float x = 18 + 76 * float(i % 3), y = 62 + 38 * float(i / 3);
        bool lit = i == chosen;
        Key({x, y, x + 68, y + 26}, kKeys[i], lit, lit && since < 0.25f ? 1.5f : 0);
    }
    Line(s, 16, 208, 240, 208, 0.8f, kDark * 0.5f);  // the memories below
    Image out{kS, kS, std::vector<uint32_t>(s.px.size())};
    auto byte = [](float v) { return uint32_t(std::lround(255 * Clamp(v))); };
    for (size_t i = 0; i < s.px.size(); i++) out.px[i] = 0xFF000000 | byte(s.px[i].r) << 16 | byte(s.px[i].g) << 8 | byte(s.px[i].b);
    return out;
}

// ---- Chain Reaction: a power unit's panel, and the laptop with a plan of the power station

// The unit's whole front plate, twice as wide as tall, laid out as the game's: a breaker at each side of a green glass,
// four small lamps under it, and labels too worn to read.
Image PowerPanel(const Scene& m) {
    constexpr int kAcross = 512, kDown = 256;
    constexpr Area kGlass{167, 48, 337, 160};
    constexpr Light kLit{0.28f, 0.74f, 0.33f}, kDark{0.015f, 0.10f, 0.03f};
    Screen s(kAcross, kDown), ink(kAcross, kDown), ghost(kAcross, kDown);
    Fill(s, [&](float x, float y) {
        float d = BoxDistance(x, y, kGlass, 5);
        if (d < 0) {
            float u = (x - kGlass.x0) / (kGlass.x1 - kGlass.x0) - 0.5f, v = (y - kGlass.y0) / (kGlass.y1 - kGlass.y0) - 0.4f;
            return kLit * (1.12f - 0.55f * (u * u + v * v)) * Clamp(-d / 2.5f + 0.4f);
        }
        if (d < 12) return Light{0.012f, 0.012f, 0.013f} * (1 + d * 0.12f);
        float edge = std::min({x, y, float(kAcross) - x, float(kDown) - y});
        float grain = 0.070f + 0.012f * Chance(uint32_t(x / 5), uint32_t(y)) + 0.006f * std::sin(y * 0.03f);
        if (edge < 3) grain += 0.05f * (1 - edge / 3);
        return Light{grain * 0.95f, grain, grain * 0.96f};
    });
    auto screw = [&](float x, float y, float turn) {
        Cover(s, {x - 7, y - 7, x + 7, y + 7}, 7, {0.02f, 0.02f, 0.02f});
        Disc(s, x, y, 5.2f, Light{0.27f, 0.28f, 0.28f}, 0);
        Disc(s, x - 1.2f, y - 1.4f, 2.6f, Light{0.10f, 0.10f, 0.10f}, 2);
        float dx = std::cos(turn) * 4.2f, dy = std::sin(turn) * 4.2f;
        for (float k = -1; k <= 1; k += 0.1f) Cover(s, {x + dx * k - 0.8f, y + dy * k - 0.8f, x + dx * k + 0.8f, y + dy * k + 0.8f}, 0.8f, {0.02f, 0.02f, 0.02f});
    };
    screw(14, 14, 0.5f), screw(498, 14, 2.1f), screw(14, 242, 1.2f), screw(498, 242, 2.8f);
    // a breaker: its frame, a lamp, and a rocker that is up
    auto breaker = [&](float cx, Light lamp, float lit) {
        Cover(s, {cx - 46, 30, cx + 46, 164}, 5, {0.010f, 0.010f, 0.011f});
        Frame(s, {cx - 32, 41, cx + 32, 152}, 3, 1.6f, {0.27f, 0.29f, 0.28f});
        Disc(s, cx, 71, 9, Light{0.12f, 0.12f, 0.12f}, 0);
        Disc(s, cx, 71, 6, lamp * lit, 9 * lit);
        Disc(s, cx - 2, 69, 1.8f, kWhite * 0.5f, 0);
        for (float y = 94; y < 142; y++) {  // the rocker leans in at its top
            float v = (y - 94) / 48, shade = v < 0.55f ? 0.34f - 0.16f * v : 0.13f + 0.10f * (v - 0.55f);
            Cover(s, {cx - 23, y, cx + 23, y + 1}, 0, {shade, shade * 1.01f, shade});
        }
        Line(s, cx, 100, cx, 112, 1.3f, {0.5f, 0.5f, 0.5f});
        Arc(s, cx, 130, 4.5f, 0, kTurn, 1.0f, {0.22f, 0.22f, 0.22f});
        Cover(s, {cx - 26, 143, cx + 26, 148}, 1, {0.40f, 0.42f, 0.41f});
    };
    float beat = float(std::fmod(m.time, 2.4));
    breaker(88, {0.35f, 1.0f, 0.42f}, 1);
    breaker(424, {1.0f, 0.62f, 0.15f}, beat < 1.2f ? 1.0f : 0.25f);
    // engraved labels, over and under the breakers
    constexpr Light kPaint{0.42f, 0.44f, 0.43f};
    auto label = [&](const char* text, float cx, float y, float h) { Type(s, text, cx - Step(h) * float(std::strlen(text)) / 2, y, h, h * 0.10f, kPaint); };
    label("L1", 88, 13, 10), label("L2", 424, 13, 10);
    label("220V 50A", 88, 183, 9), label("AUX 24V", 424, 183, 9);
    Frame(s, {48, 173, 128, 193}, 2, 0.6f, kPaint * 0.6f), Frame(s, {384, 173, 464, 193}, 2, 0.6f, kPaint * 0.6f);
    for (int i = 0; i < 4; i++) {  // the lamps under the glass, one after another
        float x = 204 + 32 * float(i);
        Cover(s, {x - 9, 179, x + 9, 197}, 9, {0.02f, 0.02f, 0.02f});
        bool on = i == 0 || i == 1 + int(m.time * 1.6) % 3;
        Disc(s, x, 188, 5.4f, (i ? Light{0.75f, 0.95f, 0.80f} : Light{0.35f, 1.0f, 0.42f}) * (on ? 0.9f : 0.16f), on ? 6.0f : 0.0f);
    }
    for (int i = 0; i < 26; i++) {  // the grille at its foot
        float x = 106 + 12 * float(i);
        Cover(s, {x, 216, x + 6, 238}, 3, {0.012f, 0.012f, 0.012f});
    }
    // the glass: volts in a pale box, the load of three phases, and the wave between them
    Cover(s, {253, 58, 328, 95}, 2, {0.72f, 0.94f, 0.74f});
    char line[24];
    std::snprintf(line, sizeof(line), "%3d", 218 + int(std::lround(2.4 * std::sin(m.time * 0.7) + 1.2 * std::sin(m.time * 2.3))));
    SevenLine(ink, ghost, line, 262, 64, 11, 24, 6, 1.7f);
    Type(ink, "V", 313, 83, 9, 0.9f, kWhite);
    Type(ink, "50.0 HZ", 176, 62, 7, 0.75f, kWhite);
    Type(ink, "ON LINE", 176, 76, 7, 0.75f, kWhite);
    for (int i = 0; i < 3; i++) {
        float x = 178 + 21 * float(i), high = 34 + 9 * std::sin(float(std::fmod(m.time, 600.0)) * (0.8f + 0.3f * float(i)) + 2 * float(i));
        for (int k = 0; k < 9; k++) Box(150 - 6.4f * float(k) > 150 - high ? ink : ghost, {x, 145 - 6.4f * float(k), x + 13, 149.5f - 6.4f * float(k)}, 0.4f, kWhite);
    }
    std::vector<Segment> wave;
    Pt last{};
    for (float x = 252; x <= 328; x += 1.5f) {
        Pt at{x, 126 - 17 * std::sin((x - 252) * 0.166f - float(std::fmod(m.time * 5, double(kTurn))))};
        if (x > 252) wave.push_back({last, at});
        last = at;
    }
    Lines(ink, wave, 1.0f, kWhite);
    Line(ghost, 252, 126, 328, 126, 0.6f, kWhite);
    Box(ink, {250, 104, 251, 150}, 0, kWhite), Box(ink, {250, 149, 329, 150}, 0, kWhite);
    return Liquid(s, ink, ghost, kGlass, kDark, 0.13f);
}

// The laptop's page, laid out as the game's: a plan on a pale sheet, all the ground within a green circle, a river down
// it, a building within a bright frame, the reactors' sign, and notes. A sweep goes round and the frame's corners close.
Image SitePlan(const Scene& m) {
    Screen s(kW, kH);
    constexpr float kX = 256, kY = 200, kR = 206;  // the circle, a little wider than tall on the texture, round on the screen
    constexpr Light kGround{0.52f, 0.84f, 0.47f}, kOlive{0.45f, 0.58f, 0.22f}, kFrame{0.10f, 0.86f, 0.04f};
    float sweep = Turns(m.time, 7) * kTurn;
    auto river = [](float y) { return 142 + 12 * std::sin(y * 0.013f + 0.6f) + 5 * std::sin(y * 0.031f); };
    Fill(s, [&](float x, float y) {
        float v = y / kTall;
        Light sheet = Mix({0.80f, 0.82f, 0.85f}, {0.92f, 0.94f, 0.97f}, v);
        if (std::fmod(x, 32.0f) < 1 || std::fmod(y, 32.0f) < 1) sheet = sheet * 0.955f;
        float d = std::hypot(x - kX, y - kY) - kR, in = Edge(d);
        float wet = Edge(std::fabs(x - river(y)) - 15);
        if (in > 0) {
            Light land = Mix(kGround, {0.62f, 0.92f, 0.58f}, v);
            float contour = std::sin(x * 0.021f + 1.7f * std::sin(y * 0.017f)) + std::cos(y * 0.024f + std::sin(x * 0.013f));
            float line = std::fabs(contour * 2.2f - std::round(contour * 2.2f));
            if (line < 0.045f) land = land * 0.88f;
            float behind = Wrap(sweep - std::atan2(y - kY, x - kX));
            land = Mix(land, {0.80f, 1.0f, 0.72f}, 0.55f * Clamp(1 - behind / 1.1f));
            sheet = Mix(sheet, land, in);
        }
        sheet = Mix(sheet, in > 0.5f ? Light{0.42f, 0.66f, 0.62f} : Light{0.72f, 0.80f, 0.90f}, wet);
        return std::fabs(d) < 1.6f ? Mix(sheet, {0.24f, 0.60f, 0.22f}, 0.8f) : sheet;
    });
    for (float r : {69.0f, 138.0f}) {
        for (float a = 0; a < kTurn; a += 0.05f) Cover(s, {kX + r * std::cos(a) - 1, kY + r * std::sin(a) - 1, kX + r * std::cos(a) + 1, kY + r * std::sin(a) + 1}, 1, {0.28f, 0.58f, 0.26f}, 0.55f);
    }
    auto dark = [&](Area a, float corner, Light c, float part = 1.0f) { Cover(s, a, corner, c, part); };
    // roads: from the gate past the halls and over the river
    dark({186, 40, 194, 388}, 0, {0.86f, 0.90f, 0.78f}, 0.8f), dark({72, 246, 452, 253}, 0, {0.86f, 0.90f, 0.78f}, 0.8f);
    // the turbine hall in the frame, its cooling towers, and the long store beside it
    dark({232, 108, 274, 204}, 2, kOlive), dark({238, 114, 268, 198}, 1, kOlive * 1.22f);
    for (int i = 0; i < 5; i++) dark({241, 119 + 16 * float(i), 265, 128 + 16 * float(i)}, 1, kOlive * 0.85f);
    for (float y : {126.0f, 166.0f}) dark({280, y - 14, 308, y + 14}, 14, kOlive), dark({285, y - 9, 303, y + 9}, 9, kOlive * 1.35f);
    dark({330, 146, 432, 164}, 1, kOlive), dark({330, 170, 420, 206}, 1, kOlive);
    for (int i = 0; i < 6; i++) dark({335 + 14 * float(i), 175, 344 + 14 * float(i), 201}, 1, kOlive * 1.25f);
    dark({424, 176, 446, 212}, 1, kOlive), dark({336, 214, 372, 228}, 1, kOlive * 1.1f);
    dark({330, 268, 408, 296}, 1, kOlive * 1.15f), dark({346, 304, 386, 322}, 1, kOlive);
    // guards that walk their rounds
    auto guard = [&](float x0, float y0, float x1, float y1, float each, float from) {
        float t = Turns(m.time + from, each) * 2, k = Ease(t < 1 ? t : 2 - t), x = x0 + (x1 - x0) * k, y = y0 + (y1 - y0) * k;
        dark({x - 4.5f, y - 4.5f, x + 4.5f, y + 4.5f}, 4.5f, {1, 1, 1}), dark({x - 3, y - 3, x + 3, y + 3}, 3, {0.84f, 0.10f, 0.08f});
    };
    guard(320, 120, 320, 240, 13, 0), guard(200, 250, 430, 250, 19, 4), guard(442, 226, 398, 262, 11, 2);
    // the frame, its corners marked, and what it is on
    constexpr Area kPicked{147, 36, 318, 226};
    float pulse = 0.5f + 0.5f * std::sin(float(std::fmod(m.time, 600.0)) * 3);
    Cover(s, kPicked, 0, {0.5f, 1.0f, 0.4f}, 0.10f + 0.06f * pulse);
    auto rule = [&](Area a, float wide, Light c) {
        dark({a.x0, a.y0, a.x1, a.y0 + wide}, 0, c), dark({a.x0, a.y1 - wide, a.x1, a.y1}, 0, c);
        dark({a.x0, a.y0, a.x0 + wide, a.y1}, 0, c), dark({a.x1 - wide, a.y0, a.x1, a.y1}, 0, c);
    };
    rule(kPicked, 5, kFrame);
    float out = 7 + 4 * pulse;
    for (int i = 0; i < 4; i++) {
        float x = i & 1 ? kPicked.x1 + out : kPicked.x0 - out, y = i & 2 ? kPicked.y1 + out : kPicked.y0 - out, dx = i & 1 ? -16.0f : 16.0f, dy = i & 2 ? -16.0f : 16.0f;
        dark({std::min(x, x + dx), y - 1.2f, std::max(x, x + dx), y + 1.2f}, 0, {0.05f, 0.42f, 0.03f});
        dark({x - 1.2f, std::min(y, y + dy), x + 1.2f, std::max(y, y + dy)}, 0, {0.05f, 0.42f, 0.03f});
    }
    // the sign of radiation where the game has its yellow one
    dark({246, 238, 318, 310}, 36, {0.20f, 0.16f, 0.02f}), dark({249, 241, 315, 307}, 33, {1.0f, 0.78f, 0.06f});
    for (int y = 238; y < 311; y++) {
        for (int x = 246; x < 319; x++) {
            float dx = float(x) + 0.5f - 282, dy = float(y) + 0.5f - 274, r = std::hypot(dx, dy), a = Wrap(std::atan2(dy, dx) + kPi / 6 + kPi / 3);
            float off = std::fabs(std::fmod(a, kTurn / 3) - kTurn / 6) - kTurn / 12;  // three blades of a sixth each
            float k = std::max(Edge(r - 5.5f), std::min({Edge(off * r), Edge(r - 27), Edge(9 - r)}));
            Light& p = s.px[size_t(y) * s.w + x];
            p = Mix(p, {0.07f, 0.06f, 0.02f}, k);
        }
    }
    // the notes: its title, the plan's numbers at the left, and what the frame is on
    auto type = [&](const char* text, float x, float y, float h, Light c = Light{0.10f, 0.11f, 0.12f}) {
        Screen t(s.w, int(h) + 10);
        Type(t, text, x, h / 2 + 4, h, h * 0.105f, kWhite);
        for (int row = 0; row < t.h; row++) {
            int to = int(y - h / 2 - 4) + row;
            if (to < 0 || to >= s.h) continue;
            for (int i = 0; i < s.w; i++) {
                float k = Clamp(t.px[size_t(row) * s.w + i].g);
                if (k > 0) s.px[size_t(to) * s.w + i] = Mix(s.px[size_t(to) * s.w + i], c, k);
            }
        }
    };
    dark({0, 0, kWide, 22}, 0, {0.24f, 0.17f, 0.17f});
    type("POWER STATION  SITE PLAN", 14, 11, 10, {0.94f, 0.90f, 0.88f});
    bool lit = std::fmod(m.time, 1.2) < 0.7;
    dark({486, 6, 496, 16}, 5, lit ? Light{0.95f, 0.20f, 0.14f} : Light{0.45f, 0.16f, 0.14f});
    type("LIVE", 446, 11, 9, {0.94f, 0.90f, 0.88f});
    dark({160, 48, 304, 88}, 3, {0.96f, 1.0f, 0.94f}, 0.72f);
    type("TURBINE HALL", 168, 60, 11), type("SECTOR 4", 168, 77, 9, {0.14f, 0.42f, 0.10f});
    static constexpr const char* kNotes[] = {"N 48.21", "E 24.05", "ALT 212", "GRID C7", "WIND 04"};
    for (int i = 0; i < 5; i++) {
        float y = 238 + 26 * float(i);
        dark({12, y - 9, 92, y + 9}, 2, {0.97f, 0.98f, 0.99f}, 0.62f);
        type(kNotes[i], 17, y, 9);
    }
    dark({336, 336, 502, 420}, 3, {0.97f, 0.98f, 0.99f}, 0.86f);
    type("REACTOR 2", 344, 349, 11, {0.62f, 0.24f, 0.05f});
    char line[24];
    std::snprintf(line, sizeof(line), "TEMP  %3d C", 284 + int(std::lround(3 * std::sin(m.time * 0.6))));
    type(line, 344, 368, 9);
    std::snprintf(line, sizeof(line), "LOAD  %3d MW", 610 + int(std::lround(9 * std::sin(m.time * 0.37 + 1))));
    type(line, 344, 385, 9);
    std::vector<Pt> trace;
    for (int i = 0; i < 74; i++) trace.push_back({346 + 2 * float(i), 407 - 9 * Chance(uint32_t(m.time * 8) + uint32_t(i), 21) * (i % 9 ? 0.45f : 1.0f)});
    for (size_t i = 1; i < trace.size(); i++) {
        float top = std::min(trace[i - 1].y, trace[i].y), foot = std::max(trace[i - 1].y, trace[i].y);
        dark({trace[i].x - 0.8f, top - 0.8f, trace[i].x + 0.8f, foot + 0.8f}, 0.5f, {0.14f, 0.52f, 0.12f});
    }
    return Finish(s, m.time, 11);
}

// ---- the page a code is put in on

namespace {

constexpr float kU = float(kUnit);

// what is on the screen, seen through a shape
template <class Seen>
Image Cut(const Screen& s, Seen seen) {
    Image out{uint32_t(s.w), uint32_t(s.h), std::vector<uint32_t>(s.px.size())};
    auto byte = [](float v) { return uint32_t(std::lround(255 * Clamp(v))); };
    for (int y = 0; y < s.h; y++) {
        for (int x = 0; x < s.w; x++) {
            const Light& p = s.px[size_t(y) * s.w + x];
            out.px[size_t(y) * s.w + x] = byte(seen(float(x) + 0.5f, float(y) + 0.5f)) << 24 | byte(p.r) << 16 | byte(p.g) << 8 | byte(p.b);
        }
    }
    return out;
}

enum class Press { kUp, kPointedAt, kDown };

void Cap(Screen& s, Area a, int digit, Press press) {
    bool lit = press != Press::kUp, down = press == Press::kDown;
    float sink = down ? 3.0f : 0.0f;
    Cover(s, {a.x0 + 4, a.y0 + 5, a.x1 - 4, a.y1 - 2}, 14, {0.004f, 0.005f, 0.006f});
    Area c{a.x0 + 6, a.y0 + 5 + sink, a.x1 - 6, a.y1 - 9 + sink};
    Light top{0.25f, 0.27f, 0.30f}, foot{0.085f, 0.095f, 0.11f};
    if (lit) top = {0.40f, 0.29f, 0.12f}, foot = {0.17f, 0.11f, 0.035f};
    if (down) top = {0.72f, 0.50f, 0.18f}, foot = {0.42f, 0.27f, 0.08f};
    for (int y = int(c.y0); y <= int(c.y1); y++) {
        for (int x = int(c.x0); x <= int(c.x1); x++) {
            float k = Edge(BoxDistance(float(x) + 0.5f, float(y) + 0.5f, c, 12));
            Light& p = s.px[size_t(y) * s.w + x];
            p = Mix(p, Mix(top, foot, (float(y) - c.y0) / (c.y1 - c.y0)), k);
        }
    }
    s.Add(c, kWhite, [&](float x, float y) {  // its upper edge takes the light
        return 0.30f * Clamp(1 - std::fabs(BoxDistance(x, y, c, 12) + 1.5f)) * Clamp(1 - (y - c.y0) / 46);
    });
    Frame(s, c, 12, lit ? 1.8f : 0.8f, lit ? kGold : Light{0.16f, 0.17f, 0.19f});
    char text[2] = {char('0' + digit), 0};
    Text(s, text, (c.x0 + c.x1) / 2, (c.y0 + c.y1) / 2, 46, 4.4f, lit ? Light{1, 0.93f, 0.76f} : Light{0.86f, 0.89f, 0.93f});
}

}  // namespace

Image Pad() {
    constexpr float kAcrossPx = kPadWide * kU, kDownPx = kPadTall * kU;
    Screen s(512, 1024);
    Area a{4, 4, kAcrossPx - 4, kDownPx - 4};
    Fill(s, [&](float x, float y) {
        float down = y / kDownPx, d = BoxDistance(x, y, a, 26);
        if (d > -9) return Mix({0.62f, 0.65f, 0.70f}, {0.17f, 0.18f, 0.20f}, down * 1.3f) * (d > -2 || d < -7 ? 0.55f : 1.0f);  // a steel rim
        return Mix({0.075f, 0.082f, 0.095f}, {0.022f, 0.025f, 0.030f}, down) * ((int(x) + int(y)) % 6 ? 1.0f : 1.12f);
    });
    Area window{36, 10 * kU, kAcrossPx - 36, 40 * kU};  // the code's
    Cover(s, window, 12, {0.008f, 0.022f, 0.012f});
    Frame(s, window, 12, 1.4f, {0.14f, 0.17f, 0.16f});
    for (int digit = 0; digit < 10; digit++) {
        auto [x, y] = PlaceOfKey(digit);
        Cap(s, {float(x) * kU, float(y) * kU, float(x + kKeyWide) * kU, float(y + kKeyWide) * kU}, digit, Press::kUp);
    }
    Bird(s, 97 * kU, 165 * kU, 24 * kU, {0.34f, 0.36f, 0.40f}, 0);
    return Cut(s, [&](float x, float y) { return 0.97f * Edge(BoxDistance(x, y, a, 26)); });
}

Image Key(int digit, bool down) {
    constexpr float kSize = kKeyWide * kU;
    Screen s(256, 256);
    Fill(s, [](float, float) { return Light{0.05f, 0.035f, 0.015f}; });
    Cap(s, {0, 0, kSize, kSize}, digit, down ? Press::kDown : Press::kPointedAt);
    return Cut(s, [&](float x, float y) { return Edge(BoxDistance(x, y, {3, 3, kSize - 3, kSize - 2}, 15)); });
}

Image Digit(char digit, State state) {
    constexpr float kAcrossPx = kDigitWide * kU, kDownPx = kDigitTall * kU;
    Light lit = state == State::kWrong ? Light{1.0f, 0.22f, 0.16f} : kGreen;
    Area a{4, 4, kAcrossPx - 4, kDownPx - 4};
    Screen s(128, 128);
    Fill(s, [&](float, float) { return lit * 0.055f; });
    Frame(s, a, 8, digit == '_' ? 1.6f : 1.0f, lit * (digit == '_' ? 0.75f : 0.30f));
    if (digit >= '0' && digit <= '9') {
        char text[2] = {digit, 0};
        Text(s, text, kAcrossPx / 2, kDownPx / 2, 58, 4.2f, lit);
    } else if (digit == '_') {
        Box(s, {24, kDownPx - 26, kAcrossPx - 24, kDownPx - 18}, 3, lit);
    } else {
        Disc(s, kAcrossPx / 2, kDownPx / 2, 6, lit * 0.45f, 6);
    }
    return Cut(s, [&](float x, float y) { return Edge(BoxDistance(x, y, a, 8) - 1); });
}

Image Note(const char* code) {
    constexpr float kAcrossPx = kPadWide * kU, kDownPx = kNoteTall * kU;
    Screen s(512, 256);
    Area a{4, 4, kAcrossPx - 4, kDownPx - 4};
    Fill(s, [&](float x, float y) {
        if (BoxDistance(x, y, a, 20) > -7) return Mix({0.62f, 0.65f, 0.70f}, {0.17f, 0.18f, 0.20f}, y / kDownPx * 1.3f) * 0.8f;  // the keypad's rim
        return Light{0.030f, 0.024f, 0.010f};
    });
    Padlock(s, 44, kDownPx / 2 - 3, 34, 1, kAmber);
    for (int i = 0; i < 4 && code[i]; i++) {
        const char digit[2] = {code[i], 0};
        Text(s, digit, 96 + (kAcrossPx - 126) * (float(i) + 0.5f) / 4, kDownPx / 2, 50, 3.8f, kAmber);
    }
    return Cut(s, [&](float x, float y) { return 0.97f * Edge(BoxDistance(x, y, a, 20)); });
}

Image Lock(State state) {
    constexpr float kSize = kKeyWide * kU;
    Screen s(256, 256);
    Padlock(s, kSize / 2, kSize / 2 - 8, 56, 0, state == State::kTyping ? kAmber : Light{1.0f, 0.16f, 0.12f} * (state == State::kWrong ? 1.0f : 0.8f));
    Image out = Cut(s, [](float, float) { return 1.0f; });
    for (uint32_t& p : out.px) {  // light over the panel: as strong as it is bright
        uint32_t most = std::max({p >> 16 & 0xFF, p >> 8 & 0xFF, p & 0xFF});
        auto full = [&](uint32_t v) { return most ? v * 255 / most : 0; };
        p = most << 24 | full(p >> 16 & 0xFF) << 16 | full(p >> 8 & 0xFF) << 8 | full(p & 0xFF);
    }
    return out;
}

}  // namespace game::terminal_art
