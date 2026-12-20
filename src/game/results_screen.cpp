// The end of mission screen (page 0x40000036) comes on piece by piece: the medal's 007 slams down into its place from
// large, gives a little and settles, flashes where it lands and a glint of light crosses it, then shimmers now and then; the lines under it come up in turn and the score counts up to what it is. It is the game's own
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
constexpr float kSlamFrom = 0.1f, kSlamTakes = 0.25f, kSlamLarge = 1.9f;  // how much larger it comes from
constexpr float kLand = kSlamFrom + kSlamTakes, kGive = 0.06f, kGiveTakes = 0.35f;  // squashed by kGive, then settled
constexpr float kFlashTakes = 0.4f, kFlashGrows = 0.35f, kFlashBright = 0.75f;  // a copy of it added, growing, fading
constexpr float kGlintFrom = kLand + 0.15f, kGlintTakes = 0.7f, kGlintBright = 0.6f;
constexpr float kShimmerEvery = 3.5f, kShimmerTakes = 0.9f, kShimmerBright = 0.3f;
constexpr float kLinesFrom = kLand + 0.1f, kLineStep = 0.16f, kLineTakes = 0.3f;
constexpr float kCountFrom = kLand + 0.5f, kCountTakes = 0.9f;
constexpr float kEnd = 2;  // the lines and the count are done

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
bool g_here = false;  // the page is in front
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
    g_here = page && R32(page + kPageId) == kResults;
    if (!g_here) {
        if (g_age >= 0) g_age = std::max(g_age, kEnd);  // it stays as it was for who comes back to it from the statistics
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
    return true;
}

void Queue(X86Context& ctx, const Sprite& s) {
    g_own = true;
    kernel::CallGuest(ctx, kSprite, {game::Bits(s.x), game::Bits(s.y), game::Bits(s.w), game::Bits(s.h), game::Bits(s.u), game::Bits(s.v), game::Bits(s.uw), game::Bits(s.vh), s.colour});
    g_own = false;
}

// a slanted band of light over the medal: its own picture added to itself, in small pieces
void DrawGlint(X86Context& ctx, const Sprite& medal, float t, float kBright) {
    constexpr int kRows = 48, kStrips = 24;
    constexpr float kWide = 0.17f, kSlant = 0.22f;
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
        float t = g_age;
        // coming down: from large and faint, faster as it comes; then pressed a little flat where it lands, and back
        float scale = 1, wide = 1;
        if (t < kLand) {
            float u = std::clamp((t - kSlamFrom) / kSlamTakes, 0.0f, 1.0f);
            scale = kSlamLarge + (1 - kSlamLarge) * u * u;
        } else if (t < kLand + kGiveTakes) {
            float u = (t - kLand) / kGiveTakes;
            float give = kGive * std::exp(-4 * u) * std::cos(u * 9.5f);
            scale = 1 - give, wide = 1 + give * 0.6f;
        }
        auto sized = [&](float sw, float sh) {
            Sprite m = s;
            m.x = s.x + s.w * (1 - sw) / 2, m.w = s.w * sw;
            m.y = s.y + s.h * (1 - sh) / 2, m.h = s.h * sh;
            return m;
        };
        Sprite medal = sized(scale * wide, scale);
        Fade(medal.colour, t < kSlamFrom ? 0 : Smooth((t - kSlamFrom) / (kSlamTakes * 0.7f)));
        X86Context before = ctx;
        Queue(ctx, medal);
        // the flash where it lands: a copy of it added over it, growing and fading
        float flash = (t - kLand) / kFlashTakes;
        if (flash > 0 && flash < 1) {
            uint32_t blend = R32(kBlendNow);
            kernel::CallGuest(ctx, kFlush, {});
            kernel::CallGuest(ctx, kBlend, {kAdd});
            for (float grow : {kFlashGrows, kFlashGrows * 0.45f}) {
                Sprite ring = sized(1 + grow * Settle(flash), 1 + grow * Settle(flash));
                Fade(ring.colour, kFlashBright * (1 - flash) * (1 - flash));
                Queue(ctx, ring);
            }
            kernel::CallGuest(ctx, kFlush, {});
            kernel::CallGuest(ctx, kBlend, {blend});
        }
        float glint = (t - kGlintFrom) / kGlintTakes;
        if (glint > 0 && glint < 1) DrawGlint(ctx, medal, glint, kGlintBright);
        // and now and then a softer shimmer
        float since = t - kGlintFrom - kGlintTakes - 1.5f;
        if (since > 0) {
            float shimmer = std::fmod(since, kShimmerEvery) / kShimmerTakes;
            if (shimmer < 1) DrawGlint(ctx, medal, shimmer, kShimmerBright);
        }
        ctx = before;
        kernel::Return(ctx, ctx.eax, 0);
        return true;
    }
    if (g_age >= kEnd) return false;
    if (s.y < kLinesTop || s.y > kLinesBottom || s.h > kLineHigh) return false;
    float line = std::floor((s.y - kLinesTop) / kLineHigh);
    if (s.y >= kScoreTop && s.y <= kScoreBottom && s.x >= kScoreLeft) Count(s);
    Fade(s.colour, Smooth((g_age - kLinesFrom - line * kLineStep) / kLineTakes));
    return false;
}
