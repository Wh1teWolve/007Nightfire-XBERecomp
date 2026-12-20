#include "game/match_clock.h"

#include <string>

#include "game/hud_marks.h"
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
            size_t colon = shown.find(':');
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
