#include "common/bomb_ui.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <mutex>
#include <optional>
#include <string>

#include <imgui.h>

#include "common/overlay_keys.h"
#include "common/ui_atlas.h"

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
            ui::Text(pen.list, Letters::Body, x, y, kGold, l.text, Side::Middle, 1);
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

void DrawChoosing(const Pen& pen, const View& v) {
    DrawLabels(pen, v);
    const float x = pen.Middle(), u = pen.unit;
    const std::string score = std::to_string(v.wins) + " : " + std::to_string(v.losses);
    float wide = (std::max)(ui::Width(Letters::Body, v.role), ui::Width(Letters::Body, v.title + "   " + score));
    if (!v.note.empty()) wide = (std::max)(wide, ui::Width(Letters::Small, v.note));
    const float high = (v.note.empty() ? 76 : 104) * u, top = pen.top + 34 * u;
    pen.Box(x, top + high / 2, wide + 56 * u, high, kBack);
    const float whole = ui::Width(Letters::Body, v.title + "   " + score), from = x - whole / 2;
    ui::Text(pen.list, Letters::Body, from, top + 23 * u, kWords, v.title);
    ui::Text(pen.list, Letters::Body, from + whole, top + 23 * u, kGold, score, Side::Right);
    ui::Text(pen.list, Letters::Body, x, top + 53 * u, v.attacks ? kRed : kBlue, v.role, Side::Middle);
    if (!v.note.empty()) ui::Text(pen.list, Letters::Small, x, top + 83 * u, kGold, v.note, Side::Middle);
    const std::string seconds = std::to_string(v.seconds);
    const float y = top + high + 40 * u, r = 28 * u;
    pen.list->AddCircleFilled({x, y}, r, kBack, 40);
    pen.list->PathArcTo({x, y}, r, -1.5707963f, -1.5707963f + 6.2831853f * std::clamp(float(v.seconds) / 15, 0.0f, 1.0f), 40);
    pen.list->PathStroke(v.seconds <= 5 ? kRed : kGold, 0, 3 * u);
    ui::Text(pen.list, Letters::Body, x, y, v.seconds <= 5 ? kRed : kWords, seconds, Side::Middle);
}

void DrawPlaying(const Pen& pen, const View& v) {
    const float x = pen.Middle(), u = pen.unit, tall = pen.bottom - pen.top;
    float y = pen.top + tall * (v.part >= 0 ? 0.36f : 0.70f);  // clear of the hands
    if (v.part >= 0) {
        const float wide = 300 * u, high = 12 * u;
        ui::Text(pen.list, Letters::Small, x, y - 24 * u, kWords, v.prompt, Side::Middle, 1);
        pen.Box(x, y, wide + 8 * u, high + 8 * u, kBack);
        pen.list->AddRectFilled({x - wide / 2, y - high / 2}, {x + wide / 2, y + high / 2}, kEmpty);
        pen.list->AddRectFilled({x - wide / 2, y - high / 2}, {x - wide / 2 + wide * (std::min)(v.part, 1.0f), y + high / 2}, kGold);
        return;
    }
    if (v.quiet) y = pen.top + tall * 0.90f;
    if (!v.prompt.empty()) {
        const float key_high = 26 * u, gap = 10 * u;
        const float key = v.key.empty() ? 0 : overlay_keys::Width(v.key, v.pad, key_high) + gap, words = ui::Width(Letters::Small, v.prompt);
        float at = x - (key + words) / 2;
        pen.Box(x, y, key + words + 26 * u, 38 * u, kBack);
        if (key > 0 && !v.quiet) overlay_keys::Draw(pen.list, v.key, v.pad, at, y, key_high), at += key;
        ui::Text(pen.list, Letters::Small, at, y, kWords, v.prompt, Side::Left, 1);
        if (key > 0 && v.quiet) overlay_keys::Draw(pen.list, v.key, v.pad, at + words + gap, y, key_high);
    }
    if (v.site) {
        const float sy = pen.top + tall * 0.20f, r = 21 * u;
        pen.list->AddCircleFilled({x, sy}, r, kBack, 40);
        pen.list->AddCircle({x, sy}, r, kGold, 40, 2.5f * u);
        ui::Text(pen.list, Letters::Body, x, sy, kGold, std::string(1, v.site), Side::Middle);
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
    }
}

}  // namespace bomb_ui
