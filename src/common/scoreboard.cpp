#include "common/scoreboard.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <mutex>
#include <utility>

#include <imgui.h>

#include "common/lan.h"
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
constexpr float kWidth = 880, kPad = 26, kHead = 58, kTeamsHigh = 88, kColumns = 34, kRowHigh = 52, kGroupGap = 12;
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
constexpr float kBoxLeft[] = {52.5f, 324.5f}, kBoxWide = 262, kBoxTop = 192.5f, kBoxBottom = 409;
constexpr float kChatHigh = 72;  // of the boxes, at their foot
constexpr size_t kLobbyRows = 8;  // a box's before they get lower
constexpr ImU32 kBoxes[] = {IM_COL32(84, 8, 8, 255), IM_COL32(34, 20, 92, 255)};  // Phoenix, MI6
constexpr ImU32 kBoxesBelow[] = {IM_COL32(52, 4, 6, 255), IM_COL32(20, 8, 58, 255)};

// the wheel's and the radar's colours
constexpr ImU32 kBack = IM_COL32(16, 14, 12, 205);
constexpr ImU32 kRow = IM_COL32(48, 41, 34, 120);
constexpr ImU32 kOwnRow = IM_COL32(132, 100, 56, 150);
constexpr ImU32 kEdge = IM_COL32(120, 104, 86, 90);
constexpr ImU32 kText = IM_COL32(240, 234, 222, 255);
constexpr ImU32 kSoft = IM_COL32(190, 180, 164, 255);
constexpr ImU32 kGold = IM_COL32(244, 198, 112, 255);
constexpr ImU32 kTeam[] = {IM_COL32(226, 62, 72, 255), IM_COL32(74, 128, 236, 255)};  // Phoenix, MI6

std::mutex g_lock;
Board g_board;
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
        float high = kHead + (board.teams ? kTeamsHigh : 0) + kColumns + float(board.rows.size()) * kRowHigh +
                     float(groups_ - 1) * kGroupGap + kPad;
        // many players make the rows lower, a narrow window the panel narrower
        float top = 0, room = display.y, place = 0.42f;
        if (board.results) {
            top = kResultsTop * display.y, room = (kResultsBottom - kResultsTop) * display.y, place = 0.5f;
            unit_ *= kResultsLarger;
            if (!board.own.empty()) room -= (kOwnGap + OwnHigh()) * ui::Unit();
        } else {
            room *= 0.96f, top = (display.y - room) / 2;
        }
        unit_ = std::min(unit_, display.x * 0.96f / kWidth);
        tall_ = std::min(unit_, room / high);
        left_ = std::round((display.x - kWidth * unit_) / 2);
        y_ = std::round(top + (room - high * tall_) * place);
        list_ = ImGui::GetForegroundDrawList();
        ImVec2 to{left_ + kWidth * unit_, y_ + high * tall_};
        bottom_ = to.y;
        list_->AddRectFilled({left_, y_}, to, Faded(kBack, fade_), 6 * unit_);
        list_->AddRect({left_, y_}, to, Faded(kEdge, fade_), 6 * unit_);
    }

    void Draw() {
        Head();
        if (board_.teams) Teams();
        Columns();
        if (groups_ == 2) {
            Rows([&](const Row& r) { return r.team == board_.first; });
            y_ += kGroupGap * tall_;
            Rows([&](const Row& r) { return r.team != board_.first; });
        } else {
            Rows([](const Row&) { return true; });
        }
        if (!board_.own.empty()) OwnStats();
    }

private:
    bool Points() const { return !board_.points.empty(); }
    bool Has(int team) const {
        return std::ranges::any_of(board_.rows, [&](const Row& r) { return r.team == team; });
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
        Text(Letters::Body, X(kWidth - kPad), y, kText, board_.time, ui::Side::Right);
        y_ += kHead * tall_;
        list_->AddLine({X(kPad), y_}, {X(kWidth - kPad), y_}, Faded(kEdge, fade_));
    }

    // the first team's on the left, as its players are above the others
    void Teams() {
        float y = y_ + kTeamsHigh * tall_ / 2;
        for (int side = 0; side < 2; side++) {
            int team = side == 0 ? board_.first : 1 - board_.first;
            float towards = side == 0 ? -1.0f : 1.0f;
            float middle = X(kWidth / 2);
            ui::Side text = side == 0 ? ui::Side::Right : ui::Side::Left;
            Text(Letters::Large, middle + towards * 30 * unit_, y, kText, std::to_string(board_.team[team].score), text);
            float wide = ui::Width(Letters::Large, std::to_string(board_.team[team].score));
            float at = 30 * unit_ + wide + 22 * unit_, emblem = kEmblem * tall_;
            if (ui::DrawFace(list_, kEmblems + uint32_t(team), middle + towards * at - (side == 0 ? emblem : 0), y - emblem / 2,
                             Faded(IM_COL32_WHITE, fade_), emblem))
                at += emblem + 14 * unit_;
            Text(Letters::Body, middle + towards * at, y, kTeam[team], board_.team[team].name, text);
            Text(Letters::Small, X(side == 0 ? kPad : kWidth - kPad), y, kSoft, board_.team[team].note,
                 side == 0 ? ui::Side::Left : ui::Side::Right);
        }
        Text(Letters::Body, X(kWidth / 2), y, kSoft, "-", ui::Side::Middle);
        y_ += kTeamsHigh * tall_;
    }

    float Column(int from_right) const { return X(kWidth - kPad - 14 - float(from_right) * kColumnWide); }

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
        list_->AddRectFilled({X(kPad), top}, {X(kWidth - kPad), bottom}, Faded(row.own ? kOwnRow : kRow, fade_), 3 * unit_);
        if (row.team >= 0)
            list_->AddRectFilled({X(kPad), top}, {X(kPad + kSideWide), bottom}, Faded(kTeam[row.team & 1], fade_), 3 * unit_);
        Text(Letters::Body, X(kPad + kRankAt), y, kSoft, std::to_string(row.rank), ui::Side::Middle);
        float face = std::min(ui::FaceSide(), bottom - top);
        ui::DrawFace(list_, row.character, X(kPad + kFaceAt) + (ui::FaceSide() - face) / 2, y - face / 2,
                     Faded(IM_COL32_WHITE, fade_), face);
        float most = Column(Points() ? 2 : 1) - X(kPad + kNameAt) - 96 * unit_;
        constexpr float kToMark = 12;
        std::string bot = row.bot ? game::PanelText("BOT") : "";
        float marks = 0;
        for (const std::string& text : {bot, row.mark})
            if (!text.empty()) marks += ui::Width(Letters::Small, text) + kToMark * unit_;
        std::string name = ui::Cut(Letters::Body, row.name, most - marks);
        Text(Letters::Body, X(kPad + kNameAt), y, kText, name);
        float at = X(kPad + kNameAt) + ui::Width(Letters::Body, name) + kToMark * unit_;
        Text(Letters::Small, at, y + 2 * unit_, kSoft, bot);
        if (!bot.empty()) at += ui::Width(Letters::Small, bot) + kToMark * unit_;
        Text(Letters::Small, at, y + 2 * unit_, kGold, row.mark);
        Text(Letters::Body, Column(0), y, kText, std::to_string(row.deaths), ui::Side::Right);
        Text(Letters::Body, Column(1), y, kText, std::to_string(row.kills), ui::Side::Right);
        if (Points()) Text(Letters::Body, Column(2), y, kGold, std::to_string(row.score), ui::Side::Right);
        fade_ = own_fade;
        y_ += kRowHigh * tall_;
    }

    float OwnHigh() const { return board_.own.size() == 1 ? kOwnHigh : kOwnEach * float(board_.own.size()); }

    void OwnStats() {
        float unit = ui::Unit(), top = std::round(bottom_ + kOwnGap * unit), each = OwnHigh() * unit / float(board_.own.size());
        ImVec2 from{left_, top}, to{left_ + kWidth * unit_, top + OwnHigh() * unit};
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
        float at = X(kPad), end = X(kWidth - kPad);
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
    int groups_ = 1;
    ImDrawList* list_ = nullptr;
};

// who is to play, by team, or half of them in each of the page's boxes
float ChatHigh() {
    constexpr uint32_t kChatOff = 2;
    return lan::On() && game::Opt().text_chat != kChatOff ? kChatHigh : 0;
}

void DrawLobby(const Board& board, float fade) {
    ImDrawList* list = ImGui::GetForegroundDrawList();
    ImVec2 display = ImGui::GetIO().DisplaySize;
    float scale = display.y / kMenuHigh, left = (display.x - kMenuWide * scale) / 2, unit = ui::Unit();
    float chat = std::round(ChatHigh() * scale);
    size_t half = std::max((board.rows.size() + 1) / 2, std::min(board.rows.size(), kLobbyRows));
    for (int box = 0; box < 2; box++) {
        int team = 1 - box;  // MI6 on the left
        std::vector<const Row*> rows;
        for (size_t i = 0; i < board.rows.size(); i++)
            if (board.teams ? board.rows[i].team == team : (i < half) == (box == 0)) rows.push_back(&board.rows[i]);
        ImVec2 from{std::round(left + kBoxLeft[box] * scale), std::round(kBoxTop * scale)};
        ImVec2 to{std::round(left + (kBoxLeft[box] + kBoxWide) * scale), std::round(kBoxBottom * scale)};
        ImU32 above = Faded(kBoxes[team], fade), below = Faded(kBoxesBelow[team], fade);
        list->AddRectFilledMultiColor(from, to, above, above, below, below);
        float pad = 8 * unit, gap = 3 * unit, high = (to.y - from.y - pad - chat) / float(std::max(rows.size(), kLobbyRows));
        for (size_t i = 0; i < rows.size(); i++) {
            const Row& row = *rows[i];
            ImVec2 a{from.x + pad, std::round(from.y + pad + float(i) * high)}, b{to.x - pad, std::round(a.y + high - gap)};
            float y = (a.y + b.y) / 2, face = std::min(ui::FaceSide(), b.y - a.y);
            list->AddRectFilled(a, b, Faded(row.own ? kOwnRow : kRow, fade), 3 * unit);
            ui::DrawFace(list, row.character, a.x + 8 * unit, y - face / 2, Faded(IM_COL32_WHITE, fade), face);
            std::string bot = row.bot ? game::PanelText("BOT") : "";
            float name = a.x + 8 * unit + ui::FaceSide() + 14 * unit, end = b.x - 14 * unit;
            ui::Text(list, Letters::Small, end, y, Faded(kSoft, fade), bot, ui::Side::Right);
            float room = end - name - (bot.empty() ? 0 : ui::Width(Letters::Small, bot) + 12 * unit);
            ui::Text(list, Letters::Body, name, y, Faded(kText, fade), ui::Cut(Letters::Body, row.name, room));
        }
    }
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
        if (!there || !g_board.lobby || !ChatHigh()) return false;
    }
    ImVec2 display = ImGui::GetIO().DisplaySize;
    float scale = display.y / kMenuHigh, left = (display.x - kMenuWide * scale) / 2, in = std::round(8 * ui::Unit());
    area = {std::round(left + kBoxLeft[0] * scale) + in, std::round((kBoxBottom - kChatHigh) * scale) + in / 2,
            std::round(left + (kBoxLeft[1] + kBoxWide) * scale) - in, std::round(kBoxBottom * scale) - in};
    return true;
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
