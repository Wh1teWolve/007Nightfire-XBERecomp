#include "common/scoreboard.h"

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <mutex>
#include <utility>
#include <vector>

#include <imgui.h>

#include "common/lan.h"
#include "common/mouse_keyboard.h"
#include "common/options.h"
#include "common/translations.h"
#include "common/ui_atlas.h"

namespace scoreboard {
namespace {

using Clock = std::chrono::steady_clock;
using ui::Letters;

constexpr double kShownSeconds = 0.25;  // the game said so this recently
constexpr float kAppears = 0.09f;       // seconds

// on a display 1080 high
constexpr float kWidth = 880, kTeamsWidth = 1500, kPad = 26, kHead = 58, kTeamsHigh = 88, kColumns = 34, kRowHigh = 52;
constexpr float kRankAt = 30, kFaceAt = 58, kNameAt = 116;
constexpr float kColumnWide = 130;
constexpr float kEmblem = 64;
constexpr float kSideWide = 5;
// the results page between its title and the box that tells who won, of the display's height
constexpr float kResultsTop = 92 / 480.0f, kResultsBottom = 374 / 480.0f, kResultsLarger = 1.2f;

constexpr float kIcon = 26;

// the strip under the results with what the players of this screen did: one line, or one for each with its name
constexpr float kOwnGap = 8, kOwnHigh = 58, kOwnEach = 40, kOwnIcon = 38;

// the lobby page's two boxes, under their titles, on the menus' 640 by 480
constexpr float kMenuWide = 640, kMenuHigh = 480;
// inside the page's own boxes (lan_lobby.cpp's LayOut), under their title bars
constexpr float kBoxLeft[] = {52.5f, 324.5f}, kBoxWide = 264, kBoxTop = 192.5f, kBoxBottom = 409;
constexpr float kChatHigh = 70, kChatGap = 6;  // the chat's own box under the lists
constexpr float kStripHigh = 18;                // online without the chat: a strip of hints
constexpr float kHandicapSize = 13;             // menu units, a local player's health handicap
constexpr float kListRow = 26, kListPad = 5;  // a list's rows, as the page's own but closer
constexpr float kNameSize = 17, kTagSize = 11;             // menu units, as the page's own names
// see-through, for the dancer behind
constexpr ImU32 kBoxes[] = {IM_COL32(84, 8, 8, 175), IM_COL32(24, 30, 104, 175)};  // Phoenix, MI6
constexpr ImU32 kBoxesBelow[] = {IM_COL32(52, 4, 6, 210), IM_COL32(12, 14, 62, 210)};
constexpr ImU32 kEdges[] = {IM_COL32(220, 40, 40, 255), IM_COL32(60, 90, 230, 255)};
constexpr ImU32 kFree = IM_COL32(58, 44, 26, 175), kFreeBelow = IM_COL32(30, 22, 12, 210);  // everyone for themselves
constexpr ImU32 kFreeEdge = IM_COL32(230, 150, 50, 255);
constexpr ImU32 kBar = IM_COL32(244, 198, 112, 150), kBarTrack = IM_COL32(0, 0, 0, 90);

// the wheel's and the radar's colours
constexpr ImU32 kBack = IM_COL32(16, 14, 12, 205);
constexpr ImU32 kRow = IM_COL32(48, 41, 34, 120);
constexpr ImU32 kOwnRow = IM_COL32(132, 100, 56, 150);
constexpr ImU32 kEdge = IM_COL32(120, 104, 86, 90);
constexpr ImU32 kText = IM_COL32(240, 234, 222, 255);
constexpr ImU32 kFaceFrame = IM_COL32(40, 70, 170, 255);  // the page's own faces sit in a blue edge
constexpr ImU32 kFaceFrames[] = {IM_COL32(170, 30, 30, 255), IM_COL32(40, 70, 170, 255)};  // Phoenix, MI6
constexpr ImU32 kSoft = IM_COL32(190, 180, 164, 255);
constexpr ImU32 kGold = IM_COL32(244, 198, 112, 255);
constexpr ImU32 kTeam[] = {IM_COL32(226, 62, 72, 255), IM_COL32(74, 128, 236, 255)};  // Phoenix, MI6
// the local lobby's controllers 1 to 4
constexpr ImU32 kPads[] = {IM_COL32(120, 200, 95, 255), IM_COL32(95, 165, 245, 255), IM_COL32(240, 110, 90, 255),
                           IM_COL32(240, 205, 80, 255)};
ImU32 PadColour(int pad) { return kPads[std::clamp(pad, 1, 4) - 1]; }

std::mutex g_lock;
Board g_board;

// what the wheel scrolls in the lobby: its two lists and the chat, on the display; drawn there lately
enum Scrolled { kLeftList, kRightList, kChat, kScrolled };
struct Scrollable {
    Area area{};
    int notches = 0;  // up, not yet taken
    size_t first = 0;  // the list's first row shown
};
std::mutex g_scroll_lock;
Scrollable g_scroll[kScrolled];
// where the lobby's rows and choices were drawn, for the host's clicks (g_scroll_lock)
struct Hit {
    Area area;
    int row, choice;
    float less = 0, more = 0;  // where a choice's "<" and ">" are, for a click that steps it down or up (0: none)
};
std::vector<Hit> g_hits;
bool g_host_picks = false;
struct Clicked {
    int row = -1, choice = -1;
    bool right = false;
    bool new_one = false;
    int step = 0;  // on a choice's "<": -1, its ">": 1
} g_clicked, g_hovered;
bool g_open = false;  // what can be done to the row picked is shown
const Row* g_rows_base = nullptr;  // the drawn board's, rows' index from their pointers
int g_picked = -1;
std::vector<int> g_cursors;  // rows the other controllers are on, marked as player 1's
Clock::time_point g_lobby_drawn;
bool g_shown = false;
Clock::time_point g_since, g_updated;

ImU32 Faded(ImU32 colour, float by) {
    auto alpha = ImU32(float(colour >> IM_COL32_A_SHIFT & 0xFF) * by);
    return (colour & ~IM_COL32_A_MASK) | alpha << IM_COL32_A_SHIFT;
}

// where on the panel things go, in pixels
class Panel {
public:
    Panel(const Board& board, float fade) : board_(board), fade_(fade), unit_(ui::Unit()) {
        ImVec2 display = ImGui::GetIO().DisplaySize;
        groups_ = board.teams && Has(0) && Has(1) ? 2 : 1;
        // two teams side by side, as the lobby's boxes have them: as high as the longer one
        width_ = groups_ == 2 ? kTeamsWidth : kWidth;
        span_ = width_;
        size_t rows = board.rows.size();
        if (groups_ == 2) rows = std::max(Count(0), Count(1));
        float high = kHead + (board.teams ? kTeamsHigh : 0) + kColumns + float(rows) * kRowHigh + kPad;
        // many players make the rows lower, a narrow window the panel narrower
        float top = 0, room = display.y, place = 0.42f;
        if (board.results) {
            top = kResultsTop * display.y, room = (kResultsBottom - kResultsTop) * display.y, place = 0.5f;
            unit_ *= kResultsLarger;
            if (!board.own.empty()) room -= (kOwnGap + OwnHigh()) * ui::Unit();
        } else {
            room *= 0.96f, top = (display.y - room) / 2;
        }
        // within the 4:3 middle the game's own pictures and menus keep to, on a wide screen too
        float within = std::min(display.x, display.y * 4.0f / 3.0f);
        unit_ = std::min(unit_, within * 0.96f / width_);
        tall_ = std::min(unit_, room / high);
        left_ = std::round((display.x - width_ * unit_) / 2);
        y_ = std::round(top + (room - high * tall_) * place);
        list_ = ImGui::GetForegroundDrawList();
        ImVec2 to{left_ + width_ * unit_, y_ + high * tall_};
        bottom_ = to.y;
        list_->AddRectFilled({left_, y_}, to, Faded(kBack, fade_), 6 * unit_);
        list_->AddRect({left_, y_}, to, Faded(kEdge, fade_), 6 * unit_);
    }

    void Draw() {
        Head();
        if (board_.teams) Teams();
        if (groups_ == 2) {
            // the first team on the left, under its name
            float top = y_, half = width_ / 2;
            size_t most = std::max(Count(0), Count(1));
            for (int side = 0; side < 2; side++) {
                y_ = top, from_ = float(side) * half, span_ = half;
                Columns();
                int team = side == 0 ? board_.first : 1 - board_.first;
                Rows([&](const Row& r) { return r.team == team; });
            }
            from_ = 0, span_ = width_;
            y_ = top + (kColumns + float(most) * kRowHigh) * tall_;
        } else {
            Columns();
            Rows([](const Row&) { return true; });
        }
        if (!board_.own.empty()) OwnStats();
    }

private:
    bool Points() const { return !board_.points.empty(); }
    bool Has(int team) const {
        return std::ranges::any_of(board_.rows, [&](const Row& r) { return r.team == team; });
    }
    size_t Count(int team) const {
        return size_t(std::ranges::count_if(board_.rows, [&](const Row& r) { return r.team == team; }));
    }
    float X(float at) const { return left_ + at * unit_; }
    void Text(Letters letters, float x, float y, ImU32 colour, const std::string& text, ui::Side side = ui::Side::Left) {
        ui::Text(list_, letters, x, y, Faded(colour, fade_), text, side);
    }

    void Head() {
        float y = y_ + kHead * tall_ * 0.52f;
        Text(Letters::Body, X(kPad), y, kGold, board_.mode);
        float wide = ui::Width(Letters::Body, board_.mode);
        Text(Letters::Small, X(kPad) + wide + 16 * unit_, y + 2 * unit_, kSoft, board_.map);
        Text(Letters::Body, X(width_ - kPad), y, kText, board_.time, ui::Side::Right);
        y_ += kHead * tall_;
        list_->AddLine({X(kPad), y_}, {X(width_ - kPad), y_}, Faded(kEdge, fade_));
    }

    // the first team's on the left, as its players are above the others
    void Teams() {
        float y = y_ + kTeamsHigh * tall_ / 2;
        for (int side = 0; side < 2; side++) {
            int team = side == 0 ? board_.first : 1 - board_.first;
            float towards = side == 0 ? -1.0f : 1.0f;
            float middle = X(width_ / 2);
            ui::Side text = side == 0 ? ui::Side::Right : ui::Side::Left;
            Text(Letters::Large, middle + towards * 30 * unit_, y, kText, std::to_string(board_.team[team].score), text);
            float wide = ui::Width(Letters::Large, std::to_string(board_.team[team].score));
            float at = 30 * unit_ + wide + 22 * unit_, emblem = kEmblem * tall_;
            if (ui::DrawFace(list_, kEmblems + uint32_t(team), middle + towards * at - (side == 0 ? emblem : 0), y - emblem / 2,
                             Faded(IM_COL32_WHITE, fade_), emblem))
                at += emblem + 14 * unit_;
            Text(Letters::Body, middle + towards * at, y, kTeam[team], board_.team[team].name, text);
            Text(Letters::Small, X(side == 0 ? kPad : width_ - kPad), y, kSoft, board_.team[team].note,
                 side == 0 ? ui::Side::Left : ui::Side::Right);
        }
        Text(Letters::Body, X(width_ / 2), y, kSoft, "-", ui::Side::Middle);
        y_ += kTeamsHigh * tall_;
    }

    // within the column of rows drawn now: all of the panel, or a team's half
    float Column(int from_right) const { return X(from_ + span_ - kPad - 14 - float(from_right) * kColumnWide); }
    float In(float at) const { return X(from_ + at); }

    void Columns() {
        float y = y_ + kColumns * tall_ * 0.56f;
        auto with_icon = [&](int column, uint32_t icon, const std::string& text) {
            Text(Letters::Small, Column(column), y, kSoft, text, ui::Side::Right);
            float side = std::min(kIcon * unit_, kColumns * tall_);
            ui::DrawFace(list_, icon, Column(column) - ui::Width(Letters::Small, text) - side - 7 * unit_, y - side / 2,
                         Faded(kSoft, fade_), side);
        };
        with_icon(0, kDeathsIcon, game::PanelText("DEATHS"));
        with_icon(1, kKillsIcon, game::PanelText("KILLS"));
        if (Points()) Text(Letters::Small, Column(2), y, kSoft, board_.points, ui::Side::Right);
        y_ += kColumns * tall_;
    }

    template <class F>
    void Rows(F wanted) {
        for (const Row& row : board_.rows)
            if (wanted(row)) One(row);
    }

    void One(const Row& row) {
        constexpr float kGap = 4;
        float top = std::round(y_), bottom = std::round(y_ + (kRowHigh - kGap) * tall_), y = (top + bottom) / 2;
        float own_fade = fade_;
        if (row.gone) fade_ *= 0.45f;
        list_->AddRectFilled({In(kPad), top}, {In(span_ - kPad), bottom}, Faded(row.own ? kOwnRow : kRow, fade_), 3 * unit_);
        if (row.team >= 0)
            list_->AddRectFilled({In(kPad), top}, {In(kPad + kSideWide), bottom}, Faded(kTeam[row.team & 1], fade_), 3 * unit_);
        Text(Letters::Body, In(kPad + kRankAt), y, kSoft, std::to_string(row.rank), ui::Side::Middle);
        float face = std::min(ui::FaceSide(), bottom - top);
        ui::DrawFace(list_, row.character, In(kPad + kFaceAt) + (ui::FaceSide() - face) / 2, y - face / 2,
                     Faded(IM_COL32_WHITE, fade_), face);
        float most = Column(Points() ? 2 : 1) - In(kPad + kNameAt) - 96 * unit_;
        constexpr float kToMark = 12;
        std::string bot = row.bot ? game::PanelText("BOT") : "";
        float marks = 0;
        for (const std::string& text : {bot, row.mark})
            if (!text.empty()) marks += ui::Width(Letters::Small, text) + kToMark * unit_;
        constexpr float kMarkIcon = 24;
        if (row.carry != Row::Carry::None) marks += (kMarkIcon + kToMark) * unit_;
        std::string name = ui::Cut(Letters::Body, row.name, most - marks);
        Text(Letters::Body, In(kPad + kNameAt), y, kText, name);
        float at = In(kPad + kNameAt) + ui::Width(Letters::Body, name) + kToMark * unit_;
        Text(Letters::Small, at, y + 2 * unit_, kSoft, bot);
        if (!bot.empty()) at += ui::Width(Letters::Small, bot) + kToMark * unit_;
        Text(Letters::Small, at, y + 2 * unit_, kGold, row.mark);
        if (!row.mark.empty()) at += ui::Width(Letters::Small, row.mark) + kToMark * unit_;
        if (row.carry != Row::Carry::None) Carried(row, std::round(at), y, std::round(std::min(kMarkIcon * unit_, bottom - top)));
        Text(Letters::Body, Column(0), y, kText, std::to_string(row.deaths), ui::Side::Right);
        Text(Letters::Body, Column(1), y, kText, std::to_string(row.kills), ui::Side::Right);
        if (Points()) Text(Letters::Body, Column(2), y, kGold, std::to_string(row.score), ui::Side::Right);
        fade_ = own_fade;
        y_ += kRowHigh * tall_;
    }

    // what a row carries: the data drive as the HUD has it, the others drawn here
    void Carried(const Row& row, float x, float y, float s) {
        using Carry = Row::Carry;
        if (row.carry == Carry::Drive) {
            ui::DrawFace(list_, kDriveIcon, x, std::round(y - s / 2), Faded(IM_COL32_WHITE, fade_), s);
            return;
        }
        float line = std::max(1.5f, 2.2f * unit_);
        ImU32 shadow = Faded(IM_COL32(0, 0, 0, 160), fade_);
        auto at = [&](float u, float v) { return ImVec2{x + u * s, y + v * s}; };
        if (row.carry == Carry::Flag) {  // the other side's, on its pole
            ImU32 c = Faded(row.team >= 0 ? kTeam[1 - (row.team & 1)] : kGold, fade_);
            list_->AddLine(at(0.22f, -0.46f), at(0.22f, 0.48f), Faded(kText, fade_), line);
            list_->AddTriangleFilled(at(0.26f, -0.46f), at(0.92f, -0.24f), at(0.26f, -0.02f), c);
            list_->AddTriangle(at(0.26f, -0.46f), at(0.92f, -0.24f), at(0.26f, -0.02f), shadow, 1);
        } else if (row.carry == Carry::Key) {
            ImU32 c = Faded(kGold, fade_);
            list_->AddCircle(at(0.27f, 0), 0.19f * s, c, 16, line);
            list_->AddLine(at(0.46f, 0), at(0.96f, 0), c, line);
            list_->AddLine(at(0.78f, 0), at(0.78f, 0.22f), c, line);
            list_->AddLine(at(0.93f, 0), at(0.93f, 0.26f), c, line);
        } else if (row.carry == Carry::Crystal) {
            ImVec2 p[] = {at(0.5f, -0.46f), at(0.86f, -0.08f), at(0.5f, 0.46f), at(0.14f, -0.08f)};
            list_->AddConvexPolyFilled(p, 4, Faded(IM_COL32(130, 220, 245, 255), fade_));
            list_->AddLine(p[3], p[1], Faded(IM_COL32(230, 250, 255, 255), fade_), 1);
            list_->AddPolyline(p, 4, shadow, ImDrawFlags_Closed, 1);
        } else if (row.carry == Carry::Hill) {
            list_->AddTriangleFilled(at(0.04f, 0.42f), at(0.5f, -0.36f), at(0.96f, 0.42f), Faded(kGold, fade_));
        }
    }

    float OwnHigh() const { return board_.own.size() == 1 ? kOwnHigh : kOwnEach * float(board_.own.size()); }

    void OwnStats() {
        float unit = ui::Unit(), top = std::round(bottom_ + kOwnGap * unit), each = OwnHigh() * unit / float(board_.own.size());
        ImVec2 from{left_, top}, to{left_ + width_ * unit_, top + OwnHigh() * unit};
        list_->AddRectFilled(from, to, Faded(kBack, fade_), 6 * unit_);
        list_->AddRect(from, to, Faded(kEdge, fade_), 6 * unit_);
        for (size_t i = 0; i < board_.own.size(); i++) OwnLine(board_.own[i], top + each * (float(i) + 0.5f));
    }

    void OwnLine(const Own& own, float y) {
        constexpr float kToValue = 12, kToIcon = 8;
        float unit = ui::Unit(), gap = kToValue * unit, icon = own.weapon.name.empty() ? 0 : wheel::IconWidth(kOwnIcon * unit);
        struct Cell {
            std::string label, value;
            float icon;
        };
        const std::string none = "-";
        Cell cells[] = {{game::PanelText("ACCURACY"), own.accuracy < 0 ? none : std::to_string(own.accuracy) + "%", 0},
                        {game::PanelText("FAVOURITE WEAPON"), icon ? own.weapon.name : none, icon ? icon + kToIcon * unit : 0},
                        {game::PanelText("LONGEST KILL STREAK"), std::to_string(own.streak), 0}};
        float at = X(kPad), end = X(width_ - kPad);
        if (board_.own.size() > 1) {
            constexpr float kNameWide = 150;
            Text(Letters::Body, at, y, kText, ui::Cut(Letters::Body, own.name, (kNameWide - kToValue) * unit_));
            at += kNameWide * unit_;
        }
        auto wide = [&](const Cell& c) {
            return ui::Width(Letters::Small, c.label) + gap + c.icon + ui::Width(Letters::Body, c.value);
        };
        float room = end - at;
        for (const Cell& c : cells) room -= wide(c);
        if (room < 2 * gap) cells[1].value = ui::Cut(Letters::Body, cells[1].value, ui::Width(Letters::Body, cells[1].value) + room - 2 * gap);
        room = end - at;
        for (const Cell& c : cells) room -= wide(c);
        for (const Cell& c : cells) {
            Text(Letters::Small, at, y + unit, kSoft, c.label);
            float value = at + ui::Width(Letters::Small, c.label) + gap;
            if (c.icon) wheel::DrawItemIcon(list_, value, y, kOwnIcon * unit, own.weapon, Faded(kText, fade_));
            Text(Letters::Body, value + c.icon, y, kGold, c.value);
            at += wide(c) + room / 2;
        }
    }

    const Board& board_;
    float bottom_ = 0;
    float fade_, unit_, tall_ = 1, left_ = 0, y_ = 0;
    float width_ = kWidth;          // the panel's, in units
    float from_ = 0, span_ = kWidth;  // the column of rows drawn now, from the panel's left, in units
    int groups_ = 1;
    ImDrawList* list_ = nullptr;
};

// who is to play: by team in two boxes, MI6's on the left, or in one box with the people on the left and the bots on
// the right; the chat has a box of its own under them. The wheel over a list or the chat scrolls it.
bool ChatOn() {
    constexpr uint32_t kChatOff = 2;
    return lan::On() && game::Opt().text_chat != kChatOff;
}
// the chat's box, or the strip of hints in its place, as the page's are cut short for it by its height and a gap
// what the foot of the lobby takes under the lists: the chat's box, else online the strip of hints; the local lobby has neither
float FootHigh() { return ChatOn() ? kChatHigh + kChatGap : lan::On() ? kStripHigh + kChatGap : 0; }

int TakeNotches(Scrolled which, const Area& area) {
    std::lock_guard lock(g_scroll_lock);
    g_scroll[which].area = area;
    return std::exchange(g_scroll[which].notches, 0);
}

void DrawScrollBar(ImDrawList* list, const Area& at, size_t first, size_t shown, size_t all, float fade) {
    if (shown >= all) return;
    float unit = ui::Unit(), wide = std::max(2.0f, 4 * unit), x = at.right - wide;
    list->AddRectFilled({x, at.top}, {at.right, at.bottom}, Faded(kBarTrack, fade), wide / 2);
    float high = at.bottom - at.top, top = at.top + high * float(first) / float(all);
    float bottom = at.top + high * float(first + shown) / float(all);
    list->AddRectFilled({x, top}, {at.right, std::max(bottom, top + 6 * unit)}, Faded(kBar, fade), wide / 2);
}

// a name in the menus' own letters at the size the page's own rows had them, else in the accented ones
void RowText(ImDrawList* list, float x, float y, float size, uint32_t colour, const std::string& text, bool right = false) {
    bool plain = std::all_of(text.begin(), text.end(), [](char c) { return c >= ' ' && c <= '~'; });
    ImFont* font = ui::Font(plain ? Letters::Large : Letters::Body);
    float wide = font->CalcTextSizeA(size, FLT_MAX, 0, text.c_str()).x;
    ImVec2 at{std::round(right ? x - wide : x), std::round(y - size / 2)};
    float shadow = std::max(1.0f, size / 12);
    list->AddText(font, size, {at.x + shadow, at.y + shadow}, IM_COL32(0, 0, 0, (colour >> IM_COL32_A_SHIFT & 0xFF) * 3 / 4),
                  text.c_str());
    list->AddText(font, size, at, colour, text.c_str());
}

// a list's rows in one of the page's boxes, as the page's own were: a framed face and the name beside it, no bars;
// as many as fit from the one scrolled to. The box is the game's; a team's emblem stands for its name on the title bar.
void DrawList(ImDrawList* list, Scrolled which, const Area& box, const std::vector<const Row*>& rows, float scale,
              float fade, const std::string& title, ImU32 title_colour, uint32_t emblem, ImU32 above, ImU32 below, ImU32 edge, ImU32 frame) {
    float pad = std::round(kListPad * scale), high = kListRow * scale;
    // the box in its colours under the page's title bar, its edge over the page's own
    float head = std::round(24 * scale);
    list->AddRectFilledMultiColor({box.left, box.top}, {box.right, box.bottom}, Faded(above, fade), Faded(above, fade),
                                  Faded(below, fade), Faded(below, fade));
    float edge_wide = std::max(1.0f, std::round(1.2f * scale));
    list->AddRect({box.left - edge_wide, box.top - head - edge_wide}, {box.right + edge_wide, box.bottom + edge_wide},
                  Faded(edge, fade), 0, 0, edge_wide);
    // the title: emblem and name on the left, how many on the right
    float x = box.left + 6 * scale, y = box.top - head / 2;
    if (emblem) {
        float side = std::round(20 * scale);
        ui::DrawFace(list, emblem, x, std::round(y - side / 2), Faded(IM_COL32_WHITE, fade), side);
        x += side + 6 * scale;
    }
    RowText(list, x, y, kNameSize * scale, Faded(title_colour, fade), title);
    RowText(list, box.right - 8 * scale, y, kNameSize * scale, Faded(kGold, fade), std::to_string(rows.size()), true);
    Area rows_at{box.left + pad, box.top + pad, box.right - pad, box.bottom - pad};
    size_t shown = std::max<size_t>(1, size_t((rows_at.bottom - rows_at.top) / high));
    size_t most = rows.size() > shown ? rows.size() - shown : 0;
    int notches = TakeNotches(which, {box.left, box.top, box.right, box.bottom});
    size_t first;
    {
        std::lock_guard lock(g_scroll_lock);
        long long at = (long long)g_scroll[which].first - notches;
        g_scroll[which].first = first = size_t(std::clamp<long long>(at, 0, (long long)most));
    }
    float name_size = kNameSize * scale, tag_size = kTagSize * scale;
    if (rows.empty()) return RowText(list, rows_at.left + 4 * scale, rows_at.top + high / 2, tag_size, Faded(kSoft, fade), game::PanelText("NONE"));
    float bar = rows.size() > shown ? 8 * scale : 0;
    for (size_t i = 0; i < rows.size(); i++) {  // the one the host picked comes into view
        if (rows[i] - g_rows_base != g_picked) continue;
        std::lock_guard lock(g_scroll_lock);
        if (i < first) g_scroll[which].first = first = i;
        if (i >= first + shown) g_scroll[which].first = first = i - shown + 1;
    }
    for (size_t i = first; i < rows.size() && i < first + shown; i++) {
        const Row& row = *rows[i];
        float top = std::round(rows_at.top + float(i - first) * high);
        Area row_at{rows_at.left, top - 2 * scale, rows_at.right - bar, std::round(top + high - 2 * scale)};
        const int at_row = int(rows[i] - g_rows_base);
        {
            std::lock_guard lock(g_scroll_lock);
            g_hits.push_back({row_at, at_row, -1});
        }
        // player 1's row and the other controllers' own, all alike
        bool marked = at_row == g_picked || std::ranges::find(g_cursors, at_row) != g_cursors.end();
        if (marked)
            list->AddRectFilled({row_at.left, row_at.top}, {row_at.right, row_at.bottom}, Faded(IM_COL32(230, 170, 60, 70), fade), 2 * scale);
        // a square face in its frame, inside the row's outline with room around it
        float line = std::max(1.0f, std::round(scale)), inset = std::round(3 * scale);
        float face = row_at.bottom - row_at.top - 2 * inset, y = (row_at.top + row_at.bottom) / 2;
        float x = row_at.left + inset + line, face_top = row_at.top + inset;
        list->AddRectFilled({x - line, face_top - line}, {x + face + line, face_top + face + line}, Faded(frame, fade));
        ui::DrawFaceMiddle(list, row.character, x, face_top, face, face, Faded(IM_COL32_WHITE, fade));
        list->AddRect({x - line, face_top - line}, {x + face + line, face_top + face + line}, Faded(frame, fade), 0, 0, line);
        if (marked)
            list->AddRect({row_at.left, row_at.top}, {row_at.right, row_at.bottom}, Faded(kGold, fade), 2 * scale, 0, line);
        float name = x + face + line + 8 * scale, end = rows_at.right - bar - 4 * scale;
        if (row.bars > 0) {  // as a phone's signal, at the end
            float step = std::round(3 * scale), foot = top + face - 7 * scale, bars_x = end - 4 * step;
            ImU32 lit = row.bars >= 3 ? IM_COL32(70, 160, 60, 255) : row.bars == 2 ? IM_COL32(190, 150, 40, 255) : IM_COL32(180, 50, 40, 255);
            for (int b = 0; b < 4; b++) {
                float bx = bars_x + float(b) * step, bh = std::round(float(5 + 2 * b) * scale);
                ImU32 colour = b < row.bars ? lit : IM_COL32(0, 0, 0, 110);
                list->AddRectFilled({bx, foot - bh}, {bx + step - std::max(1.0f, scale), foot}, Faded(colour, fade));
            }
            end = bars_x - 8 * scale;
        }
        if (row.pad > 0) {  // whose controller, in a frame of its colour, ending where a bot's tag ends
            std::string tag = "P" + std::to_string(row.pad);
            float tag_wide = ui::Font(Letters::Large)->CalcTextSizeA(tag_size, FLT_MAX, 0, tag.c_str()).x;
            float margin = std::round(3 * scale), half = std::round(tag_size / 2 + scale), line = std::max(1.0f, std::round(scale));
            // the letters stay in line with the row's others: the frame lies round what is seen of them, not round their line
            float middle = y, before = 0, after = 0;
            ImFont* font = ui::Font(Letters::Large);
            const ImFontGlyph *first = font->FindGlyph('P'), *last = font->FindGlyph(ImWchar(tag.back()));
            if (first && last) {
                const float share = tag_size / font->FontSize;
                middle = std::round(y - tag_size / 2) + (first->Y0 + first->Y1) / 2 * share;
                before = first->X0 * share, after = (last->AdvanceX - last->X1) * share;
            }
            const float letters = std::round(end - margin - tag_wide);  // RowText's
            ImVec2 from{std::round(letters + before - margin), std::round(middle - half)}, to{std::round(letters + tag_wide - after + margin), std::round(middle + half)};
            list->AddRectFilled(from, to, Faded(IM_COL32(0, 0, 0, 90), fade), 2 * scale);
            list->AddRect(from, to, Faded(PadColour(row.pad), fade), 2 * scale, 0, line);
            RowText(list, end - margin, y, tag_size, Faded(PadColour(row.pad), fade), tag, true);
            end = from.x - 8 * scale;
        }
        if (!row.handicap.empty()) {  // a plain cross as tall as the number's figures beside it, on their middle
            float size = kHandicapSize * scale;
            ImFont* font = ui::Font(Letters::Large);
            RowText(list, end, y, size, Faded(kSoft, fade), row.handicap, true);
            end -= font->CalcTextSizeA(size, FLT_MAX, 0, row.handicap.c_str()).x + 4 * scale;
            float text_top = std::round(y - size / 2), top = text_top + size * 0.15f, bottom = text_top + size * 0.85f;  // RowText's
            if (const ImFontGlyph* figure = font->FindGlyph('0')) {
                float share = size / font->FontSize;
                top = text_top + figure->Y0 * share;
                bottom = text_top + figure->Y1 * share;
            }
            float side = std::round(bottom - top), arm = std::max(2.0f, std::round(side / 3));
            if (int(side - arm) % 2) side += 1;  // the bars on whole pixels in the middle
            float x0 = std::round(end - side), y0 = std::round((top + bottom - side) / 2), mid = (side - arm) / 2;
            ImU32 green = Faded(IM_COL32(64, 196, 92, 255), fade);
            list->AddRectFilled({x0 + mid, y0}, {x0 + mid + arm, y0 + side}, green);
            list->AddRectFilled({x0, y0 + mid}, {x0 + side, y0 + mid + arm}, green);
            end = x0 - 8 * scale;
        }
        std::string bot = row.bot ? game::PanelText("BOT") : row.muted ? game::PanelText("MUTED") : "";
        if (!bot.empty()) RowText(list, end, y, tag_size, Faded(kSoft, fade), bot, true);
        float room = end - name - (bot.empty() ? 0 : ui::Font(Letters::Large)->CalcTextSizeA(tag_size, FLT_MAX, 0, bot.c_str()).x + 8 * scale);
        std::string shown_name = row.name;
        while (!shown_name.empty() && ui::Font(Letters::Large)->CalcTextSizeA(name_size, FLT_MAX, 0, shown_name.c_str()).x > room)
            shown_name.pop_back();
        RowText(list, name, y, name_size, Faded(row.own ? kGold : kText, fade), shown_name);
    }
    DrawScrollBar(list, {rows_at.right - 4 * scale, rows_at.top, rows_at.right, rows_at.bottom}, first, shown, rows.size(), fade);
}

// what the host can do to the row it picked, in a box under it, or over it near the foot
// smaller than the rows' names, so that the box keeps clear of the rows around the one it is for
constexpr float kChoiceSize = 13, kChoiceHigh = 18, kChoiceMargin = 9;

bool RowArea(int picked, Area& row) {
    std::lock_guard lock(g_scroll_lock);
    auto at = std::ranges::find_if(g_hits, [&](const Hit& h) { return h.row == picked && h.choice < 0; });
    if (at == g_hits.end()) return false;
    row = at->area;
    return true;
}

// where a row's list goes: player 1's hangs at the row's left, the other controllers' at its right; below the row
// unless that runs into the foot, or (for another controller) into player 1's open list, then above it
Area ChoicesArea(const Area& row, const std::vector<std::string>& choices, bool lead, const Area* avoid) {
    float scale = ImGui::GetIO().DisplaySize.y / kMenuHigh, high = std::round(kChoiceHigh * scale), pad = std::round(3 * scale);
    float size = std::round(kChoiceSize * scale), wide = 0;
    for (const std::string& c : choices) wide = std::max(wide, ui::Font(Letters::Large)->CalcTextSizeA(size, FLT_MAX, 0, c.c_str()).x);
    wide += 2 * kChoiceMargin * scale;
    float all = high * float(choices.size()) + 2 * pad;
    float left = std::round(lead ? row.left + 40 * scale : row.right - wide - 40 * scale);
    float foot = (kBoxBottom - FootHigh()) * scale;  // over the chat's box or the strip, not under it
    Area below{left, row.bottom + scale, left + wide, row.bottom + scale + all};
    Area above{left, row.top - all - scale, left + wide, row.top - scale};
    auto meets = [&](const Area& x) {
        return avoid && x.left < avoid->right && avoid->left < x.right && x.top < avoid->bottom && avoid->top < x.bottom;
    };
    if (below.bottom > foot || (meets(below) && !meets(above))) return above;
    return below;
}

void DrawChoices(ImDrawList* list, int picked, const std::vector<std::string>& choices, int chosen, ImU32 edge, bool hits,
                 float fade, const Area* avoid = nullptr) {
    if (hits && (chosen < 0 || choices.empty())) return;
    Area row{};
    if (!RowArea(picked, row)) return;
    if (chosen < 0 || choices.empty()) return;
    float scale = ImGui::GetIO().DisplaySize.y / kMenuHigh, high = std::round(kChoiceHigh * scale), pad = std::round(3 * scale);
    float size = std::round(kChoiceSize * scale);
    Area box = ChoicesArea(row, choices, hits, avoid);
    list->AddRectFilled({box.left, box.top}, {box.right, box.bottom}, Faded(IM_COL32(20, 14, 8, 245), fade), 3 * scale);
    list->AddRect({box.left, box.top}, {box.right, box.bottom}, Faded(edge, fade), 3 * scale, 0, std::max(1.0f, scale));
    for (size_t i = 0; i < choices.size(); i++) {
        float y = box.top + pad + high * float(i);
        Area at{box.left, y, box.right, y + high};
        if (int(i) == chosen)
            list->AddRectFilled({at.left + pad, at.top}, {at.right - pad, at.bottom}, Faded(IM_COL32(230, 170, 60, 90), fade), 2 * scale);
        RowText(list, at.left + kChoiceMargin * scale, y + high / 2, size, Faded(int(i) == chosen ? kGold : kText, fade), choices[i]);
        if (!hits) continue;
        Hit hit{at, picked, int(i)};
        size_t less = choices[i].find("< "), more = choices[i].rfind(" >");
        if (less != std::string::npos && more != std::string::npos && more > less) {  // the arrows' middles
            ImFont* font = ui::Font(Letters::Large);
            auto x = [&](size_t n) { return font->CalcTextSizeA(size, FLT_MAX, 0, choices[i].c_str(), choices[i].c_str() + n).x; };
            float left = at.left + kChoiceMargin * scale;
            hit.less = left + (x(less) + x(less + 1)) / 2;
            hit.more = left + (x(more + 1) + x(more + 2)) / 2;
        }
        std::lock_guard lock(g_scroll_lock);
        g_hits.push_back(hit);
    }
}

void DrawChoices(ImDrawList* list, const Board& board, float fade) {
    Area lead{}, *avoid = nullptr;
    if (board.choice >= 0 && !board.choices.empty() && RowArea(board.picked, lead)) {
        lead = ChoicesArea(lead, board.choices, true, nullptr);
        avoid = &lead;
    }
    for (const Board::Open& open : board.others)
        DrawChoices(list, open.row, open.choices, open.choice, kFreeEdge, false, fade, avoid);
    DrawChoices(list, board.picked, board.choices, board.choice, kFreeEdge, true, fade);
}

// the hints, in a strip where the network's lobby has its chat: the local lobby's, and the network's with no chat
void DrawStrip(ImDrawList* list, const Board& board, float fade) {
    if (ChatOn() || (board.hint.empty() && board.hint_right.empty())) return;
    ImVec2 display = ImGui::GetIO().DisplaySize;
    float scale = display.y / kMenuHigh, left = (display.x - kMenuWide * scale) / 2, unit = ui::Unit();
    Area at{std::round(left + kBoxLeft[0] * scale), std::round((kBoxBottom - kStripHigh) * scale),
            std::round(left + (kBoxLeft[1] + kBoxWide) * scale), std::round(kBoxBottom * scale)};
    list->AddRectFilled({at.left, at.top}, {at.right, at.bottom}, Faded(IM_COL32(16, 14, 12, 215), fade));
    list->AddRect({at.left, at.top}, {at.right, at.bottom}, Faded(IM_COL32(244, 198, 112, 150), fade));
    float middle = (at.top + at.bottom) / 2;
    if (!board.hint.empty()) ui::Text(list, Letters::Small, at.left + 8 * unit, middle, Faded(kSoft, fade), board.hint);
    if (!board.hint_right.empty())
        ui::Text(list, Letters::Small, at.right - 8 * unit, middle, Faded(kSoft, fade), board.hint_right, ui::Side::Right);
}

std::string OptionsHint(bool host) {
    if (!host) return {};
    std::string key = input::KeyboardActive() ? input::FirstKey("menu_x") : "X";
    return key.empty() ? std::string() : key + ": " + game::PanelText("PLAYER OPTIONS");
}

void DrawLobby(const Board& given, float fade) {
    Board board = given;
    if (lan::On() && !ChatOn() && board.hint_right.empty()) board.hint_right = OptionsHint(board.host);  // the chat's foot had it
    ImDrawList* list = ImGui::GetForegroundDrawList();
    ImVec2 display = ImGui::GetIO().DisplaySize;
    float scale = display.y / kMenuHigh, left = (display.x - kMenuWide * scale) / 2;
    float bottom = std::round((kBoxBottom - FootHigh()) * scale), top = std::round(kBoxTop * scale);
    {
        std::lock_guard lock(g_scroll_lock);
        g_lobby_drawn = Clock::now();
    }
    auto box = [&](float from, float to) {
        return Area{std::round(left + from * scale), top, std::round(left + to * scale), bottom};
    };
    {
        std::lock_guard lock(g_scroll_lock);
        g_hits.clear();
        g_host_picks = board.host;
    }
    g_rows_base = board.rows.data();
    g_picked = board.picked;
    g_cursors.clear();
    for (const Board::Open& open : board.others) g_cursors.push_back(open.row);
    {
        std::lock_guard lock(g_scroll_lock);
        g_open = board.choice >= 0 && !board.choices.empty();
    }
    std::vector<const Row*> sides[2];
    if (board.teams) {
        for (int side = 0; side < 2; side++) {
            int team = 1 - side;  // MI6 on the left
            for (const Row& row : board.rows)
                if (row.team == team) sides[side].push_back(&row);
            DrawList(list, Scrolled(side), box(kBoxLeft[side], kBoxLeft[side] + kBoxWide), sides[side], scale, fade,
                     team ? "MI6" : "Phoenix", kTeam[team], kEmblems + uint32_t(team), kBoxes[team], kBoxesBelow[team], kEdges[team],
                     kFaceFrames[team]);
        }
        DrawStrip(list, board, fade);
        return DrawChoices(list, board, fade);
    }
    // everyone for themselves: one list across both boxes, the people first, then the bots by their characters' names
    for (const Row& row : board.rows) sides[0].push_back(&row);
    DrawList(list, kLeftList, box(kBoxLeft[0], kBoxLeft[1] + kBoxWide), sides[0], scale, fade, game::PanelText("Players"),
             kGold, 0, kFree, kFreeBelow, kFreeEdge, kFreeEdge);
    DrawStrip(list, board, fade);
    DrawChoices(list, board, fade);
}

}  // namespace

void Show(Board board) {
    ui::Want();
    std::lock_guard lock(g_lock);
    g_board = std::move(board);
    g_updated = Clock::now();
    if (!g_shown) g_since = g_updated;
    g_shown = true;
}

void Hide() {
    std::lock_guard lock(g_lock);
    g_shown = false;
}

bool OverPlay() {
    std::lock_guard lock(g_lock);
    return g_shown && !g_board.results && !g_board.lobby;
}

bool ChatRoom(Area& area) {
    {
        std::lock_guard lock(g_lock);
        bool there = g_shown && Clock::now() - g_updated <= std::chrono::duration<double>(kShownSeconds);
        if (!there || !g_board.lobby || !ChatOn()) return false;
    }
    ImVec2 display = ImGui::GetIO().DisplaySize;
    float scale = display.y / kMenuHigh, left = (display.x - kMenuWide * scale) / 2;
    area = {std::round(left + kBoxLeft[0] * scale), std::round((kBoxBottom - kChatHigh) * scale),
            std::round(left + (kBoxLeft[1] + kBoxWide) * scale), std::round(kBoxBottom * scale)};
    return true;
}

float LobbyChatCut() { return FootHigh(); }

int TakeChatScroll(const Area& area) { return TakeNotches(kChat, area); }

bool Wheel(float x, float y, int notches) {
    std::lock_guard lock(g_scroll_lock);
    if (Clock::now() - g_lobby_drawn > std::chrono::duration<double>(kShownSeconds)) return false;
    for (Scrollable& s : g_scroll) {
        if (x < s.area.left || x >= s.area.right || y < s.area.top || y >= s.area.bottom) continue;
        s.notches += notches;
        return true;
    }
    return false;
}

bool LobbyUp() {
    std::lock_guard lock(g_scroll_lock);
    return Clock::now() - g_lobby_drawn <= std::chrono::duration<double>(kShownSeconds);
}

namespace {
const Hit* HitAt(float x, float y) {  // g_scroll_lock held
    const Hit* hit = nullptr;
    for (const Hit& h : g_hits)  // the choices are drawn last, over the rows
        if (x >= h.area.left && x < h.area.right && y >= h.area.top && y < h.area.bottom) hit = &h;
    if (hit && !g_open && hit->choice >= 0) return nullptr;
    // while the choices are open the rows under them take nothing
    if (hit && g_open && hit->choice < 0) {
        for (const Hit& h : g_hits)
            if (h.choice >= 0 && x >= h.area.left && x < h.area.right && y >= h.area.top && y < h.area.bottom) return &h;
    }
    return hit;
}
}  // namespace

bool Click(float x, float y, bool right) {
    std::lock_guard lock(g_scroll_lock);
    if (!g_host_picks || Clock::now() - g_lobby_drawn > std::chrono::duration<double>(kShownSeconds)) return false;
    const Hit* hit = HitAt(x, y);
    if (hit && hit->choice >= 0 && right) hit = nullptr;  // a choice is done by the left button
    if (!hit && !g_open) return false;
    int step = 0;
    if (hit && hit->less) {  // the arrows take a click a little to either side of them
        float reach = 14 * ImGui::GetIO().DisplaySize.y / kMenuHigh;
        if (std::abs(x - hit->less) <= reach) step = -1;
        else if (std::abs(x - hit->more) <= reach || x > hit->more) step = 1;
    }
    g_clicked = {hit ? hit->row : -1, hit ? hit->choice : -1, right, true, step};
    return true;
}

bool TakeClick(int& row, int& choice, bool& right) {
    std::lock_guard lock(g_scroll_lock);
    if (!std::exchange(g_clicked.new_one, false)) return false;
    row = g_clicked.row;
    choice = g_clicked.choice;
    right = g_clicked.right;
    return true;
}

int ClickStep() {
    std::lock_guard lock(g_scroll_lock);
    return g_clicked.step;
}

void Hover(float x, float y) {
    std::lock_guard lock(g_scroll_lock);
    if (!g_host_picks || Clock::now() - g_lobby_drawn > std::chrono::duration<double>(kShownSeconds)) return;
    const Hit* hit = HitAt(x, y);
    if (!hit) {  // off them, so coming back onto the same one counts again
        g_hovered.row = g_hovered.choice = -2;
        return;
    }
    if (hit->row == g_hovered.row && hit->choice == g_hovered.choice) return;
    g_hovered = {hit->row, hit->choice, false, true};
}

bool TakeHover(int& row, int& choice) {
    std::lock_guard lock(g_scroll_lock);
    if (!std::exchange(g_hovered.new_one, false)) return false;
    row = g_hovered.row;
    choice = g_hovered.choice;
    return true;
}

std::string LobbyHint() {
    std::lock_guard lock(g_scroll_lock);
    if (Clock::now() - g_lobby_drawn > std::chrono::duration<double>(kShownSeconds)) return {};
    return OptionsHint(g_host_picks);
}

void Draw() {
    Board board;
    float age;
    {
        std::lock_guard lock(g_lock);
        Clock::time_point now = Clock::now();
        if (!g_shown || now - g_updated > std::chrono::duration<double>(kShownSeconds)) return;
        age = std::chrono::duration<float>(now - g_since).count();
        board = g_board;
    }
    if (!ui::Ready()) return;
    float fade = std::clamp(age / kAppears, 0.0f, 1.0f);
    if (board.lobby) DrawLobby(board, fade);
    else Panel(board, fade).Draw();
}

}  // namespace scoreboard
