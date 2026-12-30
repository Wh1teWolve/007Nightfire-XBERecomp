#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "common/chat.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <deque>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include "common/lan.h"
#include "common/menu.h"
#include "common/mouse_keyboard.h"
#include "common/options.h"
#include "common/scoreboard.h"
#include "common/translations.h"
#include "common/ui_atlas.h"
#include "game/bomb_mode.h"

namespace chat {
namespace {

using Clock = std::chrono::steady_clock;
using ui::Letters;

enum Setting : uint32_t { kEveryone, kTeamOnly, kOff };

constexpr float kShown = 9, kFades = 1;  // seconds a line stays
constexpr size_t kKept = 40, kShownAtOnce = 6, kShownTyping = 10;  // lines

// on a display 1080 high
constexpr float kBottom = 700, kWidth = 620, kLineHigh = 27, kInputHigh = 40, kPad = 10;

constexpr ImU32 kBack = IM_COL32(16, 14, 12, 170);
constexpr ImU32 kInputBack = IM_COL32(16, 14, 12, 215);
constexpr ImU32 kEdge = IM_COL32(244, 198, 112, 150);
constexpr ImU32 kText = IM_COL32(240, 234, 222, 255);
constexpr ImU32 kSoft = IM_COL32(190, 180, 164, 255);
constexpr ImU32 kGold = IM_COL32(244, 198, 112, 255);
constexpr ImU32 kTeam[] = {IM_COL32(240, 96, 104, 255), IM_COL32(112, 160, 250, 255)};  // Phoenix, MI6

struct Line {
    std::string who, text;  // UTF-8; no one's is a notice
    ImU32 colour = kText;
    bool team = false;
    Clock::time_point when;
    int side = -1;  // the speaker's team, coloured by it while teams play, -1 for a notice
    int key = -1;   // the speaker's lan::Key, -1 for a notice
};
std::set<uint16_t> g_muted;  // g_lock: who this copy hears nothing from, for the session

std::atomic<bool> g_typing{false};
std::atomic<int> g_player{0};
std::mutex g_lock;
std::deque<Line> g_lines;
std::string g_text;  // Latin-1
bool g_to_team = false;
bool g_swallow = false;  // the letter of the key that opened it is still to come

void Notice(std::string text) {
    std::lock_guard lock(g_lock);
    g_lines.push_back({{}, std::move(text), kSoft, false, Clock::now()});
}

void Close() {
    g_typing = false;
    input::Settle();
}

void Open(bool team) {
    std::lock_guard lock(g_lock);
    g_text.clear();
    g_to_team = team;
    g_swallow = true;
    g_typing = true;
}

void Send() {
    std::string text;
    bool team;
    {
        std::lock_guard lock(g_lock);
        text = lan::CleanChat(g_text);
        team = g_to_team;
    }
    Close();
    if (!text.empty() && !lan::Say(uint8_t(g_player.load()), team, text)) Notice(game::PanelText("Message not sent"));
}

// a letter outside Latin-1 that stands for one in it
uint32_t Plain(uint32_t c) {
    switch (c) {
        case 0x2018: case 0x2019: return '\'';
        case 0x201C: case 0x201D: return '"';
        case 0x2013: case 0x2014: return '-';
        default: return c;
    }
}

// lines of a text at a width, broken between words
std::vector<std::string> Wrapped(const std::string& text, float first_indent, float width) {
    std::vector<std::string> lines;
    const char *at = text.data(), *end = at + text.size();
    float room = width - first_indent;
    ImFont* font = ui::Font(Letters::Body);
    float scale = ui::Size(Letters::Body) / font->FontSize;
    while (at < end) {
        const char* to = font->CalcWordWrapPositionA(scale, at, end, std::max(room, 1.0f));
        if (to == at) {  // not one letter fits
            to++;
            while (to < end && (uint8_t(*to) & 0xC0) == 0x80) to++;
        }
        lines.emplace_back(at, to);
        at = to;
        while (at < end && *at == ' ') at++;
        room = width;
    }
    return lines;
}

ImU32 Faded(ImU32 colour, float by) {
    auto alpha = ImU32(float(colour >> IM_COL32_A_SHIFT & 0xFF) * by);
    return (colour & ~IM_COL32_A_MASK) | alpha << IM_COL32_A_SHIFT;
}

// what shows, from the bottom up; returns nothing above the top
// in line with the health bar, which keeps as far from the side on any screen
float Left() { return std::round(ImGui::GetIO().DisplaySize.x * 0.0588f); }

// with room, as in the lobby, all that fits there stays, from the line skip back from the last; returns how many show
size_t DrawLines(ImDrawList* list, const std::deque<Line>& lines, bool typing, float bottom, const scoreboard::Area* room, size_t skip = 0) {
    float unit = ui::Unit(), left = room ? room->left : Left(), width = room ? room->right - left : kWidth * unit, high = kLineHigh * unit;
    size_t most = room ? lines.size() : typing ? kShownTyping : kShownAtOnce, shown = 0;
    float y = bottom;
    for (auto line = lines.rbegin() + std::min(skip, lines.size()); line != lines.rend() && shown < most; ++line) {
        float age = std::chrono::duration<float>(Clock::now() - line->when).count();
        float fade = typing || room ? 1 : std::clamp((kShown + kFades - age) / kFades, 0.0f, 1.0f);
        if (fade <= 0) break;
        std::string who = line->who.empty() ? "" : (line->team ? "[" + game::PanelText("TEAM") + "] " : "") + line->who + ": ";
        float indent = who.empty() ? 0 : ui::Width(Letters::Body, who);
        std::vector<std::string> parts = Wrapped(line->text, indent, width - 2 * kPad * unit);
        float top = y - high * float(parts.size());
        if (room && top < room->top) break;
        if (!room) list->AddRectFilled({left, top}, {left + width, y}, Faded(kBack, fade));
        float x = left + kPad * unit, middle = top + high / 2;
        ui::Text(list, Letters::Body, x, middle, Faded(line->colour, fade), who);
        for (size_t i = 0; i < parts.size(); i++)
            ui::Text(list, Letters::Body, i ? x : x + indent, middle + high * float(i), Faded(line->who.empty() ? kSoft : kText, fade), parts[i]);
        y = top;
        shown++;
    }
    return shown;
}

void DrawInput(ImDrawList* list, const std::string& typed, bool team, float left, float right, float top) {
    float unit = ui::Unit(), bottom = top + kInputHigh * unit;
    list->AddRectFilled({left, top}, {right, bottom}, kInputBack);
    list->AddRect({left, top}, {right, bottom}, kEdge);
    float x = left + kPad * unit, y = (top + bottom) / 2;
    std::string to = game::PanelText(team ? "TEAM" : "ALL") + ": ";
    ui::Text(list, Letters::Body, x, y, kGold, to);
    x += ui::Width(Letters::Body, to);
    // the end of it, where it is longer than the box
    std::string text = ui::Utf8(typed);
    float room = right - kPad * unit - x - 4 * unit;
    size_t from = 0;
    while (from < text.size() && ui::Width(Letters::Body, std::string_view(text).substr(from)) > room) {
        from++;
        while (from < text.size() && (uint8_t(text[from]) & 0xC0) == 0x80) from++;
    }
    std::string_view seen = std::string_view(text).substr(from);
    ui::Text(list, Letters::Body, x, y, kText, seen);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
    if (ms % 1000 < 600) {
        float caret = std::round(x + ui::Width(Letters::Body, seen) + 2 * unit), half = 11 * unit;
        list->AddRectFilled({caret, y - half}, {caret + std::max(1.0f, 1.5f * unit), y + half}, kText);
    }
}

// at the foot of the lobby, which tells how to say something until it is done
// in its own box under the lists; the wheel over it goes back through what was said, and the newest comes up again
// when the box's player says something
size_t g_back = 0;  // lines from the newest
size_t g_lines_seen = 0;

void DrawInLobby(ImDrawList* list, const std::deque<Line>& lines, const std::string& typed, bool typing, bool team, const scoreboard::Area& box) {
    float unit = ui::Unit(), bottom = box.bottom - kInputHigh * unit, bar = 8 * unit;
    list->AddRectFilled({box.left, box.top}, {box.right, box.bottom}, kInputBack);
    list->AddRect({box.left, box.top}, {box.right, box.bottom}, kEdge);
    scoreboard::Area room{box.left, box.top + 4 * unit, box.right - bar, bottom - 6 * unit};
    int notches = scoreboard::TakeChatScroll({box.left, box.top, box.right, box.bottom});
    if (typing || lines.size() < g_lines_seen) g_back = 0;
    else if (g_back) g_back += lines.size() - g_lines_seen;  // keeps the same lines in view as more come
    g_lines_seen = lines.size();
    long long back = (long long)g_back + notches;
    g_back = size_t(std::clamp<long long>(back, 0, lines.empty() ? 0 : (long long)lines.size() - 1));
    size_t shown = DrawLines(list, lines, typing, room.bottom, &room, g_back);
    if (shown < lines.size()) {
        // where those lines stand among all kept, the oldest at the top
        float x = box.right - 6 * unit, top = room.top + 2 * unit, high = room.bottom - top, all = float(lines.size());
        float from = top + high * float(lines.size() - g_back - shown) / all, to = top + high * float(lines.size() - g_back) / all;
        list->AddRectFilled({x, top}, {x + 3 * unit, top + high}, IM_COL32(0, 0, 0, 90), 2 * unit);
        list->AddRectFilled({x, from}, {x + 3 * unit, std::max(to, from + 6 * unit)}, kEdge, 2 * unit);
    }
    if (typing) return DrawInput(list, typed, team, box.left, box.right, bottom);
    std::string key = input::FirstKey("chat_all"), hint = scoreboard::LobbyHint();
    if (key.empty() && hint.empty()) return;
    list->AddLine({box.left, bottom}, {box.right, bottom}, kEdge);
    float middle = (bottom + box.bottom) / 2;
    if (!key.empty()) ui::Text(list, Letters::Small, box.left + kPad * unit, middle, kSoft, key + ": " + game::PanelText("TEXT CHAT"));
    if (!hint.empty()) ui::Text(list, Letters::Small, box.right - kPad * unit, middle, kSoft, hint, ui::Side::Right);
}

}  // namespace

bool Typing() { return g_typing; }

void Mute(uint16_t key, bool on) {
    std::lock_guard lock(g_lock);
    if (!on) return void(g_muted.erase(key));
    g_muted.insert(key);
    std::erase_if(g_lines, [&](const Line& line) { return line.key == key; });  // what was said before goes too
}

bool Muted(uint16_t key) {
    std::lock_guard lock(g_lock);
    return g_muted.count(key) != 0;
}

bool KeyDown(int vk, bool first_press) {
    if (!g_typing) {
        if (!first_press || !lan::On() || app::MenuOpen() || input::NamingUp()) return false;
        uint32_t setting = game::Opt().text_chat;
        bool all = input::ChatAllKey(vk), team = input::ChatTeamKey(vk);
        if ((!all && !team) || setting == kOff || !lan::Connected()) return false;
        bool teams = lan::TeamsPlay();
        if (setting == kTeamOnly && !teams) return false;
        Open(teams && (team || setting == kTeamOnly));
        return true;
    }
    if (input::PanelKey(vk)) {
        Close();
        return false;
    }
    if (input::ScreenshotKey(vk) && (vk < ' ' || vk >= VK_F1)) return false;
    if (first_press) {
        std::lock_guard lock(g_lock);
        g_swallow = false;
    }
    if (vk == VK_ESCAPE) Close();
    if (vk == VK_RETURN && first_press) Send();
    if (vk == VK_BACK) {
        std::lock_guard lock(g_lock);
        if (!g_text.empty()) g_text.pop_back();
    }
    return true;
}

void OnChar(uint32_t c) {
    if (!g_typing) return;
    c = Plain(c);
    if (c < ' ' || c > 0xFF || c == 0x7F) return;
    std::lock_guard lock(g_lock);
    if (g_swallow || g_text.size() >= lan::kMostChat) return;
    g_text += char(uint8_t(c));
}

void Frame(int player) {
    g_player = std::clamp(player, 0, 3);
    static bool was_on = false;
    if (bool on = lan::On(); on != was_on) {
        was_on = on;
        std::lock_guard lock(g_lock);
        g_lines.clear();
        g_muted.clear();
    }
    if (!was_on) {
        if (g_typing) Close();
        return;
    }
    uint32_t setting = game::Opt().text_chat;
    if (g_typing && (setting == kOff || app::MenuOpen())) Close();
    ui::Want();
    for (const lan::Said& said : lan::TakeSaid()) {
        if (setting == kOff || (setting == kTeamOnly && !said.team)) continue;
        std::string who(said.who.name, strnlen(said.who.name, sizeof said.who.name));
        std::lock_guard lock(g_lock);
        if (g_muted.count(lan::Key(said.who))) continue;
        g_lines.push_back({ui::Utf8(who), ui::Utf8(said.text), kGold, said.team, Clock::now(), (said.who.team & 1) != game::BombSwapped(), lan::Key(said.who)});
        if (g_lines.size() > kKept) g_lines.pop_front();
    }
    // a host from before there was chat takes no notice of it
    if (lan::TakeChatLost()) Notice(game::PanelText("Message not delivered"));
}

void Draw() {
    std::deque<Line> lines;
    std::string typed;
    bool typing = g_typing, team;
    {
        std::lock_guard lock(g_lock);
        lines = g_lines;
        typed = g_text;
        team = g_to_team;
    }
    if (!typing && scoreboard::OverPlay()) lines.clear();  // they would run through its rows
    // by the teams as they are now: a line said while the host had teams set goes gold when it has none
    bool teams = lan::TeamsPlay();
    for (Line& line : lines)
        if (line.side >= 0) line.colour = teams ? kTeam[line.side] : kGold;
    if (!ui::Ready()) return;
    ImDrawList* list = ImGui::GetForegroundDrawList();
    if (scoreboard::Area room; lan::On() && scoreboard::ChatRoom(room)) return DrawInLobby(list, lines, typed, typing, team, room);
    if (lines.empty() && !typing) return;
    float unit = ui::Unit();
    DrawLines(list, lines, typing, (kBottom - 6) * unit, nullptr);
    if (typing) DrawInput(list, typed, team, Left(), Left() + kWidth * unit, kBottom * unit);
}

}  // namespace chat
