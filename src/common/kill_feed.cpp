#include "common/kill_feed.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <deque>
#include <mutex>
#include <utility>

#include <imgui.h>

#include "common/loadouts_ui.h"
#include "common/scoreboard.h"
#include "common/ui_atlas.h"

namespace killfeed {
namespace {

using Clock = std::chrono::steady_clock;
using ui::Letters;

constexpr size_t kMostLines = 5;
constexpr float kShown = 6, kFades = 0.8f, kAppears = 0.15f;  // seconds
// on a display 1080 high, for a view of its whole height
constexpr float kRowHigh = 34, kRowGap = 4, kPadSide = 10, kGap = 9, kIconHigh = 26, kCorner = 4;
constexpr ImU32 kBack = IM_COL32(16, 14, 12, 150);
constexpr ImU32 kSoft = IM_COL32(220, 212, 198, 255);
constexpr ImU32 kHeadshot = IM_COL32(226, 62, 72, 255);
constexpr float kMarkHigh = 18;  // the headshot's crosshair

struct Kept {
    Line line;
    Clock::time_point when;
};
std::mutex g_lock;
std::deque<Kept> g_lines;
std::vector<View> g_views;

ImU32 Faded(ImU32 colour, float by) {
    auto alpha = ImU32(float(colour >> IM_COL32_A_SHIFT & 0xFF) * std::clamp(by, 0.0f, 1.0f));
    return (colour & ~IM_COL32_A_MASK) | alpha << IM_COL32_A_SHIFT;
}

// the game's colours are red, green, blue, alpha from the top
ImU32 FromGame(uint32_t colour) {
    return IM_COL32(colour >> 24 & 0xFF, colour >> 16 & 0xFF, colour >> 8 & 0xFF, 255);
}

struct Piece {
    enum Kind { Words, Icon, Mark } kind;
    std::string text;
    ImU32 colour = 0;
    const wheel::Item* item = nullptr;
};

void DrawLine(ImDrawList* list, const Line& line, const View& view, float y, float scale, float fade) {
    float unit = ui::Unit() * scale, icon = kIconHigh * unit;
    std::vector<Piece> pieces;
    if (!line.by.empty()) pieces.push_back({Piece::Words, line.by, FromGame(line.by_colour)});
    if (!line.text.empty()) {
        pieces.push_back({Piece::Words, line.text, kSoft});
    } else {
        if (!line.weapon.name.empty()) pieces.push_back({Piece::Icon, {}, 0, &line.weapon});
        else if (!line.by.empty()) pieces.push_back({Piece::Words, "-", kSoft});
        if (line.headshot) pieces.push_back({Piece::Mark, {}, kHeadshot});
        pieces.push_back({Piece::Words, line.victim, FromGame(line.victim_colour)});
    }
    float letters = ui::Size(Letters::Small), size = scale;  // the letters scale with the view
    auto width = [&](const Piece& p) {
        if (p.kind == Piece::Mark) return kMarkHigh * unit;
        return p.kind == Piece::Icon ? wheel::IconWidth(icon) : ui::Width(Letters::Small, p.text) * size;
    };
    float wide = kPadSide * unit * 2;
    for (size_t i = 0; i < pieces.size(); i++) wide += width(pieces[i]) + (i ? kGap * unit : 0);
    ImVec2 display = ImGui::GetIO().DisplaySize;
    float corner = view.x * display.x, high = kRowHigh * unit;
    float left = std::round(view.right_side ? corner - wide : corner), top = std::round(y);
    list->AddRectFilled({left, top}, {left + wide, top + high}, Faded(kBack, fade), kCorner * unit);
    float x = left + kPadSide * unit, middle = top + high / 2;
    ImFont* font = ui::Font(Letters::Small);
    for (const Piece& p : pieces) {
        if (p.kind == Piece::Mark) {
            // a ring with four ticks across it, as a sight's
            float r = kMarkHigh * unit / 2, cx = x + r, line_wide = std::max(1.5f, 2 * unit);
            ImU32 c = Faded(p.colour, fade);
            list->AddCircle({cx, middle}, r * 0.62f, c, 20, line_wide);
            for (int i = 0; i < 4; i++) {
                float dx = i == 0 ? -1.f : i == 1 ? 1.f : 0.f, dy = i == 2 ? -1.f : i == 3 ? 1.f : 0.f;
                list->AddLine({cx + dx * r * 0.3f, middle + dy * r * 0.3f}, {cx + dx * r, middle + dy * r}, c, line_wide);
            }
        } else if (p.kind == Piece::Icon) {
            wheel::DrawItemIcon(list, x, middle, icon, *p.item, Faded(kSoft, fade));
        } else if (size == 1.0f || !font) {
            ui::Text(list, Letters::Small, x, middle, Faded(p.colour, fade), p.text, ui::Side::Left, 1);
        } else {
            float at = letters * size;
            list->AddText(font, at, {x + 1, middle - at / 2 + 1}, Faded(IM_COL32(0, 0, 0, 200), fade), p.text.c_str());
            list->AddText(font, at, {x, middle - at / 2}, Faded(p.colour, fade), p.text.c_str());
        }
        x += width(p) + kGap * unit;
    }
}

}  // namespace

void Add(Line line) {
    std::lock_guard lock(g_lock);
    g_lines.push_back({std::move(line), Clock::now()});
    while (g_lines.size() > kMostLines) g_lines.pop_front();
}

void SetViews(std::vector<View> views) {
    if (!views.empty()) ui::Want();
    std::lock_guard lock(g_lock);
    g_views = std::move(views);
}

void Clear() {
    std::lock_guard lock(g_lock);
    g_lines.clear();
}

void Draw() {
    std::deque<Kept> lines;
    std::vector<View> views;
    {
        std::lock_guard lock(g_lock);
        auto now = Clock::now();
        while (!g_lines.empty() && std::chrono::duration<float>(now - g_lines.front().when).count() > kShown) g_lines.pop_front();
        lines = g_lines;
        views = g_views;
    }
    // a loadout list takes the place under the score while it is open
    if (lines.empty() || views.empty() || !ui::Ready() || scoreboard::OverPlay() || loadouts_ui::ListOpen()) return;
    ImDrawList* list = ImGui::GetForegroundDrawList();
    ImVec2 display = ImGui::GetIO().DisplaySize;
    auto now = Clock::now();
    for (const View& view : views) {
        // a view of half the screen's height has its lines smaller, less than by half
        float scale = std::clamp(0.4f + 0.6f * (view.bottom - view.top), 0.6f, 1.0f), unit = ui::Unit() * scale;
        list->PushClipRect({view.left * display.x, view.top * display.y}, {view.right * display.x, view.bottom * display.y}, true);
        float y = view.y * display.y;
        for (const Kept& kept : lines) {
            float age = std::chrono::duration<float>(now - kept.when).count();
            float fade = std::min({1.0f, age / kAppears, (kShown - age) / kFades});
            DrawLine(list, kept.line, view, y, scale, fade);
            y += (kRowHigh + kRowGap) * unit;
        }
        list->PopClipRect();
    }
}

}  // namespace killfeed
