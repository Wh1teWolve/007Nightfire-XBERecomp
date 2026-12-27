#include "common/mission_notice.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <imgui.h>

#include "common/ui_atlas.h"

namespace mission_notice {
namespace {

using Clock = std::chrono::steady_clock;
using ui::Letters;

constexpr size_t kMostText = 200;

// the look, on a display 1080 high
// the gold is the game's own mark's, the 007
constexpr ImU32 kGold = IM_COL32(222, 186, 84, 255), kRed = IM_COL32(238, 58, 44, 255);
constexpr ImU32 kCream = IM_COL32(255, 246, 216, 255), kPaleGold = IM_COL32(250, 225, 142, 255), kPaleRed = IM_COL32(255, 120, 104, 255);
constexpr ImU32 kBoxFill = IM_COL32(20, 18, 11, 173), kBandFill = IM_COL32(29, 24, 28, 184);
constexpr float kBoxTop = 87, kBoxHalf = 55.5f, kBoxAside = 60, kCorner = 18, kBoxLine = 2.7f;
constexpr float kHeaderDown = 31.5f, kTextDown = 76.5f, kNextLine = 40;  // from the box's top
constexpr float kHeaderGap = 0.9f;
constexpr float kWidest = 0.62f;  // of a 16:9 display's width, before a text takes another line
constexpr float kPromptHalf = 34, kPromptAside = 42, kPromptUnder = 18;  // an objective's box
constexpr float kBandMiddle = 517.5f, kBandRaised = 127, kBandHalf = 69, kBandLine = 3.75f, kBandGap = 7.5f;
constexpr float kWhyHalf = 27, kWhyDown = 72;  // with the reason under its words: as much higher, and the reason under its middle

// seconds
constexpr float kLineRuns = 0.3f, kPause = 0.04f, kOpens = 0.3f, kWordsAt = 0.62f, kWordsFade = 0.1f;
constexpr float kHeaderAt = kWordsAt + 0.15f, kTextAt = kWordsAt + 0.35f, kHeaderEach = 0.022f, kTextEach = 0.04f;
constexpr float kLongestText = 1.4f;  // a long one's letters come faster
constexpr float kLeastRead = 1.0f;    // once all of it is there
constexpr float kWordsGo = 0.2f;
constexpr float kPromptComes = 0.3f, kPromptGoes = 0.2f, kPromptFollows = 12;  // a second
constexpr double kPromptStays = 0.25;  // without a word from the game
constexpr float kBandRuns = 0.4f, kBandOpensAt = 0.45f, kBandOpens = 0.35f, kBandWordsAt = 0.8f, kBandDeciphers = 0.95f, kWhyAt = 1.4f;
constexpr float kRises = 0.35f;
constexpr double kStays = 0.25;  // without a word from the game
constexpr float kLongestFrame = 0.1f;
constexpr float kChanges = 15;  // a second, the letters not yet deciphered
constexpr float kUnknown = 0.42f;
constexpr float kLettersHigh = 0.085f;  // capitals sit this much over their line's middle

struct Box {
    std::string header, text;  // Latin-1
    float seconds = 0;
    std::optional<float> gone;  // seconds, once it goes
    bool goes = false;          // as soon as it could be read
};
struct Prompted {
    std::string words, wanted;
    float up = 0;     // 0 to 1, all its opening
    float under = 0;  // pixels, below an objective's box
    Clock::time_point told;
};
struct Band {
    std::string words, why;
    bool complete = false;
    float seconds = 0;
    float raised = 0;  // 0 to 1
    Clock::time_point told;
};

std::mutex g_lock;
std::vector<Box> g_boxes;  // the first is on the screen
std::optional<Band> g_band;
Prompted g_prompt;
std::atomic<bool> g_covered{false}, g_raised{false};
std::atomic<float> g_reaches{0};

float Clamp(float x) { return std::clamp(x, 0.0f, 1.0f); }
float Smooth(float x) { return x = Clamp(x), x * x * (3 - 2 * x); }
ImU32 Faded(ImU32 colour, float by) {
    return (colour & ~IM_COL32_A_MASK) | ImU32(float(colour >> IM_COL32_A_SHIFT) * Clamp(by)) << IM_COL32_A_SHIFT;
}

// letters, figures and signs only: lines become spaces, buttons' marks go
std::string Plain(std::string_view text) {
    std::string out;
    for (char c : ui::PlainSigns(text.substr(0, kMostText))) {
        if (uint8_t(c) < ' ') c = ' ';
        if ((c == ' ' && (out.empty() || out.back() == ' ')) || uint8_t(c) == 0x7F) continue;
        out += c;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

bool Capital(uint8_t c) { return (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7); }

std::string Capitals(std::string text) {
    for (char& c : text)
        if (uint8_t b = uint8_t(c); (b >= 'a' && b <= 'z') || (b >= 0xE0 && b <= 0xFE && b != 0xF7)) c = char(b - 0x20);
    return text;
}

float Advance(ImFont* font, uint8_t c) { return font->FindGlyph(ImWchar(c))->AdvanceX; }

float Wide(ImFont* font, std::string_view text, float gap) {
    float wide = text.empty() ? 0 : gap * float(text.size() - 1);
    for (char c : text) wide += Advance(font, uint8_t(c));
    return wide;
}

// another letter about as wide, so that nothing jumps about
uint8_t Stranger(ImFont* font, uint8_t c, uint32_t seed) {
    constexpr size_t kNear = 7;
    char first = Capital(c) || !font->FindGlyphNoFallback('a') ? 'A' : 'a';  // the end's has capitals alone
    float wide = Advance(font, c);
    std::array<char, 26> all;
    for (size_t i = 0; i < all.size(); i++) all[i] = char(first + i);
    std::partial_sort(all.begin(), all.begin() + kNear, all.end(), [&](char a, char b) {
        float x = std::fabs(Advance(font, uint8_t(a)) - wide), y = std::fabs(Advance(font, uint8_t(b)) - wide);
        return x != y ? x < y : a < b;
    });
    seed = (seed ^ 61 ^ seed >> 16) * 9;
    seed = (seed ^ seed >> 4) * 0x27D4EB2D;
    return uint8_t(all[(seed ^ seed >> 15) % kNear]);
}

// a text's letters settle one after another; `since` the first does, `from` the letters before this line
void Deciphered(ImDrawList* list, Letters letters, float middle, float y, ImU32 colour, std::string_view text, float seconds,
                float since, float each, float gap, size_t from = 0) {
    ImFont* font = ui::Font(letters);
    float size = ui::Size(letters), x = middle - Wide(font, text, gap) / 2;
    y += kLettersHigh * size;
    auto tick = uint32_t(seconds * kChanges);
    for (size_t i = 0; i < text.size(); i++) {
        auto c = uint8_t(text[i]);
        float wide = Advance(font, c);
        if (c != ' ') {
            bool known = seconds >= since + float(from + i) * each;
            uint8_t shown = known ? c : Stranger(font, c, uint32_t(from + i) * 977 + tick / uint32_t(1 + i % 2));
            float left = x + (wide - Advance(font, shown)) / 2;
            std::string utf8 = ui::Utf8({reinterpret_cast<const char*>(&shown), 1});
            list->AddText(font, size, {known ? std::round(left) : left, std::round(y - size / 2)}, Faded(colour, known ? 1 : kUnknown),
                          utf8.data(), utf8.data() + utf8.size());
        }
        x += wide + gap;
    }
}

std::vector<std::string_view> Lines(ImFont* font, std::string_view text, float width) {
    std::vector<std::string_view> lines;
    size_t from = 0, space = std::string_view::npos;
    for (size_t at = 0; at <= text.size(); at++) {
        if (at < text.size() && text[at] != ' ') continue;
        if (space != std::string_view::npos && Wide(font, text.substr(from, at - from), 0) > width) {
            lines.push_back(text.substr(from, space - from));
            from = space + 1;
        }
        space = at;
    }
    if (from < text.size()) lines.push_back(text.substr(from));
    return lines;
}

// evens out the lines, so that no word is left alone
std::vector<std::string_view> Balanced(ImFont* font, std::string_view text, float width) {
    std::vector<std::string_view> lines = Lines(font, text, width);
    for (float part = 0.96f; lines.size() > 1 && part > 0.5f; part -= 0.04f) {
        std::vector<std::string_view> tighter = Lines(font, text, width * part);
        if (tighter.size() != lines.size()) break;
        lines = std::move(tighter);
    }
    return lines;
}

void Level(ImDrawList* list, float x0, float x1, float y, ImU32 colour, float thick) {
    list->AddRectFilled({x0, y - thick / 2}, {x1, y + thick / 2}, colour);
}
void Upright(ImDrawList* list, float x, float y0, float y1, ImU32 colour, float thick) {
    list->AddRectFilled({x - thick / 2, std::min(y0, y1)}, {x + thick / 2, std::max(y0, y1)}, colour);
}

float Each(const Box& box) { return std::min(kTextEach, kLongestText / float(std::max<size_t>(1, box.text.size()))); }
float ReadAt(const Box& box) {
    float header = kHeaderAt + float(box.header.size()) * kHeaderEach, text = kTextAt + float(box.text.size()) * Each(box);
    return (box.text.empty() ? header : std::max(header, text)) + kLeastRead;
}

// A line runs out from the middle, parts in two that open up and down and shorten to the four corners.
void Frame(ImDrawList* list, float centre, float half, float most, float line, float open) {
    float unit = ui::Unit(), middle = ImGui::GetIO().DisplaySize.x / 2;
    float across = std::max(unit, most * line), high = half * open, thick = std::max(1.0f, kBoxLine * unit);
    if (line <= 0) return;
    if (open > 0) list->AddRectFilled({middle - across, centre - high}, {middle + across, centre + high}, kBoxFill);
    if (high < 3 * unit) return Level(list, middle - across, middle + across, centre, kGold, thick);
    float reach = std::min(across, std::max(kCorner * unit, most * (1 - Smooth(open))));
    float down = std::min(kCorner * unit, high);
    for (float side : {-1.0f, 1.0f}) {
        float y = centre + side * high;
        for (float hand : {-1.0f, 1.0f}) {
            float x = middle + hand * across, in = x - hand * reach;
            Level(list, std::min(x, in) - (hand < 0 ? thick / 2 : 0), std::max(x, in) + (hand > 0 ? thick / 2 : 0), y, kGold, thick);
            Upright(list, x, y - side * thick / 2, y - side * down, kGold, thick);
        }
    }
}

std::vector<std::string_view> BoxLines(std::string_view text) {
    return Balanced(ui::Font(Letters::Notice), text, ImGui::GetIO().DisplaySize.y * 16 / 9 * kWidest);
}

float BoxHalf(size_t lines) { return (kBoxHalf + (float(lines) - 1) * kNextLine / 2) * ui::Unit(); }

// false once closed
bool DrawBox(ImDrawList* list, const Box& box) {
    float unit = ui::Unit(), middle = ImGui::GetIO().DisplaySize.x / 2, t = box.seconds;
    float gone = box.gone.value_or(-1);
    if (gone > kWordsGo + kOpens + kLineRuns) return false;
    float line = Smooth(t / kLineRuns) * (1 - Smooth((gone - kWordsGo - kOpens) / kLineRuns));
    float open = Smooth((t - kLineRuns - kPause) / kOpens) * (1 - Smooth((gone - kWordsGo) / kOpens));
    float words = Clamp((t - kWordsAt) / kWordsFade) * (1 - Clamp(gone / kWordsGo));

    ImFont* font = ui::Font(Letters::Notice);
    std::vector<std::string_view> lines = BoxLines(box.text);
    float widest = Wide(font, box.header, kHeaderGap * unit);
    for (std::string_view l : lines) widest = std::max(widest, Wide(font, l, 0));
    float half = BoxHalf(lines.size()), centre = kBoxTop * unit + half;
    Frame(list, centre, half, widest / 2 + kBoxAside * unit, line, open);
    if (words <= 0) return true;
    float top = centre - half;
    float header = lines.empty() ? centre : top + kHeaderDown * unit;
    Deciphered(list, Letters::Notice, middle, header, Faded(kGold, words), box.header, t, kHeaderAt, kHeaderEach, kHeaderGap * unit);
    size_t from = 0;
    for (size_t i = 0; i < lines.size(); i++) {
        Deciphered(list, Letters::Notice, middle, top + (kTextDown + float(i) * kNextLine) * unit, Faded(kCream, words), lines[i], t,
                   kTextAt, Each(box), 0, from);
        from += lines[i].size() + 1;
    }
    return true;
}

// the same box around the words alone, there at once
void DrawPrompt(ImDrawList* list, const Prompted& prompt) {
    float unit = ui::Unit(), up = prompt.up;
    ImFont* font = ui::Font(Letters::Notice);
    std::vector<std::string_view> lines = BoxLines(prompt.words);
    float widest = 0;
    for (std::string_view l : lines) widest = std::max(widest, Wide(font, l, 0));
    float half = (kPromptHalf + (float(lines.size()) - 1) * kNextLine / 2) * unit;
    float centre = std::round(kBoxTop * unit + prompt.under + half);
    Frame(list, centre, half, widest / 2 + kPromptAside * unit, Smooth(up / 0.45f), Smooth((up - 0.35f) / 0.45f));
    float words = Clamp((up - 0.7f) / 0.3f);
    for (size_t i = 0; words > 0 && i < lines.size(); i++)
        Deciphered(list, Letters::Notice, ImGui::GetIO().DisplaySize.x / 2, centre + (float(i) - (float(lines.size()) - 1) / 2) * kNextLine * unit,
                   Faded(kCream, words), lines[i], 0, 0, 0, 0);
}

// a line runs across the whole screen and parts; the band and its words stay
void DrawBand(ImDrawList* list, const Band& band) {
    ImVec2 display = ImGui::GetIO().DisplaySize;
    float unit = ui::Unit(), t = band.seconds, middle = display.x / 2;
    float y = std::round((kBandMiddle + (kBandRaised - kBandMiddle) * Smooth(band.raised)) * unit);
    // the reason takes no part of what is above it: the band's top stays where it is without one
    const float more = band.why.empty() ? 0 : kWhyHalf * unit;
    y += more;
    float across = middle * Smooth(t / kBandRuns), high = (kBandHalf * unit + more) * Smooth((t - kBandOpensAt) / kBandOpens);
    if (across <= 0) return;
    if (high > 0) list->AddRectFilled({0, y - high}, {display.x, y + high}, kBandFill);
    ImU32 colour = band.complete ? kGold : kRed;
    for (float side : {-1.0f, 1.0f})
        Level(list, middle - across, middle + across, y + side * high, colour, std::max(1.0f, kBandLine * unit));
    float words = Clamp((t - kBandWordsAt) / kWordsFade);
    if (words > 0)
        Deciphered(list, Letters::Banner, middle, y - more, Faded(band.complete ? kPaleGold : kPaleRed, words), band.words, t, kBandDeciphers,
                   kTextEach, kBandGap * unit);
    if (float why = Clamp((t - kWhyAt) / kWordsFade); why > 0 && !band.why.empty())
        Deciphered(list, Letters::Notice, middle, y - more + kWhyDown * unit, Faded(kCream, why), band.why, t, kWhyAt, kTextEach, 0);
}

}  // namespace

void Objective(std::string_view header, std::string_view text) {
    constexpr size_t kMostWaiting = 6;
    Box box{Plain(header), Plain(text)};
    if (box.header.empty()) std::swap(box.header, box.text);
    if (box.header.empty()) return;
    ui::Want();
    std::lock_guard lock(g_lock);
    for (Box& b : g_boxes) b.goes = true;
    if (g_boxes.size() < kMostWaiting) g_boxes.push_back(std::move(box));
}

void ObjectiveGoes() {
    std::lock_guard lock(g_lock);
    for (Box& b : g_boxes) b.goes = true;
}

void Prompt(std::string_view text) {
    ui::Want();
    std::lock_guard lock(g_lock);
    g_prompt.wanted = Plain(text);
    g_prompt.told = Clock::now();
}

void End(bool complete, std::string_view words, std::string_view why) {
    ui::Want();
    std::lock_guard lock(g_lock);
    if (!g_band || g_band->complete != complete) g_band = Band{Capitals(Plain(words)), {}, complete};
    if (g_band->why.empty()) g_band->why = Plain(why);
    g_band->told = Clock::now();
    if (g_boxes.empty()) return;  // what is up makes room
    g_boxes.resize(1);
    if (!g_boxes.front().gone) g_boxes.front().gone = 0.0f;
}

void Raise(bool raised) { g_raised = raised; }

void Clear() {
    std::lock_guard lock(g_lock);
    g_boxes.clear();
    g_band.reset();
    g_prompt = {};
}

void Cover(bool covered) { g_covered = covered; }
float Reaches() { return g_reaches; }

void Draw() {
    if (!ui::Ready()) return;
    std::lock_guard lock(g_lock);
    if (g_covered) {
        if (g_prompt.up > 0) g_prompt.told = Clock::now();
        g_reaches = 0;
        return;
    }
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    float frame = std::min(ImGui::GetIO().DeltaTime, kLongestFrame);
    if (!g_boxes.empty()) {
        Box& box = g_boxes.front();
        box.seconds += frame;
        if (box.gone) *box.gone += frame;
        else if (box.goes && box.seconds >= ReadAt(box)) box.gone = 0.0f;
        if (!DrawBox(list, box)) g_boxes.erase(g_boxes.begin());
    }
    Prompted& p = g_prompt;
    if (g_band || std::chrono::duration<double>(Clock::now() - p.told).count() > kPromptStays) p.wanted.clear();
    float under = g_boxes.empty() ? 0 : 2 * BoxHalf(BoxLines(g_boxes.front().text).size()) + kPromptUnder * ui::Unit();
    if (p.up <= 0) p.words = p.wanted, p.under = under;
    if (!p.words.empty()) {
        p.up = Clamp(p.up + (p.words == p.wanted ? frame / kPromptComes : -frame / kPromptGoes));
        p.under += (under - p.under) * Clamp(frame * kPromptFollows);
        DrawPrompt(list, p);
    }
    // eased, for those who follow it
    float bottom = g_boxes.empty() ? 0 : under - kPromptUnder * ui::Unit();
    if (p.up > 0) bottom = std::max(bottom, p.under + 2 * (kPromptHalf + (float(BoxLines(p.words).size()) - 1) * kNextLine / 2) * ui::Unit());
    if (bottom > 0) bottom = (bottom + kBoxTop * ui::Unit()) / ImGui::GetIO().DisplaySize.y;
    g_reaches = g_reaches + (bottom - g_reaches) * Clamp(frame * kPromptFollows);
    if (g_band && std::chrono::duration<double>(Clock::now() - g_band->told).count() > kStays) g_band.reset();
    if (g_band) {
        g_band->seconds += frame;
        g_band->raised = Clamp(g_band->raised + (g_raised ? frame : -frame) / kRises);
        DrawBand(list, *g_band);
    }
}

}  // namespace mission_notice
