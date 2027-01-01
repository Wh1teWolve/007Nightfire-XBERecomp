#include "common/bomb_shop_ui.h"

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <mutex>

#include <imgui.h>

#include "common/overlay_keys.h"
#include "common/ui_atlas.h"

namespace bomb_shop_ui {
namespace {

using Clock = std::chrono::steady_clock;

constexpr ImU32 kWhite = IM_COL32(250, 248, 240, 255), kGold = IM_COL32(236, 196, 92, 255);
constexpr ImU32 kSand = IM_COL32(232, 186, 120, 255), kGrey = IM_COL32(112, 108, 104, 255), kRed = IM_COL32(178, 74, 58, 255);
constexpr ImU32 kLate = IM_COL32(222, 92, 70, 255), kBronze = IM_COL32(168, 132, 70, 255);
constexpr float kStale = 0.5f;  // seconds without a word from the game

constexpr float kX0 = 150, kY0 = 128, kX1 = 1770, kY1 = 1012, kGap = 14, kCardsTop = kY0 + 126, kCardsHigh = 484, kPitch = 98;
constexpr float kLine = kCardsTop + 5 * kPitch + kGap, kEquippedTop = kLine + 46, kEquippedHigh = 118;

std::mutex g_lock;
std::vector<View> g_views;
Clock::time_point g_said;

struct Pen {
    ImDrawList* list;
    float u, ox, oy;
    ImVec2 At(float x, float y) const { return {ox + x * u, oy + y * u}; }
    void Fill(const Box& b, ImU32 colour, float round) const { list->AddRectFilled(At(b.x, b.y), At(b.x + b.wide, b.y + b.high), colour, round * u); }
    void Rim(const Box& b, ImU32 colour, float round, float line) const {
        list->AddRect(At(b.x, b.y), At(b.x + b.wide, b.y + b.high), colour, round * u, 0, (std::max)(1.0f, line * u));
    }
    void Line(float x0, float y, float x1, ImU32 colour, float line) const { list->AddLine(At(x0, y), At(x1, y), colour, (std::max)(1.0f, line * u)); }
    static ImFont* FontOf(const std::string& text) {
        const bool plain = std::ranges::all_of(text, [](char c) { return c >= ' ' && c <= '~'; });
        return ui::Font(plain ? ui::Letters::Large : ui::Letters::Body);
    }
    static float Wide(float size, const std::string& text) { return FontOf(text)->CalcTextSizeA(size, FLT_MAX, 0, text.c_str()).x; }
    // align -1 from x on, 0 about it, 1 up to it; smaller where it would be wider than most
    float Text(float x, float y, float size, ImU32 colour, const std::string& text, int align = -1, float most = 0) const {
        if (text.empty()) return 0;
        float wide = Wide(size, text);
        if (most > 0 && wide > most) size *= (std::max)(most / wide, 0.6f), wide = Wide(size, text);
        const float left = align < 0 ? x : align > 0 ? x - wide : x - wide / 2;
        ImVec2 at = At(left, y - size / 2);
        at = {std::round(at.x), std::round(at.y)};
        const float shadow = (std::max)(1.0f, 2 * u);
        ImFont* font = FontOf(text);
        list->AddText(font, size * u, {at.x + shadow, at.y + shadow}, IM_COL32(0, 0, 0, 190), text.c_str());
        list->AddText(font, size * u, at, colour, text.c_str());
        return wide;
    }
    // seconds in a ring that empties, clockwise from the top
    void Clock(float x, float y, float r, float share, ImU32 colour, const std::string& seconds) const {
        constexpr float kTop = -1.5707963f, kTurn = 6.2831853f;
        const float line = (std::max)(2.0f, 5 * u);
        list->AddCircle(At(x, y), r * u, IM_COL32(74, 70, 64, 255), 64, line);
        if (share > 0.004f) {
            list->PathArcTo(At(x, y), r * u, kTop + kTurn * (1 - (std::min)(share, 1.0f)), kTop + kTurn, 64);
            list->PathStroke(colour, 0, line);
        }
        ImFont* font = FontOf(seconds);
        const ImVec2 at = ui::Centred(font, 32 * u, seconds.c_str(), At(x, y));
        const float shadow = (std::max)(1.0f, 2 * u);
        list->AddText(font, 32 * u, {at.x + shadow, at.y + shadow}, IM_COL32(0, 0, 0, 190), seconds.c_str());
        list->AddText(font, 32 * u, at, colour, seconds.c_str());
    }
    void Icon(float cx, float cy, float high, const wheel::Item& item, ImU32 colour) const {
        const ImVec2 at = At(cx, cy);
        wheel::DrawItemIcon(list, std::round(at.x - wheel::IconWidth(high * u) / 2), at.y, high * u, item, colour);
    }
};

void DrawWare(const Pen& pen, const View& v, const Box& b, const Ware& w, bool chosen, bool large) {
    pen.Fill(b, w.owned ? chosen ? IM_COL32(176, 142, 66, 190) : IM_COL32(92, 72, 30, 225) : chosen ? IM_COL32(225, 225, 225, 120) : IM_COL32(34, 33, 32, 200), 6);
    if (w.owned) pen.Rim(b, kGold, 6, 3);  // theirs already: not to be bought again
    if (chosen) pen.Fill({b.x, b.y, 6, b.high}, IM_COL32(250, 250, 250, 255), 0);
    const bool lit = w.can || w.owned;
    const ImU32 name = lit ? IM_COL32(255, 255, 255, 255) : chosen ? IM_COL32(206, 202, 196, 255) : kGrey;
    const std::string price = w.owned ? v.owned_text : w.price ? [&] {
        std::string s = std::to_string(w.price);
        if (s.size() > 3) s.insert(s.size() - 3, ",");
        return s;
    }() : v.free_text;
    const ImU32 cost = w.owned ? IM_COL32(255, 232, 160, 255) : !w.price ? kGold : chosen && lit ? IM_COL32(255, 222, 130, 255) : lit ? kGold : chosen ? IM_COL32(255, 132, 108, 255) : kRed;
    const float size = large ? 24 : 21;
    const float cost_wide = Pen::Wide(size, price);
    if (large) {
        pen.Icon(b.x + b.wide / 2, b.y + 32, 50, w.item, name);
        pen.Text(b.x + 14, b.y + 75, 23, name, w.item.name, -1, b.wide - cost_wide - 36);
        pen.Text(b.x + b.wide - 12, b.y + 75, size, cost, price, 1);
        return;
    }
    const float y = b.y + b.high / 2;
    pen.Icon(b.x + 48, y, 36, w.item, name);
    pen.Text(b.x + 90, y, 21, name, w.item.name, -1, b.wide - cost_wide - 90 - 22);
    pen.Text(b.x + b.wide - 12, y, size, cost, price, 1);
}

void DrawView(const View& v) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float wide = (v.right - v.left) * display.x, high = (v.bottom - v.top) * display.y, u = (std::min)(wide / kWide, high / kHigh);
    const Pen pen{ImGui::GetForegroundDrawList(), u, v.left * display.x + (wide - kWide * u) / 2, v.top * display.y + (high - kHigh * u) / 2};
    pen.Fill({kX0, kY0, kX1 - kX0, kY1 - kY0}, IM_COL32(12, 12, 13, 205), 10);
    pen.Text(kX0 + 34, kY0 + 42, 40, kWhite, v.title);
    pen.Clock((kX0 + kX1) / 2, kY0 + 40, 30, v.share, v.late ? kLate : kGold, v.seconds);
    pen.Text(kX1 - 34, kY0 + 42, 44, kGold, v.credits, 1);
    pen.Line(kX0 + 30, kY0 + 78, kX1 - 30, IM_COL32(170, 168, 160, 255), 2);
    for (size_t c = 0; c < v.columns.size(); c++) {
        const Column& column = v.columns[c];
        const Box first = WareBox(v.columns.size(), c, column.wares.size(), 0);
        pen.Text(first.x + 2, kY0 + 104, 24, kSand, column.title, -1, first.wide);
        for (size_t r = 0; r < column.wares.size(); r++)
            DrawWare(pen, v, WareBox(v.columns.size(), c, column.wares.size(), r), column.wares[r], c == v.column && r == v.row, column.wares.size() <= kLargeWares);
    }
    const float line = kLine, top = kEquippedTop, tall = kEquippedHigh, legend = top + tall + 42;
    const bool swaps = v.swap >= 0;
    if (swaps) {  // only the new gun's card and the two to choose from stay lit
        pen.Fill({kX0 + 20, kY0 + 84, kX1 - kX0 - 40, line - kY0 - 88}, IM_COL32(12, 12, 13, 190), 0);
        if (v.column < v.columns.size() && v.row < v.columns[v.column].wares.size()) {
            const Column& column = v.columns[v.column];
            DrawWare(pen, v, WareBox(v.columns.size(), v.column, column.wares.size(), v.row), column.wares[v.row], true, column.wares.size() <= kLargeWares);
        }
    }
    pen.Line(kX0 + 30, line, kX1 - 30, IM_COL32(90, 88, 84, 255), 1);
    pen.Text(kX0 + 32, line + 26, swaps ? 28.0f : 24.0f, swaps ? kWhite : kSand, v.equipped_title);
    if (!v.note.empty()) pen.Text(kX1 - 34, line + 26, 24, kLate, v.note, 1);
    for (size_t i = 0; i < v.equipped.size(); i++) {
        const Box b = EquippedBox(v.equipped.size(), i);
        const float each = b.wide;
        const bool chosen = swaps && int(i) == v.swap, dim = swaps && (i >= v.back.size() || v.back[i].empty());
        pen.Fill(b, chosen ? IM_COL32(225, 225, 225, 120) : IM_COL32(46, 42, 36, 225), 6);
        pen.Rim(b, chosen ? kGold : dim ? IM_COL32(70, 62, 48, 255) : kBronze, 6, chosen ? 4.0f : 2.0f);
        pen.Icon(b.x + b.wide / 2, b.y + 50, (std::min)(56.0f, (each - 16) / 2), v.equipped[i], dim ? kGrey : IM_COL32(255, 255, 255, 255));
        pen.Text(b.x + b.wide / 2, b.y + 98, 21, dim ? kGrey : IM_COL32(255, 250, 236, 255), v.equipped[i].name, 0, each - 14);
        if (swaps && !dim) pen.Text(b.x + b.wide - 10, b.y + 18, 21, chosen ? IM_COL32(255, 222, 130, 255) : kGold, v.back[i], 1);
    }
    const ImVec2 at = pen.At(kX0 + 34, legend);
    overlay_keys::Legend(pen.list, v.keys, v.pad, at.x, at.y, 30 * u);
}

}  // namespace

// The first column, the equipment, is narrower than the others and as far from them as from the menu's edge.
Box WareBox(size_t columns, size_t column, size_t count, size_t row) {
    constexpr float kFirst = 0.85f, kEdge = 30, kApart = kEdge - kGap;
    const float n = float((std::max)(columns, size_t(2))), other = (kX1 - kX0 - 2 * kEdge - kGap * (n - 1) - kApart) / (n - 1 + kFirst);
    const float wide = column ? other : other * kFirst, left = column ? other * kFirst + kApart + kGap + float(column - 1) * (other + kGap) : 0;
    const float pitch = count <= kLargeWares ? kPitch : (kCardsHigh + 6) / float(count);
    return {kX0 + kEdge + left, kCardsTop + float(row) * pitch, wide, pitch - 6};
}

Box EquippedBox(size_t count, size_t i) {
    const float n = float((std::max)(count, size_t(1))), wide = (std::min)(236.0f, (kX1 - kX0 - 60 - kGap * (n - 1)) / n);
    return {kX0 + 30 + float(i) * (wide + kGap), kEquippedTop, wide, kEquippedHigh};
}

void FromDisplay(const View& v, float x, float y, float& px, float& py) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float wide = (v.right - v.left) * display.x, high = (v.bottom - v.top) * display.y, u = (std::min)(wide / kWide, high / kHigh);
    if (!(u > 0)) return;
    px = (x * display.x - v.left * display.x - (wide - kWide * u) / 2) / u;
    py = (y * display.y - v.top * display.y - (high - kHigh * u) / 2) / u;
}

void Show(std::vector<View> views) {
    if (!views.empty()) ui::Want();
    std::lock_guard lock(g_lock);
    g_views = std::move(views);
    g_said = Clock::now();
}

bool Open() {
    std::lock_guard lock(g_lock);
    return !g_views.empty() && std::chrono::duration<float>(Clock::now() - g_said).count() < kStale;
}

void Draw() {
    std::vector<View> views;
    {
        std::lock_guard lock(g_lock);
        if (std::chrono::duration<float>(Clock::now() - g_said).count() < kStale) views = g_views;
    }
    if (views.empty() || !ui::Ready()) return;
    for (const View& v : views) DrawView(v);
}

}  // namespace bomb_shop_ui
