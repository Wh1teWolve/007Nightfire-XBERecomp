// The game cuts both parts of the bar, what is left and the whole behind it, out of the sheet of its rounds, where a column
// of red and one of blue run down into black. The place, the level and which of the two it is are read from those items;
// the whole's item then stands for all of the new bar.
#include "game/energy_bar.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <string>
#include <unordered_map>

#include "common/options.h"
#include "common/save_keep.h"
#include "game/ammo_rounds.h"
#include "game/hud_marks.h"
#include "game/sharp_hud.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kSlotItems = 0x08, kSlotItemCount = 0x18;
constexpr uint32_t kLeft = 5, kWhole = 6;  // the panel's items
// 2D item
constexpr uint32_t kItemH = 0x2E, kItemU = 0x30, kItemUw = 0x34, kItemLayer = 0x38;
constexpr uint8_t kHidden = 0xFF;
constexpr int kColumns = 55, kBlue = 60;  // texels: where the two columns start, each read one wide

struct Energy {
    float level = 0;  // of 1
    bool blue = false;
};
std::mutex g_lock;
std::unordered_map<uint32_t, Energy> g_bars;  // by the whole's item
save::Keep g_keep{g_bars};

// the colours from the top of the whole bar to its foot, full at half as a sprite's are. The game's end in black, which
// hides a low level.
struct Stop {
    float at, r, g, b;
};
constexpr Stop kRedStops[] = {{0, 118, 48, 46}, {0.45f, 98, 24, 22}, {1, 56, 7, 8}};
constexpr Stop kBlueStops[] = {{0, 20, 113, 114}, {0.45f, 3, 75, 89}, {1, 0, 31, 56}};

uint32_t ColourAt(const Stop (&stops)[3], float at) {
    const Stop& from = at < stops[1].at ? stops[0] : stops[1];
    const Stop& to = at < stops[1].at ? stops[1] : stops[2];
    float t = std::clamp((at - from.at) / (to.at - from.at), 0.0f, 1.0f);
    auto part = [t](float a, float b) { return uint32_t(std::lround(std::lerp(a, b, t))); };
    return part(from.r, to.r) << 16 | part(from.g, to.g) << 8 | part(from.b, to.b);
}

}  // namespace

void game::MarkEnergyBar(uint32_t slot) {
    if (!slot || G<uint16_t>(slot + kSlotItemCount) <= kWhole) return;  // two players' panels have none
    uint32_t items = R32(slot + kSlotItems);
    uint32_t left = items ? R32(items + kLeft * 4) : 0, whole = items ? R32(items + kWhole * 4) : 0;
    if (!left || !whole) return;
    int column = G<int16_t>(whole + kItemU), high = G<int16_t>(whole + kItemH);
    bool bar = Opt().ammo_counter && G<int16_t>(whole + kItemUw) == 1 && column >= kColumns && high > 0 &&
               G<uint8_t>(whole + kItemLayer) != kHidden;
    if (!bar) {
        if (SharpItem(whole) != Sharp::EnergyBar) return;
        ForgetSharp(whole);
        ForgetSharp(left);
        return;
    }
    {
        std::lock_guard<std::mutex> lock(g_lock);
        g_bars[whole] = {std::clamp(float(G<int16_t>(left + kItemH)) / float(high), 0.0f, 1.0f), column >= kBlue};
    }
    MarkSharp(whole, Sharp::EnergyBar);
    MarkSharp(left, Sharp::Hidden);
}

bool game::DrawEnergyBar(X86Context& ctx, const SharpSprite& s) {
    Energy energy;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        auto it = g_bars.find(s.item);
        if (it == g_bars.end()) return false;
        energy = it->second;
    }
    return PaintEnergyBar(ctx, s.item, R32(hud::kViews), {s.x + s.w, s.y + s.h, s.h}, energy.level, energy.blue);
}

bool game::PaintEnergyBar(X86Context& ctx, uint32_t like, uint32_t view, const ColumnPlace& place, float share, bool blue) {
    // units of the 640x480 frame
    constexpr float kWide = 10, kApart = 2, kLong = 5, kShort = 2.6f, kLine = 0.45f, kTextApart = 1.5f;
    constexpr int kMarks = 20, kEach = 5, kSteps = 48;
    constexpr float kDark = 0.45f, kSoft = 0.16f, kShadow = 0.3f, kFull = 0.96f, kLongShows = 0.95f, kShortShows = 0.6f;
    constexpr uint32_t kBlack = 0x060606, kWhite = 0x7B7C7D;
    if (!view) return false;
    hud::Painter p(ctx, like, view, kWhite);
    if (!p.Ready()) return false;
    p.UseMarks();
    Screen screen = HudScreen();
    float k = screen.h / hud::kFrameHeight;  // pixels a unit
    auto px = [k](float units) { return std::max(1.0f, std::round(units * k)); };
    float right = std::round(place.right * screen.w / hud::kFrameWidth);
    float foot = std::round(place.foot * k), high = std::round(place.high * k), top = foot - high;
    // pixels of the screen
    auto box = [&](float x0, float y0, float x1, float y1, uint32_t colour, float alpha) {
        if (x1 <= x0 || y1 <= y0) return;
        p.Colour(colour);
        p.Bar(p.X(x0 * hud::kFrameWidth / screen.w), p.X(x1 * hud::kFrameWidth / screen.w), p.Y(y0 / k),
              (y1 - y0) / p.Unit(), alpha);
    };
    float left = right - px(kWide), edge = px(0.6f);
    box(left - edge, top - edge, right + edge, foot + edge, kBlack, kSoft);
    box(left, top, right, foot, kBlack, kDark);

    // steps too small to see, in place on the whole bar: it shows its darker end as it runs low
    float level = foot - std::round(high * share);
    if (share > 0) level = std::min(level, foot - 1);
    for (int i = 0; i < kSteps; i++) {
        float y0 = top + std::round(high * float(i) / kSteps), y1 = top + std::round(high * float(i + 1) / kSteps);
        uint32_t colour = ColourAt(blue ? kBlueStops : kRedStops, (float(i) + 0.5f) / kSteps);
        box(left, std::max(y0, level), right, y1, colour, kFull);
    }

    float line = px(kLine), ruler = left - px(kApart);
    for (int i = 0; i <= kMarks; i++) {
        bool is_long = i % kEach == 0;
        float y = std::round(foot - high * float(i) / kMarks - line / 2), x = ruler - px(is_long ? kLong : kShort);
        box(x - 1, y - 1, ruler + 1, y + line + 1, kBlack, is_long ? kShadow : kShadow * kShortShows);
        box(x, y, ruler, y + line, kWhite, is_long ? kLongShows : kShortShows);
    }
    p.Colour(kWhite);
    float text = p.X((ruler - px(kLong) - px(kTextApart)) * hud::kFrameWidth / screen.w);
    for (int percent : {0, 50, 100}) {
        float y = p.Y((foot - high * float(percent) / 100) / k) - p.Small() / 2;
        p.Text(std::to_string(percent), text, y, 1);
    }
    return true;
}
