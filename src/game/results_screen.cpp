// The end of mission screen (page 0x40000036) comes on piece by piece: the medal settles into its place and a glint of
// light crosses it once, the lines under it come up in turn and the score counts up to what it is. It is the game's own
// page and pictures throughout; only its sprites are changed on their way to the queue.
#include "game/results_screen.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>

#include "common/guest_call.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using Clock = std::chrono::steady_clock;
using kernel::G;
using kernel::R32;

constexpr uint32_t kLevel = 0x1F658C, kMenusLevel = 0x07000048;
constexpr uint32_t kRecord = 0x25F1D0;  // player 1's menus
constexpr uint32_t kRecordPage = 0x1BC, kPageId = 0x18;
constexpr uint32_t kResults = 0x40000036;

constexpr uint32_t kSprite = 0xE6790;  // cdecl (x, y, w, h, u, v, uw, vh, colour)
constexpr uint32_t kBlend = 0xE5060, kFlush = 0xE6030, kBlendNow = 0x2C6F90;
constexpr uint32_t kOver = 0, kAdd = 1;

// seconds from the page's first frame
constexpr float kMedalTakes = 0.45f;
constexpr float kGlintFrom = 0.5f, kGlintTakes = 0.75f;
constexpr float kLinesFrom = 0.35f, kLineStep = 0.16f, kLineTakes = 0.3f;
constexpr float kCountFrom = 0.85f, kCountTakes = 0.9f;
constexpr float kEnd = 2;

// the page on the 640x480 frame
constexpr float kLinesTop = 260, kLinesBottom = 380, kLineHigh = 31.5f;
constexpr float kScoreTop = 337, kScoreBottom = 354, kScoreLeft = 318;

struct Sprite {
    float x, y, w, h, u, v, uw, vh;
    uint32_t colour;
};

// the digits on the sheet of the menus' letters, in its first row
struct Digit {
    float u, w;
};
constexpr Digit kDigits[] = {{123, 10}, {134, 9}, {144, 10}, {155, 9}, {165, 11}, {177, 10}, {188, 10}, {199, 9}, {209, 10}, {220, 10}};
constexpr float kComma = 98;

float g_age = -1;  // below 0: the page has not come since the last mission
Clock::time_point g_last;
bool g_own = false;  // a sprite queued from here

// the score as the page has it, read from its letters: they are drawn five times, four of them for the dark edge
std::string g_pass, g_score;
float g_pass_x = 0;

float Smooth(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}
float Settle(float t) {
    t = 1 - std::clamp(t, 0.0f, 1.0f);
    return 1 - t * t * t;
}

void Fade(uint32_t& colour, float by) {
    colour = (colour & 0xFFFFFF) | uint32_t(std::lround(float(colour >> 24) * by)) << 24;
}

bool OnResults() {
    if (R32(kLevel) != kMenusLevel) {
        g_age = -1;
        return false;
    }
    uint32_t page = R32(kRecord + kRecordPage);
    if (!page || R32(page + kPageId) != kResults) {
        if (g_age >= 0) g_age = kEnd;  // it stays as it was for who comes back to it from the statistics
        return false;
    }
    Clock::time_point now = Clock::now();
    if (g_age < 0) {
        g_age = 0;
        g_score.clear(), g_pass.clear();
    } else {
        g_age += std::min(std::chrono::duration<float>(now - g_last).count(), 0.05f);
    }
    g_last = now;
    return g_age < kEnd;
}

void Queue(X86Context& ctx, const Sprite& s) {
    g_own = true;
    kernel::CallGuest(ctx, kSprite, {game::Bits(s.x), game::Bits(s.y), game::Bits(s.w), game::Bits(s.h), game::Bits(s.u), game::Bits(s.v), game::Bits(s.uw), game::Bits(s.vh), s.colour});
    g_own = false;
}

// a slanted band of light over the medal: its own picture added to itself, in small pieces
void DrawGlint(X86Context& ctx, const Sprite& medal, float t) {
    constexpr int kRows = 48, kStrips = 24;
    constexpr float kWide = 0.17f, kSlant = 0.22f, kBright = 0.55f;
    uint32_t blend = R32(kBlendNow);
    kernel::CallGuest(ctx, kFlush, {});
    kernel::CallGuest(ctx, kBlend, {kAdd});
    int queued = 0;
    for (int row = 0; row < kRows; row++) {
        float top = float(row) / kRows;
        float middle = -kWide + (1 + kSlant + 2 * kWide) * t - kSlant * top;
        for (int i = 0; i < kStrips; i++) {
            float from = middle + (float(i) / kStrips * 2 - 1) * kWide, to = from + 2 * kWide / kStrips;
            float off = (float(i) + 0.5f) / kStrips * 2 - 1;
            from = std::max(from, 0.0f), to = std::min(to, 1.0f);
            if (to <= from) continue;
            Sprite s = medal;
            s.x += from * medal.w, s.w *= to - from;
            s.u += from * medal.uw, s.uw *= to - from;
            s.y += top * medal.h, s.h /= kRows;
            s.v += top * medal.vh, s.vh /= kRows;
            Fade(s.colour, kBright * Smooth(1 - std::fabs(off)));
            Queue(ctx, s);
            constexpr int kMost = 64;
            if (++queued % kMost == 0) kernel::CallGuest(ctx, kFlush, {});
        }
    }
    kernel::CallGuest(ctx, kFlush, {});
    kernel::CallGuest(ctx, kBlend, {blend});
}

int DigitAt(const Sprite& s) {
    if (s.v != 0) return -1;
    for (int i = 0; i < int(std::size(kDigits)); i++) {
        if (s.u == kDigits[i].u) return i;
    }
    return -1;
}

// a digit of the score, or a comma, as the count has it; the places before its first digit stay empty
void Count(Sprite& s) {
    int digit = DigitAt(s);
    bool comma = s.v == 0 && s.u == kComma;
    if (digit < 0 && !comma) return;
    if (s.x <= g_pass_x) {
        if (!g_pass.empty()) g_score = g_pass;
        g_pass.clear();
    }
    g_pass_x = s.x;
    if (digit >= 0) g_pass += char('0' + digit);
    if (g_score.empty() || g_pass.empty() || g_pass.size() > g_score.size()) return;
    float done = Settle((g_age - kCountFrom) / kCountTakes);
    std::string now = std::to_string(std::llround(std::stod(g_score) * double(done)));
    size_t empty = g_score.size() - std::min(now.size(), g_score.size()), place = g_pass.size() - 1;
    if (place < empty) return Fade(s.colour, 0);
    if (comma) return;
    const Digit& d = kDigits[now[place - empty] - '0'];
    s.x += (s.w - d.w) / 2;
    s.u = d.u, s.w = s.uw = d.w;
}

}  // namespace

bool game::AnimateResults(X86Context& ctx) {
    if (g_own || !OnResults()) return false;
    Sprite& s = G<Sprite>(ctx.esp + 4);
    constexpr float kMedalWide = 300, kMedalTop = 60, kMedalLow = 120, kMedalHigh = 250;
    if (s.w > kMedalWide && s.w < 600 && s.h < kMedalHigh && s.y > kMedalTop && s.y < kMedalLow) {
        constexpr float kLarger = 0.07f;
        float shown = Smooth(g_age / kMedalTakes), grown = kLarger * (1 - Settle(g_age / kMedalTakes));
        Sprite medal = s;
        medal.x -= s.w * grown / 2, medal.w += s.w * grown;
        medal.y -= s.h * grown / 2, medal.h += s.h * grown;
        Fade(medal.colour, shown);
        X86Context before = ctx;
        Queue(ctx, medal);
        float glint = (g_age - kGlintFrom) / kGlintTakes;
        if (glint > 0 && glint < 1) DrawGlint(ctx, medal, glint);
        ctx = before;
        kernel::Return(ctx, ctx.eax, 0);
        return true;
    }
    if (s.y < kLinesTop || s.y > kLinesBottom || s.h > kLineHigh) return false;
    float line = std::floor((s.y - kLinesTop) / kLineHigh);
    if (s.y >= kScoreTop && s.y <= kScoreBottom && s.x >= kScoreLeft) Count(s);
    Fade(s.colour, Smooth((g_age - kLinesFrom - line * kLineStep) / kLineTakes));
    return false;
}
