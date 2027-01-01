#include "game/match_clock.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <string>

#include "game/bomb_mode.h"
#include "game/hud_marks.h"
#include "game/round_modes.h"
#include "game/sharp_hud.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMultiplayer = 0x260018, kClock = 0x2637D8;
constexpr uint32_t kItemText = 0x18, kItemY = 0x26, kItemLayer = 0x38;
constexpr uint8_t kHidden = 0xFF;
constexpr uint32_t kColour = 0x7D6D59;  // that of the ammo and the firing mode beside it (0x180FBC)
constexpr float kAlpha = 0.9f;
constexpr float kGameHigh = 17;  // the game's numbers, on the frame, up from the item's place

// The last 40 seconds, a planted bomb's: the numbers turn red as two lines open from their middle and run off to the sides, then a short
// line on each side of them beats with the seconds, harder in the last ten.
constexpr int kLast = 40, kHardest = 10;
constexpr uint32_t kRed = 0x7F2118;

struct Watch {
    using Clock = std::chrono::steady_clock;
    int shown = -1;  // seconds
    bool last = false;
    Clock::time_point began, beat;

    static float Since(Clock::time_point at) { return std::chrono::duration<float>(Clock::now() - at).count(); }
    // a clock that counts up, of a match with no limit, never gets there
    void See(const std::string& text, size_t colon) {
        const int now = colon == std::string::npos ? -1 : std::atoi(text.c_str()) * 60 + std::atoi(text.c_str() + colon + 1);
        if (now == shown) return;
        // or it is set to a planted bomb's time, which may be more than there was
        const bool falls = now >= 0 && (now < shown || (now > shown + 1 && shown >= 0 && game::BombDefusal() && game::BombPlanted()));
        if (now > kLast || now < 0 || now > shown) last = false;
        if (falls && now <= kLast && !last) last = true, began = Clock::now();
        shown = now, beat = Clock::now();
    }
};
Watch g_watch;

float Out(float k) {  // fast, then slower
    k = 1 - std::clamp(k, 0.0f, 1.0f);
    return 1 - k * k * k;
}
uint32_t Blend(uint32_t a, uint32_t b, float k) {
    uint32_t out = 0;
    for (int shift = 0; shift < 24; shift += 8)
        out |= uint32_t(std::lround(std::lerp(float(a >> shift & 0xFF), float(b >> shift & 0xFF), k))) << shift;
    return out;
}

void Lines(game::hud::Painter& p, float middle, float y) {
    constexpr float kThick = 0.0056f, kWide = 0.30f, kFrom = 0.155f;
    const float t = Watch::Since(g_watch.began), high = p.Capital() * 1.3f;
    constexpr float kOpens = 0.30f, kLeaves = 0.28f, kGone = 0.75f;
    p.Colour(kRed);
    if (t < kGone) {
        const float outer = kWide * Out(t / kOpens), inner = kWide * Out((t - kLeaves) / (kGone - kLeaves));
        p.Bar(middle - outer, middle + outer, y - high, 2 * high, 0.30f * (1 - Out(t / (kGone * 0.8f))));
        for (float side : {-high, high}) {
            p.Bar(middle - outer, middle - inner, y + side - kThick / 2, kThick, kAlpha);
            p.Bar(middle + inner, middle + outer, y + side - kThick / 2, kThick, kAlpha);
        }
    }
    const float shows = Out((t - kLeaves) / 0.3f);
    if (shows <= 0) return;
    const bool hard = g_watch.shown <= kHardest;
    const float beat = 1 - Out(Watch::Since(g_watch.beat) / 0.6f), away = kFrom + 0.012f * beat;
    const float length = 0.030f + (hard ? 0.070f : 0.040f) * beat, alpha = (0.45f + 0.5f * beat) * shows;
    p.Bar(middle - away - length, middle - away, y - kThick / 2, kThick, alpha);
    p.Bar(middle + away, middle + away + length, y - kThick / 2, kThick, alpha);
}

}  // namespace

uint32_t game::MatchClockItem() {
    uint32_t item = R32(kMultiplayer) ? R32(kClock) : 0;
    if (item && SharpItem(item) != Sharp::Hidden) MarkSharp(item, Sharp::Hidden);  // the game's own letters
    return item;
}

void game::DrawMatchClock(X86Context& ctx, uint32_t view, float x) {
    uint32_t item = MatchClockItem(), text = item ? R32(item + kItemText) : 0;
    if (!text || !view || G<uint8_t>(item + kItemLayer) == kHidden) return;
    constexpr size_t kMost = 12;
    std::string shown;
    for (size_t i = 0; i < kMost && G<char>(text + i); i++) shown += G<char>(text + i);
    uint32_t like = shown.empty() ? 0 : hud::AnyTexture();
    if (!like) return;
    X86Context before = ctx;
    {
        hud::Painter p(ctx, like, view, kColour);
        if (p.Ready()) {
            // the larger letters are about 80% of the game's; the colon stands closer to its numbers
            p.LargeLetters();
            p.UseMarks();
            float top = p.Y(G<int16_t>(item + kItemY) - kGameHigh / 2) - p.Capital() / 2, middle = p.X(x);
            const size_t colon = shown.find(':');
            g_watch.See(shown, colon);
            if (g_watch.last) {
                Lines(p, middle, top + p.Capital() / 2);
                p.Colour(Blend(kColour, kRed, Out(Watch::Since(g_watch.began) / 0.4f)));
            }
            if (colon == std::string::npos) {
                p.Text(shown, middle, top, 0, false, kAlpha);
            } else {
                float gap = p.Capital() * 0.95f * 0.4f;
                p.Text(shown.substr(0, colon), middle - gap, top, 1, false, kAlpha);
                p.Text(":", middle, top, 0, false, kAlpha);
                p.Text(shown.substr(colon + 1), middle + gap, top, -1, false, kAlpha);
            }
        }
    }
    EndSharp();
    ctx = before;
}
