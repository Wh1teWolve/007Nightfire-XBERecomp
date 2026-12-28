#include "common/loadouts_ui.h"

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <mutex>
#include <string>

#include <imgui.h>

#include "common/overlay_keys.h"
#include "common/ui_atlas.h"

namespace loadouts_ui {
namespace {

using Clock = std::chrono::steady_clock;
using ui::Letters;

constexpr float kMenuWide = 640, kMenuHigh = 480;
constexpr float kShownSeconds = 0.04f;  // gone when not shown again in this long, and in 3 drawn frames

// the menus' boxes (src/game/panel_art.cpp): dark golden brown, lighter at the top, a bronze rim
constexpr ImU32 kBoxTop = IM_COL32(74, 42, 19, 242), kBoxFoot = IM_COL32(43, 23, 10, 242);
constexpr ImU32 kLitTop = IM_COL32(114, 66, 30, 245), kLitFoot = IM_COL32(78, 42, 16, 245);
constexpr ImU32 kRim = IM_COL32(168, 102, 43, 255);
constexpr ImU32 kWhite = IM_COL32(255, 250, 235, 255);
constexpr ImU32 kLight = IM_COL32(255, 226, 170, 255);
constexpr ImU32 kSand = IM_COL32(232, 186, 120, 255);
constexpr ImU32 kDim = IM_COL32(196, 140, 80, 255);
constexpr ImU32 kGold = IM_COL32(255, 205, 90, 255);
constexpr ImU32 kShade = IM_COL32(0, 0, 0, 150);

// the list in a match: near black rows, the chosen one light
constexpr ImU32 kRow = IM_COL32(20, 20, 20, 200), kChosenRow = IM_COL32(225, 225, 225, 100);  // the chosen one 60% clear
constexpr ImU32 kAccent = IM_COL32(245, 245, 245, 255);


std::mutex g_lock;
Page g_page;
bool g_page_shown = false;
uint64_t g_draws = 0, g_page_draw = 0;  // frames drawn, and the one the page was last shown before
Clock::time_point g_page_at;
std::vector<View> g_views;
bool g_list_open = false;

ImU32 Faded(ImU32 colour, float by) {
    auto alpha = ImU32(float(colour >> IM_COL32_A_SHIFT & 0xFF) * by);
    return (colour & ~IM_COL32_A_MASK) | alpha << IM_COL32_A_SHIFT;
}

void Text(ImDrawList* list, float x, float y, float size, ImU32 colour, const std::string& text, int align = 0) {
    if (text.empty()) return;
    bool plain = std::all_of(text.begin(), text.end(), [](char c) { return c >= ' ' && c <= '~'; });
    ImFont* font = ui::Font(plain ? Letters::Large : Letters::Body);
    float wide = font->CalcTextSizeA(size, FLT_MAX, 0, text.c_str()).x;
    float left = align < 0 ? x : align > 0 ? x - wide : x - wide / 2;
    ImVec2 at{std::round(left), std::round(y - size / 2)};
    float shadow = std::max(1.0f, size / 12);
    list->AddText(font, size, {at.x + shadow, at.y + shadow}, IM_COL32(0, 0, 0, (colour >> IM_COL32_A_SHIFT & 0xFF) * 3 / 4),
                  text.c_str());
    list->AddText(font, size, at, colour, text.c_str());
}

float TextWide(float size, const std::string& text) {
    return ui::Font(Letters::Large)->CalcTextSizeA(size, FLT_MAX, 0, text.c_str()).x;
}

// a box as the menus' others, lit when chosen, with a white rim then
void Card(ImDrawList* list, ImVec2 a, ImVec2 b, float round, bool lit, float scale, ImU32 rim = kRim) {
    ImU32 top = lit ? kLitTop : kBoxTop, foot = lit ? kLitFoot : kBoxFoot;
    // the rounded corners in the top colour, the gradient between them
    list->AddRectFilled(a, b, foot, round);
    list->AddRectFilledMultiColor({a.x, a.y + round}, {b.x, b.y - round}, top, top, foot, foot);
    list->AddRectFilled({a.x + round, a.y}, {b.x - round, a.y + round}, top);
    list->AddRect(a, b, lit ? kWhite : rim, round, 0, std::max(1.0f, (lit ? 1.6f : 1.0f) * scale));
}

void Icon(ImDrawList* list, float cx, float cy, float high, const wheel::Item& item, ImU32 colour) {
    if (item.name.empty() || (item.record == 0 && item.pc_gun < 0)) return;  // a name alone: Random's
    float wide = wheel::IconWidth(high);
    wheel::DrawItemIcon(list, std::round(cx - wide / 2), cy, high, item, colour);
}

constexpr float kArrowRoom = 8;  // a card's arrow at each side, as the mouse's click steps it there
void Arrow(ImDrawList* list, float x, float y, float size, int side, ImU32 colour) {
    list->AddTriangleFilled({x + side * size, y}, {x - side * size * 0.8f, y - size * 1.4f}, {x - side * size * 0.8f, y + size * 1.4f}, colour);
}

// a small padlock, its body's top middle at x, y
void Lock(ImDrawList* list, float x, float y, float s, ImU32 colour) {
    float w = 3.2f * s, h = 2.6f * s, r = 1.7f * s, line = std::max(1.0f, 0.75f * s);
    list->PathArcTo({x, y}, r, 3.14159265f, 2 * 3.14159265f, 10);
    list->PathStroke(colour, 0, line);
    list->AddRectFilled({x - w / 2 - line / 2, y}, {x + w / 2 + line / 2, y + h}, colour, 0.6f * s);
}

// keys as the menus' legends draw them, on a dark box of the menus' from x on; the width they take
constexpr float kKeysHigh = 11;  // menu units
float KeysWide(float s, const std::vector<std::pair<std::string, std::string>>& keys, bool pad) {
    return overlay_keys::LegendWidth(keys, pad, kKeysHigh * s) + 8 * s;
}

void Keys(ImDrawList* list, float x, float y, float s, const std::vector<std::pair<std::string, std::string>>& keys, bool pad) {
    list->AddRectFilled({x, y - 8 * s}, {x + KeysWide(s, keys, pad), y + 8 * s}, kBoxFoot, 3 * s);
    overlay_keys::Legend(list, keys, pad, x + 4 * s, y, kKeysHigh * s);
}

void Heading(ImDrawList* list, float x, float y, float right, float s, const std::string& title) {
    float size = 10 * s;
    Text(list, x, y, size, kGold, title, -1);
    float from = x + TextWide(size, title) + 6 * s;
    list->AddLine({from, std::round(y)}, {right, std::round(y)}, Faded(kGold, 0.6f), std::max(1.0f, 0.7f * s));
}

void DrawPage(const Page& p) {
    ImDrawList* list = ImGui::GetForegroundDrawList();
    ImVec2 display = ImGui::GetIO().DisplaySize;
    float s = display.y / kMenuHigh, origin = (display.x - kMenuWide * s) / 2;
    auto X = [&](float u) { return std::round(origin + (p.x + u) * s); };
    auto Y = [&](float u) { return std::round((p.y + u) * s); };
    if (p.editing) {
        // the loadout's two weapons, large, each in a card
        float wide = (p.right - p.left - 30) / 2;
        for (int i = 0; i < 2; i++) {
            float l = p.left + 10 + float(i) * (wide + 10);
            ImVec2 a{X(l), Y(p.edit_top)}, b{X(l + wide), Y(p.edit_top + p.edit_high)};
            bool lit = p.edit_focus == i;
            Card(list, a, b, 5 * s, lit, s);
            float cx = (a.x + b.x) / 2;
            if (p.edit[i].name.empty() || (i == 1 && p.edit[i].record == 0 && p.edit[i].pc_gun < 0)) {
                list->AddLine({cx - 14 * s, Y(p.edit_top + p.edit_high * 0.42f)}, {cx + 14 * s, Y(p.edit_top + p.edit_high * 0.42f)}, kDim, 2 * s);
                Text(list, cx, Y(p.edit_top + p.edit_high - 14), 13 * s, kSand, p.none_text);
            } else {
                Icon(list, cx, Y(p.edit_top + p.edit_high * 0.42f), 50 * s, p.edit[i], lit ? kWhite : kLight);
                Text(list, cx, Y(p.edit_top + p.edit_high - 14), 13 * s, lit ? kWhite : kSand, p.edit[i].name);
            }
        }
        return;
    }
    if (p.locked) {
        Heading(list, X(p.left), Y(p.map_heading), X(p.right), s, p.locked_heading);
        float l = p.left + 70, r = p.right - 70;
        ImVec2 a{X(l), Y(p.locked_top)}, b{X(r), Y(p.locked_top + p.locked_high)};
        Card(list, a, b, 4 * s, false, s, kGold);
        float mid = (a.x + b.x) / 2;
        Text(list, mid, Y(p.locked_top + 18), 15 * s, kWhite, p.locked_title);
        // the line, broken in two where it is too wide
        float room = b.x - a.x - 24 * s, size = 10 * s;
        std::string first = p.locked_text, second;
        while (TextWide(size, first) > room) {
            size_t space = first.rfind(' ');
            if (space == std::string::npos) break;
            second = first.substr(space + 1) + (second.empty() ? "" : " " + second);
            first.resize(space);
        }
        Text(list, mid, Y(p.locked_top + (second.empty() ? 42 : 38)), size, kLight, first);
        Text(list, mid, Y(p.locked_top + 51), size, kLight, second);
        return;
    }
    float map_right = X(p.right);
    if (!p.map_keys.empty()) {
        map_right -= KeysWide(s, p.map_keys, p.keys_pad) + 6 * s;
        Keys(list, map_right + 6 * s, Y(p.map_heading), s, p.map_keys, p.keys_pad);
    }
    Heading(list, X(p.left), Y(p.map_heading), map_right, s, p.map_title);
    Heading(list, X(p.left), Y(p.loadouts_heading), X(p.right), s, p.loadouts_title);
    // the set's weapons
    size_t n = p.cards.size();
    if (n) {
        float gap = p.card_gap, wide = p.card_wide;
        for (size_t i = 0; i < n; i++) {
            float l = p.left + float(i) * (wide + gap);
            ImVec2 a{X(l), Y(p.cards_top)}, b{X(l + wide), Y(p.cards_top + p.cards_high)};
            bool lit = int(i) == p.card_focus;
            bool held = i == 0 && p.start_locked;  // the loadout's
            Card(list, a, b, 3 * s, lit, s, held ? Faded(kRim, 0.55f) : kRim);
            float cx = (a.x + b.x) / 2;
            ImU32 colour = lit ? kWhite : held ? kDim : kLight;
            if (p.cards[i].name.empty()) {
                Text(list, cx, Y(p.cards_top + p.cards_high / 2), 9 * s, kDim, p.none_text);
            } else if (p.cards[i].record == 0 && p.cards[i].pc_gun < 0) {
                Text(list, cx, Y(p.cards_top + p.cards_high / 2), 16 * s, kDim, p.cards[i].name);
            } else {
                Icon(list, cx, Y(p.cards_top + p.cards_high * 0.40f), 17 * s, p.cards[i], colour);
                // a long name smaller, to fit the card between its arrows' room; cut at the smallest
                float size = 8 * s, room = b.x - a.x - 2 * kArrowRoom * s;
                std::string name = p.cards[i].name;
                float wide = TextWide(size, name);
                if (wide > room) size = (std::max)(5.5f * s, size * room / wide);
                if (TextWide(size, name) > room) {
                    while (name.size() > 1 && TextWide(size, name + "...") > room) name.pop_back();
                    name += "...";
                }
                Text(list, cx, Y(p.cards_top + p.cards_high - 7), size, colour, name);
            }
            if (i == 0) Text(list, a.x + 3 * s, Y(p.cards_top + 5), 6 * s, held ? Faded(kGold, 0.8f) : kGold, p.start_text, -1);
            if (held) Lock(list, b.x - 5 * s, Y(p.cards_top + 3.5f), s, Faded(kGold, 0.8f));
            // left and right change the open one; the mouse's arrows on the one it is over
            bool arrows = (lit && p.card_open) || int(i) == p.card_hovered;
            if (arrows) {  // plain, inside the card's edges where a click steps it (weapon_sets.cpp PointAtLoadouts)
                for (int side : {-1, 1}) {
                    float ex = side < 0 ? a.x + kArrowRoom / 2 * s : b.x - kArrowRoom / 2 * s;
                    Arrow(list, ex, Y(p.cards_top + p.cards_high * 0.40f), 3 * s, side, lit ? kWhite : kGold);
                }
            }
        }
    }
    // the loadouts
    float y = p.bars_top;
    for (size_t i = 0; i < p.loadouts.size(); i++, y += p.bar_pitch) {
        const Loadout& l = p.loadouts[i];
        bool lit = int(i) == p.bar_focus;
        ImVec2 a{X(p.left - 4), Y(y)}, b{X(p.bars_right), Y(y + p.bar_high)};
        Card(list, a, b, 3 * s, lit, s);
        float mid = (a.y + b.y) / 2, size = 10 * s;
        ImU32 colour = lit ? kWhite : p.dim ? kSand : kLight;
        Text(list, X(p.left + 4), mid, size, kGold, std::to_string(i + 1), -1);
        Icon(list, X(p.left + 26), mid, 10 * s, l.first, colour);
        Text(list, X(p.left + 44), mid, size, colour, l.first.name, -1);
        Text(list, X(p.left + 160), mid, size, kDim, "+");
        if (l.second.name.empty()) {
            Text(list, X(p.left + 174), mid, size, kDim, p.none_text, -1);
        } else {
            Icon(list, X(p.left + 186), mid, 10 * s, l.second, colour);
            Text(list, X(p.left + 204), mid, size, colour, l.second.name, -1);
        }
        if (i == 0 && p.first_from_set) Text(list, X(p.bars_right - 5), mid, 6.5f * s, kDim, p.from_set_text, 1);
        if (lit && !p.bar_keys.empty()) Keys(list, X(p.bars_right + 8), mid, s, p.bar_keys, p.keys_pad);
    }
    if (p.add) {
        float wide = TextWide(10 * s, "+  " + p.add_text) / s + 18;
        ImVec2 a{X(p.left - 4), Y(y)}, b{X(p.left - 4 + wide), Y(y + p.bar_high)};
        Card(list, a, b, 3 * s, p.add_focus, s, kGold);
        Text(list, X(p.left + 4), (a.y + b.y) / 2, 10 * s, p.add_focus ? kWhite : kGold, "+  " + p.add_text, -1);
    }
}

// one player's view: the line with its key under the middle, and the list at the top left
void DrawView(ImDrawList* list, const View& v) {
    ImVec2 display = ImGui::GetIO().DisplaySize;
    float u = ui::Unit() * std::clamp(1.1f * (v.bottom - v.top), 0.7f, 1.0f);  // smaller in a split view
    list->PushClipRect({v.left * display.x, v.top * display.y}, {v.right * display.x, v.bottom * display.y}, true);
    if (v.prompt > 0 && !v.open) {
        // small, low in the view: a hint, not a banner
        float p = ui::Unit() * 1.8f;  // as the HUD's own words, which keep their size in a split view
        float cx = (v.left + v.right) / 2 * display.x, cy = (v.top + 0.8f * (v.bottom - v.top)) * display.y;
        overlay_keys::Keys keys = {{v.key, v.change_text}};
        float high = 19 * p, whole = overlay_keys::LegendWidth(keys, v.pad, high), left = cx - whole / 2;
        list->AddRectFilled({left - 7 * p, cy - 13 * p}, {left + whole + 7 * p, cy + 17 * p}, kShade, 4 * p);
        overlay_keys::Legend(list, keys, v.pad, left, cy, high);
        float bar_l = left, bar_r = left + whole, bar_y = cy + 12 * p;
        list->AddRectFilled({bar_l, bar_y}, {bar_r, bar_y + 2 * p}, IM_COL32(255, 255, 255, 60));
        list->AddRectFilled({bar_l, bar_y}, {bar_l + (bar_r - bar_l) * std::clamp(v.prompt, 0.0f, 1.0f), bar_y + 2 * p}, IM_COL32(255, 255, 255, 220));
    }
    if (v.open && !v.loadouts.empty()) {
        u *= 1.265f;  // larger than the rest of the overlay, to be read at a glance
        // smaller again when its rows would run past the view's foot: the title, the rows and the line of keys
        float whole = 28 + float(v.loadouts.size()) * 54 + 34, room = v.bottom * display.y - v.y * display.y - 4;
        if (whole * u > room) u = (std::max)(room / whole, 0.5f * ui::Unit());
        float x = v.x * display.x, y = v.y * display.y, wide = 380 * u, row = 50 * u, gap = 4 * u;  // snug round the guns
        Text(list, x, y, 24 * u, kWhite, v.title, -1);
        list->AddLine({x, y + 17 * u}, {x + wide, y + 17 * u}, IM_COL32(255, 255, 255, 160), std::max(1.0f, 2 * u));
        float top = y + 28 * u;
        for (size_t i = 0; i < v.loadouts.size(); i++, top += row + gap) {
            bool chosen = int(i) == v.chosen;
            list->AddRectFilled({x, top}, {x + wide, top + row}, chosen ? kChosenRow : kRow, 5 * u, ImDrawFlags_RoundCornersRight);
            if (chosen) list->AddRectFilled({x, top}, {x + 6 * u, top + row}, kAccent);
            const wheel::Item* both[] = {&v.loadouts[i].first, &v.loadouts[i].second};
            for (int j = 0; j < 2; j++) {
                float cx = x + wide * (j ? 0.73f : 0.27f), room = wide * 0.44f;
                if (both[j]->name.empty()) {
                    Text(list, cx, top + row / 2, 22 * u, kSand, "-");
                    continue;
                }
                Icon(list, cx, top + 18 * u, 28 * u, *both[j], kWhite);
                std::string name = both[j]->name;
                if (TextWide(20 * u, name) > room) {
                    while (name.size() > 1 && TextWide(20 * u, name + "...") > room) name.pop_back();
                    name += "...";
                }
                Text(list, cx, top + row - 11 * u, 20 * u, kWhite, name);
            }
        }
        overlay_keys::Legend(list, v.keys, v.pad, x, top + 16 * u, 24 * u);  // as the menus' legends
    }
    list->PopClipRect();
}

}  // namespace

void ShowPage(Page page) {
    ui::Want();
    std::lock_guard lock(g_lock);
    g_page = std::move(page);
    g_page_shown = true;
    g_page_draw = g_draws;
    g_page_at = Clock::now();
}

void HidePage() {
    std::lock_guard lock(g_lock);
    g_page_shown = false;
}


void ShowViews(std::vector<View> views) {
    if (!views.empty()) ui::Want();
    std::lock_guard lock(g_lock);
    g_list_open = std::any_of(views.begin(), views.end(), [](const View& v) { return v.open; });
    g_views = std::move(views);
}

bool ListOpen() {
    std::lock_guard lock(g_lock);
    return g_list_open;
}

void Draw() {
    Page page;
    bool shown;
    std::vector<View> views;
    {
        std::lock_guard lock(g_lock);
        // gone once its page is not updated for a few drawn frames and a moment: the game's frames and the drawn ones
        // need not take turns, so not the first one missed, which flickered
        g_draws++;
        bool stale = g_draws - g_page_draw > 3 && Clock::now() - g_page_at > std::chrono::duration<double>(kShownSeconds);
        shown = g_page_shown && !stale;
        if (shown) page = g_page;
        views = g_views;
    }
    if (!ui::Ready()) return;
    if (shown) DrawPage(page);
    ImDrawList* list = ImGui::GetForegroundDrawList();
    for (const View& v : views) DrawView(list, v);
}

}  // namespace loadouts_ui
