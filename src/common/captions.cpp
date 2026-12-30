#include "common/captions.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

#include <imgui.h>

#include "common/options.h"
#include "common/ui_atlas.h"

namespace captions {
namespace {

using Clock = std::chrono::steady_clock;
using ui::Letters;

constexpr std::array<float, kSubtitleSizes> kSizes = {29, 36, 46};
constexpr double kSubtitleSeconds = 0.25;  // the game showed it this recently
constexpr size_t kMostText = 400;

constexpr size_t kMostPickups = 5;
constexpr float kAppears = 0.12f, kFades = 0.5f, kLeast = 2.0f;  // seconds

// on a display 1080 high
constexpr float kPickupBottom = 878, kPickupHigh = 36, kPickupSide = 90;
constexpr float kBannerMiddle = 300, kBannerHigh = 50, kBannerSide = 130, kBannerLetters = 1.3f;  // of the pickups' letters
constexpr float kSubtitleBottom = 1000, kSubtitlePad = 18;
// of the display's width
constexpr float kSubtitleWide = 0.6f;  // of 16:9, narrower displays use more

constexpr ImU32 kText = IM_COL32(244, 236, 220, 255);
constexpr ImU32 kBack = IM_COL32(12, 10, 8, 255);

struct Notice {
    std::string text;
    int times = 1;
    float seconds = 0;
    Clock::time_point since, renewed;
};

std::mutex g_lock;
std::deque<Notice> g_pickups;  // the newest last
Notice g_banner;  // none without a text
std::string g_subtitle;
Clock::time_point g_subtitle_at;
std::atomic<bool> g_covered{false};

float Age(Clock::time_point since) { return std::chrono::duration<float>(Clock::now() - since).count(); }

ImU32 Faded(ImU32 colour, float by) {
    auto alpha = ImU32(float(colour >> IM_COL32_A_SHIFT & 0xFF) * by);
    return (colour & ~IM_COL32_A_MASK) | alpha << IM_COL32_A_SHIFT;
}

// letters, figures and signs only: lines become spaces, buttons' marks go
std::string Plain(std::string_view text) {
    std::string out;
    for (char c : text.substr(0, kMostText)) {
        auto byte = uint8_t(c);
        if (byte < ' ') c = ' ';
        if (c == ' ' && (out.empty() || out.back() == ' ')) continue;
        if (byte != 0x7F) out += c;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

std::vector<std::string_view> Wrapped(std::string_view text, float width) {
    std::vector<std::string_view> lines;
    size_t from = 0, space = std::string_view::npos;
    for (size_t at = 0; at <= text.size(); at++) {
        if (at < text.size() && text[at] != ' ') continue;
        if (space != std::string_view::npos && ui::Width(Letters::Subtitle, text.substr(from, at - from)) > width) {
            lines.push_back(text.substr(from, space - from));
            from = space + 1;
        }
        space = at;
    }
    if (from < text.size()) lines.push_back(text.substr(from));
    return lines;
}

// evens out two lines, so that no word is left alone
std::vector<std::string_view> Balanced(std::string_view text, float width) {
    std::vector<std::string_view> lines = Wrapped(text, width);
    size_t count = lines.size();
    constexpr float kStep = 0.04f;
    for (float part = 1 - kStep; count > 1 && part > 0.5f; part -= kStep) {
        std::vector<std::string_view> tighter = Wrapped(text, width * part);
        if (tighter.size() != count) break;
        lines = std::move(tighter);
    }
    return lines;
}

// a dark patch without a hard edge
void Soft(ImDrawList* list, ImVec2 from, ImVec2 to, float edge, float alpha) {
    constexpr int kLayers = 7;
    for (int i = 0; i < kLayers; i++) {
        float out = edge * (1 - 2 * float(i) / float(kLayers - 1));
        float part = 1 - std::pow(1 - alpha, 1.0f / float(kLayers));
        list->AddRectFilled({from.x - out, from.y - out}, {to.x + out, to.y + out}, Faded(kBack, part), edge + out);
    }
}

// The menus' face is lighter than the game's letters: drawn twice, half a pixel apart, it is as heavy.
void Line(ImDrawList* list, Letters letters, float middle, float y, ImU32 colour, std::string_view text) {
    float unit = ui::Unit(), size = ui::Size(letters), x = std::round(middle - ui::Width(letters, text) / 2);
    ui::Text(list, letters, x, y, colour, text, ui::Side::Left, std::max(1.0f, 2 * unit));
    list->AddText(ui::Font(letters), size, {x + std::max(0.5f, 0.6f * unit), std::round(y - size / 2)}, colour, text.data(),
                  text.data() + text.size());
}

// a dark band whose ends fade out
void Band(ImDrawList* list, float left, float right, float side, float top, float bottom, float alpha) {
    const ImU32 back = Faded(kBack, alpha), none = Faded(kBack, 0);
    list->AddRectFilledMultiColor({left - side, top}, {left, bottom}, none, back, back, none);
    list->AddRectFilled({left, top}, {right, bottom}, back);
    list->AddRectFilledMultiColor({right, top}, {right + side, bottom}, back, none, none, back);
}

// The match's line: its band opens from the middle and the words spring up a little too large; they sink back as it goes.
void DrawBanner(ImDrawList* list, const Notice& n) {
    constexpr float kPops = 0.32f, kGoes = 0.22f, kFar = 2.2f;  // seconds; how far it springs
    const float age = Age(n.since), left_over = n.seconds - age;
    if (left_over <= 0) return;
    const float in = std::clamp(age / kPops, 0.0f, 1.0f) - 1, out = std::clamp(left_over / kGoes, 0.0f, 1.0f);
    const float spring = 1 + in * in * ((kFar + 1) * in + kFar), opens = 1 + in * in * in, fade = std::clamp(age / 0.10f, 0.0f, 1.0f) * out;
    const float unit = ui::Unit(), middle = ImGui::GetIO().DisplaySize.x / 2, y = std::round(kBannerMiddle * unit);
    const std::string text = ui::Utf8(n.text);
    const float whole = ui::Size(Letters::Body) * kBannerLetters, size = whole * (0.55f + 0.45f * spring) * (0.9f + 0.1f * out);
    ImFont* font = ui::Font(Letters::Body);
    const float half = font->CalcTextSizeA(whole, FLT_MAX, 0, text.c_str()).x / 2 * opens, high = kBannerHigh * unit * (0.4f + 0.6f * opens) * (0.7f + 0.3f * out);
    Band(list, std::round(middle - half), std::round(middle + half), kBannerSide * unit * opens, std::round(y - high / 2), std::round(y + high / 2), 0.5f * fade);
    // as Line, at a size of its own
    const ImVec2 wide = font->CalcTextSizeA(size, FLT_MAX, 0, text.c_str());
    const ImVec2 at{middle - wide.x / 2, y - size / 2};
    const float shadow = std::max(1.0f, 2 * unit);
    list->AddText(font, size, {at.x + shadow, at.y + shadow}, IM_COL32(0, 0, 0, int(190 * fade)), text.c_str());
    for (float aside : {0.0f, std::max(0.5f, 0.6f * unit)}) list->AddText(font, size, {at.x + aside, at.y}, Faded(kText, fade), text.c_str());
}

// the newest where the game has its one, the others over it
void DrawPickups(ImDrawList* list, const std::deque<Notice>& notices) {
    float unit = ui::Unit(), middle = ImGui::GetIO().DisplaySize.x / 2, y = kPickupBottom * unit;
    for (auto n = notices.rbegin(); n != notices.rend(); ++n) {
        float left_over = n->seconds - Age(n->renewed), shown = std::clamp(Age(n->since) / kAppears, 0.0f, 1.0f);
        float fade = shown * std::clamp(left_over / kFades, 0.0f, 1.0f);
        if (fade <= 0) continue;
        std::string text = ui::Utf8(n->text);
        if (n->times > 1) text += "  \xC3\x97" + std::to_string(n->times);
        float half = ui::Width(Letters::Body, text) / 2, side = kPickupSide * unit, high = kPickupHigh * unit;
        float top = std::round(y - high) + 1, bottom = std::round(y) - 1;
        Band(list, std::round(middle - half), std::round(middle + half), side, top, bottom, 0.5f * fade);
        Line(list, Letters::Body, middle, (top + bottom) / 2, Faded(kText, fade), text);
        y -= high * shown;
    }
}

void DrawSubtitle(ImDrawList* list, const std::string& latin1) {
    std::string text = ui::Utf8(latin1);
    ImVec2 display = ImGui::GetIO().DisplaySize;
    float unit = ui::Unit(), width = std::min(display.y * 16 / 9 * kSubtitleWide, display.x * 0.88f);
    std::vector<std::string_view> lines = Balanced(text, width);
    float high = std::round(ui::Size(Letters::Subtitle) * 1.12f), pad = kSubtitlePad * unit;
    float widest = 0;
    for (std::string_view line : lines) widest = std::max(widest, ui::Width(Letters::Subtitle, line));
    float middle = display.x / 2, bottom = kSubtitleBottom * unit, top = bottom - high * float(lines.size());
    Soft(list, {middle - widest / 2 - pad, top}, {middle + widest / 2 + pad, bottom}, 10 * unit, 0.5f);
    for (size_t i = 0; i < lines.size(); i++)
        Line(list, Letters::Subtitle, middle, top + high * (float(i) + 0.5f), kText, lines[i]);
}

}  // namespace

float SubtitleSize() { return kSizes[std::min<size_t>(game::Opt().subtitle_size, kSizes.size() - 1)]; }

void Pickup(std::string_view latin1, float seconds) {
    std::string text = Plain(latin1);
    if (text.empty()) return;
    ui::Want();
    Clock::time_point now = Clock::now();
    seconds = std::max(std::isfinite(seconds) ? seconds : 0, kLeast);
    std::lock_guard lock(g_lock);
    std::erase_if(g_pickups, [](const Notice& n) { return Age(n.renewed) > n.seconds; });
    for (Notice& n : g_pickups)
        if (n.text == text) {
            n.times++, n.renewed = now;
            return;
        }
    g_pickups.push_back({std::move(text), 1, seconds, now, now});
    if (g_pickups.size() > kMostPickups) g_pickups.pop_front();
}

void Banner(std::string_view latin1, float seconds) {
    ui::Want();
    std::string text = Plain(latin1);
    const Clock::time_point now = Clock::now();
    std::lock_guard lock(g_lock);
    g_banner = {std::move(text), 1, seconds, now, now};
}

void HideBanner() {
    constexpr float kGoes = 0.22f;
    std::lock_guard lock(g_lock);
    if (!g_banner.text.empty()) g_banner.seconds = std::min(g_banner.seconds, Age(g_banner.since) + kGoes);
}

void Subtitle(std::string_view latin1) {
    ui::Want();
    std::string text = Plain(latin1);
    std::lock_guard lock(g_lock);
    g_subtitle = std::move(text);
    g_subtitle_at = Clock::now();
}

void Cover(bool covered) { g_covered = covered; }

void Draw() {
    if (g_covered || !ui::Ready()) return;
    std::deque<Notice> pickups;
    std::string subtitle;
    Notice banner;
    {
        std::lock_guard lock(g_lock);
        pickups = g_pickups;
        banner = g_banner;
        if (Age(g_subtitle_at) < kSubtitleSeconds) subtitle = g_subtitle;
    }
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    if (!pickups.empty()) DrawPickups(list, pickups);
    if (!banner.text.empty()) DrawBanner(list, banner);
    if (!subtitle.empty()) DrawSubtitle(list, subtitle);
}

}  // namespace captions
