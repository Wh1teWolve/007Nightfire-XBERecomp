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
void Glass(Screen& s) {
    float cx = float(s.w) / 2, cy = float(s.h) / 2;
    for (int y = 0; y < s.h; y++) {
        for (int x = 0; x < s.w; x++) {
            float r = std::hypot((float(x) - cx) / cx, (float(y) - cy) / cy);
            float k = 0.135f * Clamp(1.15f - r * 0.75f);
            bool dot = x % 16 >= 7 && x % 16 < 9 && y % 16 >= 7 && y % 16 < 9;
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
        float scan = 0.91f + 0.09f * std::cos(float(y) * kTurn / 6);
        float near = Clamp(1 - std::fabs(float(y) - band) / 26);
        float gain = scan * (1 + 0.28f * near * near + 0.8f * flash);
        float off_y = std::fabs(float(y) + 0.5f - float(s.h) / 2) - half_h;
        for (int x = 0; x < s.w; x++) {
            float off_x = std::fabs(float(x) + 0.5f - float(s.w) / 2) - half_w;
            float seen = Edge(std::max(off_x, off_y));
            Light p = s.px[size_t(y) * s.w + x];
            if (open < 1) p = {p.r + kPale.r * (1 - open), p.g + kPale.g * (1 - open), p.b + kPale.b * (1 - open)};
            float lift = 0.012f * near * near;
            auto byte = [&](float v) { return uint32_t(std::lround(255 * Clamp(((v + lift) * gain) * seen + 0.008f))); };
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

// the grapple's hook, pointing up: two claws curl out and down from its tip, wider with spread
void Hook(Screen& s, float cx, float cy, float size, float spread, float half, Light c) {
    float tip = cy - size * 0.8f;
    std::vector<Segment> lines = {{{cx, tip}, {cx, cy + size}}};
    for (float side : {-1.0f, 1.0f}) {
        float wide = size * (0.62f + 0.2f * spread);
        Pt last{cx, tip};
        for (int i = 1; i <= 8; i++) {  // a quarter of an ellipse, and a little more
            float a = float(i) / 8 * 1.75f;
            Pt next{cx + side * wide * std::sin(a), tip + size * 0.85f * (1 - std::cos(a))};
            lines.push_back({last, next});
            last = next;
        }
        lines.push_back({last, {last.x - side * size * 0.24f, last.y - size * 0.22f}});  // its barb
    }
    lines.push_back({{cx - size * 0.2f, cy + size * 0.55f}, {cx + size * 0.2f, cy + size * 0.55f}});
    Lines(s, lines, half, c);
}

enum class Icon { Hook, Globe, Mail, Key, Chip };

// an icon in its cell; lit is the one in use
void Cell(Screen& s, const Moment& m, Icon icon, Area a, bool lit, float in) {
    float cx = (a.x0 + a.x1) / 2, cy = (a.y0 + a.y1) / 2, t = float(std::fmod(m.time, 3600.0));
    float pulse = 0.5f + 0.5f * std::sin(t * 2.6f);
    if (lit) Box(s, a, 5, kGold * ((0.16f + 0.10f * pulse) * in));
    Frame(s, a, 5, lit ? 1.4f : 0.8f, kGold * ((lit ? 1.0f : 0.45f) * in));
    Light c = (lit ? kPale : kGold * 0.8f) * in;
    switch (icon) {
        case Icon::Hook: Hook(s, cx, cy - 1, 14, pulse, 1.9f, c); break;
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

}  // namespace

Image Phone(const Moment& m) {
    Screen s(kSide, kSide);
    Glass(s);
    TopBar(s, m, false);
    constexpr float kX = 128, kY = 123, kR = 73;
    float in = Ease((m.on - 0.30f) / 0.55f), lock = Ease(m.lock), t = float(std::fmod(m.time, 3600.0));
    float fire = m.use >= 0 ? Clamp(m.use / 0.6f) : 0;
    Light rim = {kGold.r, kGold.g + 0.12f * lock, kGold.b + 0.18f * lock};
    // the beam a quarter wide, as the radar's, going round while it looks for a point
    float beam = t * 1.9f;
    s.Add({kX - kR, kY - kR, kX + kR, kY + kR}, kGold, [&](float x, float y) {
        float r = std::hypot(x - kX, y - kY);
        if (r > kR) return 0.0f;
        float behind = Wrap(beam - std::atan2(y - kY, x - kX)) / (kPi / 2);
        float sweep = behind < 1 ? 0.5f * (1 - behind) * (1 - behind) : 0;
        return in * ((1 - lock) * sweep + lock * 0.16f * (1 - r / kR));
    });
    Arc(s, kX, kY, kR, -kPi / 2, kTurn * in, 1.9f, rim);
    Arc(s, kX, kY, kR * 0.68f, kPi / 2, kTurn * in, 1.1f, rim * 0.6f);
    for (int i = 0; i < 24; i++) {  // ticks, turning slowly the other way
        float a = float(i) * kTurn / 24 - t * 0.12f, from = i % 6 ? kR - 5 : kR - 10;
        if (float(i) / 24 > in) break;
        Line(s, kX + std::cos(a) * from, kY + std::sin(a) * from, kX + std::cos(a) * (kR - 2), kY + std::sin(a) * (kR - 2), 0.8f,
             rim * (i % 6 ? 0.45f : 0.9f));
    }
    for (int i = 0; i < 3; i++) {  // echoes the beam lights as it goes by
        uint32_t round = uint32_t(std::floor((beam - float(i) * 2.1f) / kTurn));
        float a = float(i) * 2.1f, r = kR * (0.5f + 0.38f * Chance(round, uint32_t(i))), fade = 1 - Wrap(beam - a) / kTurn;
        Disc(s, kX + std::cos(a) * r, kY + std::sin(a) * r, 2.6f, kPale * (fade * fade * (1 - lock) * in));
    }
    // brackets that close on the point
    if (lock > 0) {
        float away = 56 - 16 * lock + 2 * std::sin(t * 6), arm = 12;
        std::vector<Segment> lines;
        for (float sx : {-1.0f, 1.0f}) {
            for (float sy : {-1.0f, 1.0f}) {
                Pt corner{kX + sx * away, kY + sy * away};
                lines.push_back({corner, {corner.x - sx * arm, corner.y}});
                lines.push_back({corner, {corner.x, corner.y - sy * arm}});
            }
        }
        Lines(s, lines, 2.5f, kPale * lock);
    }
    // the hook, which flies up its line when it is fired
    if (fire > 0) Line(s, kX, kY + 48, kX, kY - 30 * fire, 1.2f, kPale * 0.9f);
    Hook(s, kX, kY - 30 * fire, 27, lock * (0.7f + 0.3f * std::sin(t * 6)), 2.9f, kPale * in);
    Cells(s, m, {Icon::Hook, Icon::Globe, Icon::Mail});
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

Image DecryptorLid(const Moment& m) {
    // it starts: lines of code are typed one after the other and push the ones before them up, then the menu
    constexpr float kFirst = 0.25f, kStarts = 2.3f, kFades = 0.25f;  // seconds since it was taken out
    constexpr float kLine = 17, kTop = 16, kHeight = 9.5f, kLeft = 14;
    constexpr int kShown = 13;  // lines that fit
    constexpr float kEach = 0.082f;
    static constexpr const char* kCode[] = {
        "BOOT 0X7C00", "ROM CRC 9F3A41C2 OK", "RAM 512K OK", "LOAD KERNEL.SYS", "MAP 0XA000-0XBFFF", "IRQ 5 / DMA 3",
        "INIT RF.RX 433.92", "SYNC PLL ... LOCK", "MOUNT /KEYS", "KEYS 4096 READ", "SEED 7E11 D04B 92AC", "LOOP 256",
        "  R[I] = S[I] * 0X1F", "  R[I] = R[I] - K[I]", "NEXT", "AES.SBOX 256 OK", "TBL 00-3F OK", "TBL 40-7F OK",
        "TBL 80-FF OK", "SELFTEST 14/14", "EXEC MENU.BIN"};
    constexpr int kLines = int(std::size(kCode));
    const bool used = m.use >= 0 || m.done >= 0;
    Moment inside = m;
    inside.on = used ? 10.0f : m.on - kStarts + 0.3f;  // the glass is lit already
    if (used || m.on >= kStarts) return Decryptor(inside);
    Screen s(kSide, kSide);
    Glass(s);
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
    return Finish(s, m);
}

}  // namespace game::gadget_art
