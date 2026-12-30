#include "common/bomb_ui.h"

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <mutex>
#include <optional>
#include <string>

#include <imgui.h>

#include "common/bomb_icons.h"
#include "common/overlay_keys.h"
#include "common/ui_atlas.h"
#include "common/weapon_wheel.h"

namespace bomb_ui {
namespace {

using ui::Letters;
using ui::Side;

constexpr ImU32 kBack = IM_COL32(16, 14, 12, 150), kWords = IM_COL32(226, 218, 204, 255), kGold = IM_COL32(236, 196, 92, 255);
constexpr ImU32 kRed = IM_COL32(222, 92, 70, 255), kBlue = IM_COL32(110, 160, 226, 255), kEmpty = IM_COL32(60, 54, 46, 220);
constexpr float kStale = 0.5f;  // seconds without a word from the game

std::mutex g_lock;
std::optional<Shown> g_shown;
std::chrono::steady_clock::time_point g_said;

// on a display 1080 high, less in a part of it
struct Pen {
    ImDrawList* list;
    float unit, left, top, right, bottom;
    float Middle() const { return (left + right) / 2; }
    void Box(float x, float y, float wide, float high, ImU32 colour) const {
        list->AddRectFilled({x - wide / 2, y - high / 2}, {x + wide / 2, y + high / 2}, colour, 4 * unit);
    }
};

// a site's, in the middle of its ring
void Letter(const Pen& pen, float x, float y, const std::string& letter) {
    ImFont* font = ui::Font(Letters::Body);
    const float size = ui::Size(Letters::Body);
    pen.list->AddText(font, size, ui::Centred(font, size, letter.c_str(), {x, y}), kGold, letter.c_str());
}

void DrawLabels(const Pen& pen, const View& v) {
    const float half = (pen.bottom - pen.top) / 2, x0 = pen.Middle(), y0 = (pen.top + pen.bottom) / 2;
    for (const Label& l : v.labels) {
        if (!l.seen) continue;
        float x = x0 + l.x * half, y = y0 - l.y * half;
        const float in = 30 * pen.unit;
        const bool within = x > pen.left + in && x < pen.right - in && y > pen.top + in && y < pen.bottom - in;
        if (!within && !l.site) continue;
        x = std::clamp(x, pen.left + in, pen.right - in), y = std::clamp(y, pen.top + in, pen.bottom - in);  // at the edge towards it
        if (l.site) {
            const float r = 21 * pen.unit;
            pen.list->AddCircleFilled({x, y}, r, IM_COL32(16, 14, 12, 200), 40);
            pen.list->AddCircle({x, y}, r, kGold, 40, 2.5f * pen.unit);
            Letter(pen, x, y, l.text);
        } else {
            const ImU32 colour = v.attacks ? kRed : kBlue;
            const float wide = ui::Width(Letters::Small, l.text) + 20 * pen.unit;
            pen.Box(x, y - 26 * pen.unit, wide, 28 * pen.unit, kBack);
            ui::Text(pen.list, Letters::Small, x, y - 26 * pen.unit, kWords, l.text, Side::Middle, 1);
            pen.list->AddCircleFilled({x, y}, 7 * pen.unit, colour, 24);
            pen.list->AddCircle({x, y}, 7 * pen.unit, IM_COL32(16, 14, 12, 230), 24, 2 * pen.unit);
        }
    }
}

// one line at the top: what to do, the rounds won and lost, and which this is; the shop, when open, is under it
void DrawChoosing(const Pen& pen, const View& v) {
    const float x = pen.Middle(), u = (std::min)((pen.right - pen.left) / 1920, (pen.bottom - pen.top) / 1080);
    const bool shop = v.shop;
    if (!shop) DrawLabels(pen, v);
    ImFont* font = ui::Font(Letters::Large);
    auto wide_of = [&](const std::string& s, float size) {
        ImFont* f = std::ranges::all_of(s, [](char c) { return c >= ' ' && c <= '~'; }) ? font : ui::Font(Letters::Body);
        return f->CalcTextSizeA(size, FLT_MAX, 0, s.c_str()).x;
    };
    auto text = [&](float at, float y, float size, ImU32 colour, const std::string& s, int align) {
        ImFont* f = std::ranges::all_of(s, [](char c) { return c >= ' ' && c <= '~'; }) ? font : ui::Font(Letters::Body);
        const float wide = f->CalcTextSizeA(size, FLT_MAX, 0, s.c_str()).x;
        const ImVec2 to{std::round(align < 0 ? at : align > 0 ? at - wide : at - wide / 2), std::round(y - size / 2)};
        pen.list->AddText(f, size, {to.x + 1.5f, to.y + 1.5f}, IM_COL32(0, 0, 0, 190), s.c_str());
        pen.list->AddText(f, size, to, colour, s.c_str());
        return wide;
    };
    const float top = pen.top + 40 * u, high = 56 * u, y = top + high / 2;
    const float side = std::max(wide_of(v.role, 28 * u), wide_of(v.title, 26 * u)), half = std::max(320 * u, side + 90 * u);
    pen.list->AddRectFilled({x - half, top}, {x + half, top + high}, IM_COL32(16, 14, 12, 215), 8 * u);
    text(x - half + 24 * u, y, 28 * u, v.attacks ? kRed : kBlue, v.role, -1);
    text(x, y, 36 * u, IM_COL32(250, 248, 240, 255), std::to_string(v.wins) + " : " + std::to_string(v.losses), 0);
    text(x + half - 24 * u, y, 26 * u, IM_COL32(190, 184, 172, 255), v.title, 1);
    if (shop) {
        if (!v.news.empty()) text(x, top + high + 16 * u, 26 * u, kGold, v.news, 0);
        return;
    }
    const float below = top + high + 44 * u, r = 28 * u;
    pen.list->AddCircleFilled({x, below}, r, kBack, 40);
    pen.list->PathArcTo({x, below}, r, -1.5707963f, -1.5707963f + 6.2831853f * std::clamp(v.share, 0.0f, 1.0f), 40);
    pen.list->PathStroke(v.seconds <= 5 ? kRed : kGold, 0, 3 * u);
    const std::string left = std::to_string(v.seconds);
    const ImVec2 at = ui::Centred(font, 28 * u, left.c_str(), {x, below});
    pen.list->AddText(font, 28 * u, {at.x + 1.5f, at.y + 1.5f}, IM_COL32(0, 0, 0, 190), left.c_str());
    pen.list->AddText(font, 28 * u, at, v.seconds <= 5 ? kRed : kWords, left.c_str());
    if (!v.note.empty()) text(x, below + 52 * u, 26 * u, kGold, v.note, 0);
    if (v.open_key.empty()) return;
    const float foot = pen.bottom - 90 * u, key_high = 32 * u, key = overlay_keys::Width(v.open_key, v.pad, key_high);
    const float words = font->CalcTextSizeA(28 * u, FLT_MAX, 0, v.open_text.c_str()).x, whole = key + 12 * u + words;
    pen.list->AddRectFilled({x - whole / 2 - 20 * u, foot - 27 * u}, {x + whole / 2 + 20 * u, foot + 27 * u}, IM_COL32(16, 14, 12, 215), 8 * u);
    overlay_keys::Draw(pen.list, v.open_key, v.pad, x - whole / 2, foot, key_high);
    text(x - whole / 2 + key + 12 * u, foot, 28 * u, kWords, v.open_text, -1);
}

void DrawPlaying(const Pen& pen, const View& v) {
    const float x = pen.Middle(), u = pen.unit, tall = pen.bottom - pen.top;
    const float y = pen.top + tall * (v.part >= 0 ? 0.36f : 0.70f);  // clear of the hands
    if (v.carries) {  // over the health: the kills are told under the score
        wheel::Item bomb;
        bomb.bomb = bomb_icons::kBomb;
        const float high = tall * 0.052f, at = pen.left + (pen.right - pen.left) * 0.0588f + high * 0.8f, middle = pen.top + tall * 0.845f, shade = (std::max)(1.0f, tall * 0.0018f);
        wheel::DrawItemIcon(pen.list, at + shade, middle + shade, high, bomb, IM_COL32(0, 0, 0, 170));
        wheel::DrawItemIcon(pen.list, at, middle, high, bomb, kGold);
    }
    if (v.part >= 0) {
        const float wide = 300 * u, high = 12 * u;
        ui::Text(pen.list, Letters::Small, x, y - 24 * u, kWords, v.prompt, Side::Middle, 1);
        pen.Box(x, y, wide + 8 * u, high + 8 * u, kBack);
        pen.list->AddRectFilled({x - wide / 2, y - high / 2}, {x + wide / 2, y + high / 2}, kEmpty);
        pen.list->AddRectFilled({x - wide / 2, y - high / 2}, {x - wide / 2 + wide * (std::min)(v.part, 1.0f), y + high / 2}, kGold);
        return;
    }
    if (!v.prompt.empty()) {
        const float key_high = 26 * u, gap = 10 * u;
        const float key = v.key.empty() ? 0 : overlay_keys::Width(v.key, v.pad, key_high) + gap, words = ui::Width(Letters::Small, v.prompt);
        float at = x - (key + words) / 2;
        pen.Box(x, y, key + words + 26 * u, 38 * u, kBack);
        if (key > 0) overlay_keys::Draw(pen.list, v.key, v.pad, at, y, key_high), at += key;
        ui::Text(pen.list, Letters::Small, at, y, kWords, v.prompt, Side::Left, 1);
    }
    if (v.site) {
        const float sy = pen.top + tall * 0.20f, r = 21 * u;
        pen.list->AddCircleFilled({x, sy}, r, kBack, 40);
        pen.list->AddCircle({x, sy}, r, kGold, 40, 2.5f * u);
        Letter(pen, x, sy, std::string(1, v.site));
    }
}

}  // namespace

void Show(Shown shown) {
    ui::Want();
    std::lock_guard lock(g_lock);
    g_shown = std::move(shown);
    g_said = std::chrono::steady_clock::now();
}

void Hide() {
    std::lock_guard lock(g_lock);
    g_shown.reset();
}

void Draw() {
    std::optional<Shown> shown;
    {
        std::lock_guard lock(g_lock);
        if (std::chrono::duration<float>(std::chrono::steady_clock::now() - g_said).count() < kStale) shown = g_shown;
    }
    if (!shown || !ui::Ready()) return;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    for (const View& v : shown->views) {
        Pen pen{ImGui::GetForegroundDrawList(), ui::Unit(), v.rect.left * display.x, v.rect.top * display.y, v.rect.right * display.x,
                v.rect.bottom * display.y};
        if (v.choosing) DrawChoosing(pen, v);
        else DrawPlaying(pen, v);
        if (!v.paid.empty()) ui::Text(pen.list, Letters::Small, pen.Middle(), pen.top + (pen.bottom - pen.top) * 0.80f, kGold, v.paid, Side::Middle, 1);
    }
}

}  // namespace bomb_ui
