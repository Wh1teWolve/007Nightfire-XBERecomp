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

// ---- Sub Pen's own computers, in each base: a submarine's plans, and the sonar. The map's screens each show a part of
// the game's pictures, some much enlarged, as they are, so these keep the places of all that is on those, at twice the
// size, in each base's colours

namespace {

constexpr int kPenW = int(kPenWide), kPenH = int(kPenTall);

void PenGround(Screen& s, const Side& side) {
    Fill(s, [&](float x, float y) {
        Light c = Mix(side.deep, side.dark, std::hypot((x - 190) / 512, (y - 120) / 256) * 1.5f);
        if (int(x) % 32 == 0 || int(y) % 32 == 0) Add(c, side.lit, 0.03f);
        return c;
    });
}

// a submarine from its side, bow at the right: where its hull's top and foot are at x
struct Hull {
    float x0, x1, cy, half;
    float Half(float x) const {
        float u = (x - x0) / (x1 - x0);
        if (u < 0 || u > 1) return -1;
        if (u > 0.9f) return half * std::sqrt(Clamp(1 - std::pow((u - 0.9f) / 0.1f, 2.0f)));    // its round bow
        if (u < 0.06f) return half * std::sqrt(Clamp(1 - std::pow((0.06f - u) / 0.06f, 2.0f)));  // its round stern
        return half;
    }
    std::vector<Pt> Outline() const {
        std::vector<Pt> p;
        for (int i = 0; i <= 96; i++) {
            float x = x0 + (x1 - x0) * float(i) / 96;
            p.push_back({x, cy - std::max(Half(x), 0.0f)});
        }
        for (int i = 96; i >= 0; i--) {
            float x = x0 + (x1 - x0) * float(i) / 96;
            p.push_back({x, cy + std::max(Half(x), 0.0f)});
        }
        return p;
    }
};

// The submarine's, as the game's: its plans in a frame under the title bar, notes and a wheel below them, the danger
// word and a gauge at the foot, two rules down the right
Image Berth(const Scene& m, const Side& side) {
    float t = Hour(m.time);
    Screen s(kPenW, kPenH);
    PenGround(s, side);
    Light lit = side.lit, pale = side.pale;
    Cover(s, {16, 6, 244, 30}, 2, lit, 0.95f);
    Printed(s, Ru("ПРИЧАЛ").c_str(), 28, 18, 15, 1.7f, side.dark, 3);  // berth
    Lines(s, {{{20, 32}, {20, 208}}, {{20, 32}, {484, 32}}, {{20, 208}, {490, 208}}}, 1.7f, lit);
    Line(s, 484, 0, 484, 256, 1.2f, lit * 0.85f);
    Line(s, 492, 0, 492, 256, 1.9f, lit);
    Disc(s, 36, 74, 2, lit * 0.6f, 3);
    Disc(s, 32, 130, 2, lit * 0.6f, 3);

    // the boat's plans: its hull, its bulkheads and decks, its sail and what is on it, its planes
    Hull hull{54, 468, 95, 24};
    std::vector<Pt> outline = hull.Outline();
    Area around{hull.x0 - 3, hull.cy - hull.half - 3, hull.x1 + 3, hull.cy + hull.half + 3};
    float scan = 30 + std::fmod(t * 60, 520.0f);  // a light that runs along the plans
    s.Add(around, lit, [&](float x, float y) {
        float in = ToPolygon(x, y, outline.data(), outline.size()), d = (x - scan) / 18;
        return Edge(std::fabs(in) - 0.9f) + (in < 0 ? 0.10f * std::exp(-d * d) : 0.0f);
    });
    for (float x : {92.0f, 152.0f, 240.0f, 328.0f, 424.0f}) Line(s, x, hull.cy - hull.Half(x) + 1, x, hull.cy + hull.Half(x) - 1, 0.7f, lit * 0.7f);
    Lines(s, {{{92, 84}, {152, 84}}, {{164, 104}, {440, 104}}, {{70, 112}, {460, 112}}}, 0.6f, lit * 0.55f);
    Lines(s, {{{96, 74}, {126, 92}}, {{126, 92}, {150, 92}}, {{246, 104}, {296, 84}}, {{296, 84}, {312, 84}}}, 0.6f, lit * 0.6f);
    for (float x : {168.0f, 176.0f, 244.0f, 252.0f, 368.0f, 376.0f, 384.0f}) Line(s, x, 86, x, 100, 0.6f, lit * 0.6f);
    Area sail{328, 34, 376, 71};
    Cover(s, sail, 1, side.dark, 0.6f);
    Frame(s, sail, 1, 0.9f, lit);
    Lines(s, {{{328, 48}, {376, 48}}, {{360, 34}, {376, 44}}}, 0.7f, lit * 0.8f);
    for (float x : {344.0f, 352.0f, 360.0f}) Line(s, x, 52, x, 68, 0.6f, lit * 0.7f);
    float scope = 2 + 4 * Ease(0.5f + 0.5f * std::sin(t * 0.4f));
    Line(s, 196, 71, 196, 60 - scope, 0.8f, pale * 0.85f);
    Line(s, 186, 64 - scope, 206, 64 - scope, 0.8f, pale * 0.85f);
    Lines(s, {{{440, 112}, {454, 122}}, {{454, 122}, {440, 122}}, {{430, 116}, {448, 116}}}, 0.7f, lit * 0.8f);

    // notes on it, and the helm's wheel, turning a little
    Writing(s, {76, 146, 176, 166}, 6.5f, 41, 1, lit * 0.6f);
    Writing(s, {76, 174, 176, 190}, 6.5f, 57, 1, lit * 0.6f);
    constexpr float kWx = 362, kWy = 164;
    float helm = 0.5f * std::sin(t * 0.3f);
    Arc(s, kWx, kWy, 34, 0, kTurn, 1.4f, lit);
    std::vector<Segment> spokes;
    for (int i = 0; i < 4; i++) {
        float a = helm + float(i) * kPi / 4;
        spokes.push_back({{kWx - std::cos(a) * 40, kWy - std::sin(a) * 40}, {kWx + std::cos(a) * 40, kWy + std::sin(a) * 40}});
    }
    Lines(s, spokes, 0.9f, lit * 0.9f);
    Disc(s, kWx, kWy, 5, pale * 0.9f, 6);
    Lines(s, {{{312, kWy}, {326, kWy}}, {{398, kWy}, {414, kWy}}, {{414, kWy}, {414, kWy + 8}}}, 0.8f, lit * 0.85f);

    // at the foot: danger, blinking, and a gauge of how much the pen holds
    bool on = std::fmod(m.time, 1.2) < 0.8;
    Type(s, Ru("ОПАСНОСТЬ"), 56, 233, 18, 1.9f, on ? pale : lit * 0.55f);  // danger
    Lines(s, {{{210, 228}, {210, 242}}, {{210, 242}, {396, 242}}, {{396, 242}, {396, 228}}}, 0.9f, lit * 0.85f);
    float level = 0.55f + 0.3f * std::sin(t * 0.25f);
    Box(s, {216, 232, 216 + 174 * level, 238}, 1, lit * 0.45f);
    return Finish(s, m.time, 5, {}, kPenW, kPenH);
}

// a warship from its side, bow at the left, as the game's has it: its hull, its decks, its bridge and mast, its guns
const std::vector<Pt>& Warship() {
    static const std::vector<Pt> ship = {
        {0, -6}, {14, -6}, {15, -9}, {19, -9}, {19, -7}, {26, -7}, {27, -11}, {33, -11}, {34, -16}, {41, -16}, {42, -21},
        {45, -21}, {45, -34}, {46.5f, -34}, {46.5f, -27}, {50, -27}, {50, -25}, {46.5f, -25}, {46.5f, -21}, {50, -21},
        {51, -16}, {58, -16}, {59, -12}, {64, -12}, {65, -17}, {69, -17}, {70, -12}, {78, -12}, {79, -9}, {84, -9},
        {85, -12}, {88, -12}, {88, -9}, {100, -9}, {99, -4}, {95, 0}, {8, 0}};
    return ship;
}

// covers what is under it with a colour, where it is: its left at x, its waterline at y, size its length and tall its
// height for that length
void Ship(Screen& s, float x, float y, float size, float tall, Light c) {
    std::vector<Pt> p;
    for (const Pt& q : Warship()) p.push_back({x + q.x * size / 100, y + q.y * tall / 100});
    for (int py = std::max(0, int(y - tall * 0.36f)); py < std::min(s.h, int(y + 3)); py++) {
        for (int px = std::max(0, int(x - 2)); px < std::min(s.w, int(x + size + 3)); px++) {
            float k = Edge(ToPolygon(float(px) + 0.5f, float(py) + 0.5f, p.data(), p.size()));
            Light& l = s.px[size_t(py) * s.w + px];
            l = Mix(l, c, k);
        }
    }
}

// The sonar's, as the game's: a title bar, the ship it follows on a lit plate and its numbers at the right, a rule
// across the foot through the bearing's scale
Image Sonar(const Scene& m, const Side& side) {
    float t = Hour(m.time);
    Screen s(kPenW, kPenH);
    PenGround(s, side);
    Light lit = side.lit, pale = side.pale;
    Cover(s, {0, 10, 178, 28}, 2, lit, 0.95f);
    Printed(s, Ru("ГИДРОЛОКАТОР").c_str(), 34, 19, 11, 1.2f, side.dark, 0);  // sonar

    // the one it follows, riding the swell
    constexpr Area kPlate{34, 48, 292, 158};
    Cover(s, kPlate, 3, lit, 0.92f);
    Cover(s, {38, 134, 288, 154}, 2, side.dark, 0.18f);
    Ship(s, 54, 128 + 1.2f * std::sin(t * 0.9f), 212, 150, side.dark);
    Frame(s, kPlate, 3, 0.8f, pale * 0.6f);

    // its numbers
    struct Contact {
        float r, a, drift;
    };
    constexpr Contact kHeard{88, -0.9f, 0.010f};
    float a = kHeard.a + kHeard.drift * t;
    int bearing = int(std::lround(Wrap(a + kPi / 2) / kTurn * 360)) % 360;
    float range = (kHeard.r + 4 * std::sin(t * 0.1f)) / 25;
    char line[32];
    std::snprintf(line, sizeof(line), "%s %03d", Ru("ПЕЛ").c_str(), bearing);  // bearing
    Type(s, line, 316, 55, 12, 1.1f, pale);
    std::snprintf(line, sizeof(line), "%s %.1f", Ru("ДИСТ").c_str(), range);  // range
    Type(s, line, 316, 74, 12, 1.1f, pale);
    std::snprintf(line, sizeof(line), "%s %02d", Ru("СКОР").c_str(), 12 + int(3 * std::sin(t * 0.07f)));  // speed
    Type(s, line, 316, 93, 12, 1.1f, pale);
    std::snprintf(line, sizeof(line), "%s %03d", Ru("КУРС").c_str(), (bearing + 180) % 360);  // course
    Type(s, line, 316, 152, 10, 0.9f, lit * 0.8f);

    // the rule, and the bearing's scale with what it hears now on it
    Cover(s, {0, 212, 512, 216}, 1, lit, 0.55f);
    Line(s, 0, 219, 512, 219, 0.6f, lit * 0.45f);
    constexpr Area kScale{312, 194, 456, 236};
    Cover(s, kScale, 1, side.dark, 0.5f);
    Frame(s, kScale, 1, 0.9f, lit);
    for (int i = 0; i < 9; i++) {
        float x = 324 + 15 * float(i), half = i % 2 ? 6 : 11;
        Line(s, x, 215 - half, x, 215 + half, 0.7f, lit * 0.8f);
    }
    float at = 324 + 120 * Clamp(float(bearing) / 360);
    Line(s, at, 198, at, 232, 1.0f, pale);
    Disc(s, at, 215, 2.5f, pale, 4);
    return Finish(s, m.time, 5, {}, kPenW, kPenH);
}

}  // namespace

Image PhoenixBerth(const Scene& m) { return Berth(m, kPhoenixSide); }
Image Mi6Berth(const Scene& m) { return Berth(m, kMi6Side); }
Image PhoenixSonar(const Scene& m) { return Sonar(m, kPhoenixSide); }
Image Mi6Sonar(const Scene& m) { return Sonar(m, kMi6Side); }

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
