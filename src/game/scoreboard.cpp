// The scoreboard's game side (it is drawn in src/common/scoreboard.cpp): while its key is held in a multiplayer match,
// who plays and how they stand, as the game's own results page (0x8B890) works it out.
#include "game/scoreboard.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "common/match_slots.h"
#include "common/mouse_keyboard.h"
#include "common/options.h"
#include "common/scoreboard.h"
#include "common/translations.h"
#include "common/ui_atlas.h"
#include "core/log.h"
#include "d3d/icon_art.h"
#include "game/gun_game.h"
#include "game/bomb_mode.h"
#include "game/round_modes.h"
#include "game/lan_lobby.h"
#include "game/local_lobby.h"
#include "game/lan_match.h"
#include "game/match_stats.h"
#include "game/menu_images.h"
#include "game/pc_fighters.h"
#include "game/xray.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kLevel = 0x1F658C, kMenusLevel = 0x07000048;
constexpr uint32_t kMultiplayer = 0x260018, kTeamPlay = 0x260024;
constexpr uint32_t kMode = 0x26003C, kMap = 0x260040, kHumans = 0x260044, kBots = 0x260048;
constexpr uint32_t kPlayed = 0x262928, kLimit = 0x26292C;  // seconds
constexpr uint32_t kTeamScores = 0x262918;
constexpr uint32_t kAssassination = 0x400;  // has sides without team play

// everyone in the match: the players here, then the bots
namespace slots = match_slots;
constexpr uint32_t kNameSize = 16, kKills = slots::kScores + 4, kDeaths = slots::kScores + 8;
constexpr uint32_t kTotal = 0x7FFA0;  // cdecl (slot): what the results page goes by, the kills or the mode's points
constexpr uint32_t kFlag = 0x20000004, kTopAgent = 0x10, kDemolition = 0x20000040, kProtection = 0x20000080,
                   kEspionage = 0x20000100, kUplink = 0x60000008;
struct Mode {
    uint32_t number;
    const char* counts;  // besides kills
};
constexpr Mode kOthers[] = {{kFlag, "FLAGS"},           {kTopAgent, "LIVES"},       {kDemolition, "TARGETS"},
                            {kProtection, "TARGETS"},   {kEspionage, "BLUEPRINTS"}, {kUplink, "POINTS"},
                            {0x20000200, "POINTS"},     {kAssassination, "POINTS"}, {0x40000800, "POINTS"},
                            {0x60001000, "POINTS"}};
constexpr uint32_t kMostDeaths = 0x260034;  // Top Agent's lives
constexpr uint32_t kTarget = 0x261788, kAssassin = 0x26178C;  // Assassination's, objects
// what a player does for the mode, bits of a u16 of its scores
constexpr uint32_t kDoes = slots::kScores + 0x26;
constexpr std::pair<uint16_t, const char*> kMarks[] = {
    {1, "HAS THE FLAG"}, {2, "HAS THE BLUEPRINT"}, {4, "HAS THE KEY"}, {8, "HAS THE CRYSTAL"}, {0x10, "ON THE HILL"}};
// the modes' things, their object first, and its state
constexpr uint32_t kFlags = 0x263740, kDishes = 0x2633D8, kThingSize = 0x44, kDishCount = 8;
constexpr uint32_t kThingState = 0xD0;

constexpr uint32_t kText = 0x6D460;  // cdecl (id, 0)
constexpr uint32_t kRow = 0x7CF70;   // cdecl (rows, number, count)
constexpr uint32_t kMapRows = 0x17C6A0, kMaps = 8, kModeRows = 0x17C7A8, kModes = 13;
constexpr uint32_t kFaceRows = 0x17C8E0, kFaces = 0x1D, kRowText = 4, kRowSize = 0x18;
constexpr uint32_t kTeamNames[] = {0x1C7, 0x1C8};
constexpr uint32_t kTeamPictures[] = {0x030001A3, 0x030001A2};  // the lobby's of Phoenix and MI6
constexpr uint32_t kBotName = 0x7EB90;  // cdecl (character)

// the results page, made by 0x8B890; what is on it hangs in a list by its link at kLink words
constexpr uint32_t kShownPage = 0x25F1D0 + 0x1BC, kPageId = 0x18, kResults = 0x40000033;
constexpr uint32_t kFirst = 0x94, kLink = 0xA0;
constexpr uint32_t kX = 0x70, kY = 0x72, kHigh = 0x76;  // shorts, of 640 by 480
// its four columns and their labels, between the title and the line that tells who won
constexpr int kColumnsTop = 90, kColumnsBottom = 350;
constexpr int kAway = 2000;
// that line's box stands under the columns, to the right of their labels
constexpr int kWinnerBottom = 410, kWinnerLeft = 170, kToMiddle = 60;
// its box is made lower, down to the same edge, to leave more room for sixteen players
constexpr uint32_t kWinnerText = 0x1000023D;
constexpr int kBoxTop = 355, kBoxHigh = 52, kBoxLower = 24;

std::string Guest(uint32_t text) {
    constexpr size_t kMost = 64;
    return text ? ui::Utf8({&G<char>(text), strnlen(&G<char>(text), kMost)}) : std::string();
}

std::string Text(X86Context& ctx, uint32_t id) { return Guest(kernel::CallGuest(ctx, kText, {id, 0})); }

std::string RowText(X86Context& ctx, uint32_t rows, uint32_t number, uint32_t count) {
    uint32_t row = kernel::CallGuest(ctx, kRow, {rows, number, count});
    return row ? Text(ctx, R32(row + kRowText)) : std::string();
}

std::string TimeLeft() {
    float limit = G<float>(kLimit), left = limit - G<float>(kPlayed);
    if (!(limit > 0) || !std::isfinite(left)) return {};
    int seconds = int(std::ceil(std::clamp(left, 0.0f, 35999.0f)));
    std::string rest = std::to_string(seconds % 60);
    return std::to_string(seconds / 60) + (rest.size() < 2 ? ":0" : ":") + rest;
}

std::string MarkOf(uint32_t slot, uint32_t mode) {
    uint32_t at = slot * slots::kSize, object = R32(slots::kObjects + at);
    if (mode == kAssassination && object && object == R32(kAssassin)) return game::PanelText("ASSASSIN");
    if (mode == kAssassination && object && object == R32(kTarget)) return game::PanelText("TARGET");
    for (const auto& [bit, mark] : kMarks)
        if (G<uint16_t>(kDoes + at) & bit) return game::PanelText(mark);
    return {};
}

// the state of one of the mode's things, -1 while it is not there
int StateOf(uint32_t record) { return R32(record) ? G<int16_t>(R32(record) + kThingState) : -1; }

std::string NoteOf(int team, uint32_t mode) {
    if (mode == kFlag) {
        int state = StateOf(kFlags + uint32_t(team) * kThingSize);
        return state == 1 ? game::PanelText("Flag taken") : state == 2 ? game::PanelText("Flag dropped") : "";
    }
    if (mode == kUplink) {
        int held = 0;
        for (uint32_t i = 0; i < kDishCount; i++) held += StateOf(kDishes + i * kThingSize) == team;
        return game::PanelText("Uplinks") + " " + std::to_string(held);
    }
    constexpr uint32_t kPhoenixTarget = 0x261AF8, kMi6Target = 0x261B40;
    constexpr int kWhole = 2000;
    bool defends = mode == kDemolition ? team == 0 : mode == kProtection && team == 1;
    int left = defends ? StateOf(team ? kMi6Target : kPhoenixTarget) : -1;
    if (left < 0) return {};
    return game::PanelText("Target") + " " + std::to_string(std::min(100, (left * 100 + kWhole - 1) / kWhole)) + "%";
}

scoreboard::Row RowOf(X86Context& ctx, uint32_t slot, bool sides) {
    uint32_t at = slot * slots::kSize;
    scoreboard::Row row;
    row.character = R32(slots::kCharacters + at);
    row.name = game::MatchName(ctx, slot);
    bool person = slot < slots::kPeople || game::LanPerson(int(slot));
    uint32_t team = R32(slots::kTeams + at);
    // back in the menus everyone is on their own team again, the scores are those of the teams the match ended with
    if (team < 2 && R32(kLevel) == kMenusLevel && game::BombDefusal() && game::BombEndedSwapped()) team = !team;
    row.team = sides && team < 2 ? int(team) : -1;
    row.score = int(kernel::CallGuest(ctx, kTotal, {slot}));
    row.kills = int(R32(kKills + at));
    row.deaths = int(R32(kDeaths + at));
    uint32_t mode = R32(kMode), lives = R32(kMostDeaths);
    row.mark = MarkOf(slot, mode);
    // what is carried, or the hill, as an icon in place of its words
    using Carry = scoreboard::Row::Carry;
    constexpr std::pair<uint16_t, Carry> kCarried[] = {
        {1, Carry::Flag}, {2, Carry::Drive}, {4, Carry::Key}, {8, Carry::Crystal}, {0x10, Carry::Hill}};
    for (const auto& [bit, carry] : kCarried)
        if (row.carry == Carry::None && (G<uint16_t>(kDoes + at) & bit)) row.carry = carry;
    if (row.carry != Carry::None && mode != kAssassination) row.mark.clear();
    if (game::GunGame() && R32(kLevel) != kMenusLevel) row.mark = game::GunGameWeapon(ctx, slot);
    if (std::string mark = game::RoundModeMark(slot); !mark.empty()) row.mark = mark;
    if (mode == kTopAgent && int32_t(lives) > 0) {
        row.score = std::max(0, int(lives) - row.deaths);
        if (!row.score) row.mark = game::PanelText("OUT");
    }
    row.bot = !person;
    row.own = slot < slots::kPeople;
    row.gone = game::LanGone(int(slot));
    return row;
}

}  // namespace

// a computer player goes by its character, whole, where the record has room for 15 letters
std::string game::MatchName(X86Context& ctx, uint32_t slot) {
    uint32_t at = slot * slots::kSize;
    std::string name = ui::Utf8({&G<char>(slots::kRecords + at), strnlen(&G<char>(slots::kRecords + at), kNameSize)});
    const X86Context before = ctx;
    std::string character = Guest(kernel::CallGuest(ctx, kBotName, {R32(slots::kCharacters + at)}));
    ctx = before;
    bool person = slot < slots::kPeople || game::LanPerson(int(slot));
    if (name.empty() || (!person && character.starts_with(name))) name = character;
    return name;
}

namespace {

scoreboard::Board Standing(X86Context& ctx) {
    scoreboard::Board board;
    uint32_t mode = R32(kMode);
    board.mode = RowText(ctx, kModeRows, mode, kModes);
    board.map = RowText(ctx, kMapRows, R32(kMap), kMaps);
    board.time = TimeLeft();
    board.teams = R32(kTeamPlay) != 0;
    for (uint32_t t = 0; t < 2 && board.teams; t++)
        board.team[t] = {Text(ctx, kTeamNames[t]), int(std::lround(G<float>(kTeamScores + t * 4))), NoteOf(int(t), mode)};
    for (uint32_t t = 0; t < 2 && board.teams; t++)
        if (std::string name = game::RoundModeTeamName(t); !name.empty()) board.team[t].name = name;
    if (auto other = std::ranges::find(kOthers, mode, &Mode::number); other != std::end(kOthers))
        board.points = game::PanelText(other->counts);
    if (game::GunGame() || game::RoundModeOn()) board.points = game::PanelText("POINTS");
    bool sides = board.teams || mode == kAssassination;
    for (uint32_t s = 0; s < std::min(R32(kHumans), slots::kPeople); s++) board.rows.push_back(RowOf(ctx, s, sides));
    uint32_t others = game::LanOthers() ? game::LanOthers() : R32(kBots);
    for (uint32_t s = 0; s < std::min(others, slots::kComputers); s++) board.rows.push_back(RowOf(ctx, slots::kPeople + s, sides));
    auto own = std::ranges::find_if(board.rows, [](const auto& r) { return r.own && r.team >= 0; });
    if (own != board.rows.end()) board.first = own->team;
    std::ranges::stable_sort(board.rows, [](const auto& a, const auto& b) {
        if (a.score != b.score) return a.score > b.score;
        return a.kills != b.kills ? a.kills > b.kills : a.deaths < b.deaths;
    });
    for (size_t i = 0; i < board.rows.size(); i++)
        board.rows[i].rank = i && board.rows[i].score == board.rows[i - 1].score ? board.rows[i - 1].rank : int(i) + 1;
    return board;
}

// They go out of sight rather than away, as the page takes its buttons through one of the columns.
void ClearColumns(uint32_t page) {
    uint32_t first = R32(page + kFirst);
    if (!first) return;
    constexpr int kMost = 200;
    int seen = 0;
    for (uint32_t item = first - R32(page + kLink) * 4; item && seen < kMost; item = R32(item), seen++) {
        int16_t& x = G<int16_t>(item + kX);
        int y = G<int16_t>(item + kY);
        if (y >= kColumnsTop && y < kColumnsBottom && x < kAway) x = int16_t(x + kAway);
        if (y >= kColumnsBottom && y < kWinnerBottom && x >= kWinnerLeft) x = int16_t(x - kToMiddle);
        int16_t& high = G<int16_t>(item + kHigh);
        if (y == kBoxTop && high == kBoxHigh) {
            G<int16_t>(item + kY) = int16_t(y + kBoxLower);
            high = int16_t(high - kBoxLower);
        }
        if (R32(item + kPageId) == kWinnerText && y < kBoxTop + kBoxLower) G<int16_t>(item + kY) = int16_t(y + kBoxLower / 2);
    }
}

// the emblem in the middle of a team's picture, which is as wide as two of it
std::optional<ui::Face> Emblem(int team) {
    std::optional<game::MenuPixels> picture = game::MenuImagePixels(kTeamPictures[team]);
    if (!picture || picture->width < picture->height) return {};
    constexpr float kRadius = 29 / 64.0f, kShown = 64;  // within the picture's dark frame
    uint32_t side = picture->height, left = (picture->width - side) / 2;
    ui::Face face{scoreboard::kEmblems + uint32_t(team), side, std::vector<uint32_t>(size_t(side) * side), kShown};
    for (uint32_t y = 0; y < side; y++)
        for (uint32_t x = 0; x < side; x++) {
            float middle = float(side) / 2, out = std::hypot(float(x) + 0.5f - middle, float(y) + 0.5f - middle);
            auto alpha = uint32_t(std::clamp(kRadius * float(side) - out + 0.5f, 0.0f, 1.0f) * 255);
            face.bgra[size_t(y) * side + x] = (picture->bgra[size_t(y) * picture->width + left + x] & 0xFFFFFF) | alpha << 24;
        }
    return face;
}

std::vector<scoreboard::Own> OwnStats(X86Context& ctx) {
    std::vector<scoreboard::Own> all;
    for (uint32_t s = 0; s < std::min(R32(kHumans), slots::kPeople); s++) {
        game::PlayerStats stats = game::StatsOf(s);
        scoreboard::Own own{.streak = stats.streak, .weapon = std::move(stats.weapon)};
        own.name = game::MatchName(ctx, s);  // the codename for the first, as everywhere its name shows
        if (stats.shots) own.accuracy = int(std::lround(100.0f * float(stats.hits) / float(stats.shots)));
        all.push_back(std::move(own));
    }
    return all;
}

}  // namespace

void game::LoadFaces(X86Context& ctx) {
    if (ui::HasFaces()) return;
    const X86Context before = ctx;
    std::vector<uint32_t> pictures;
    for (uint32_t i = 0; i < kFaces; i++) pictures.push_back(R32(kFaceRows + i * kRowSize));
    std::vector<uint32_t> all = pictures;
    all.insert(all.end(), std::begin(kTeamPictures), std::end(kTeamPictures));
    LoadMenuImages(ctx, all);
    ctx = before;
    std::vector<ui::Face> faces;
    for (uint32_t i = 0; i < kFaces; i++) {
        std::optional<MenuPixels> pixels = MenuImagePixels(pictures[i]);
        if (pixels && pixels->width == pixels->height)
            faces.push_back({R32(kFaceRows + i * kRowSize + 0xC), pixels->width, pixels->bgra});
    }
    for (uint32_t i = kFaces; PcFighterName(i); i++) {
        if (const char* name = PcFighterFace(i)) {
            uint32_t side = 0;
            if (std::vector<uint32_t> pixels = RoundPixels(name, side); !pixels.empty()) faces.push_back({i, side, std::move(pixels)});
            continue;
        }
        uint32_t host = PcFighterFaceOf(i);  // a mission character: the console's character it is made as
        if (host >= kFaces) continue;
        std::optional<MenuPixels> pixels = MenuImagePixels(pictures[host]);
        if (pixels && pixels->width == pixels->height) faces.push_back({i, pixels->width, pixels->bgra});
    }
    for (int team = 0; team < 2; team++)
        if (std::optional<ui::Face> emblem = Emblem(team)) faces.push_back(std::move(*emblem));
    constexpr uint32_t kIconSide = 64;
    constexpr float kIconShown = 26;
    faces.push_back({scoreboard::kKillsIcon, kIconSide, gpu::sharp::KillsIcon(kIconSide), kIconShown});
    faces.push_back({scoreboard::kDeathsIcon, kIconSide, gpu::sharp::DeathsIcon(kIconSide), kIconShown});
    faces.push_back({scoreboard::kDriveIcon, kIconSide, gpu::sharp::DriveIcon(kIconSide), kIconShown});
    ui::SetFaces(std::move(faces));
}

void game::ScoreboardFrame(X86Context& ctx, bool menu) {
    bool menus = R32(kLevel) == kMenusLevel;
    uint32_t page = R32(kShownPage);
    bool results = menus && Opt().sharp_results && page > 0x10000 && R32(page + kPageId) == kResults;
    bool match = R32(kMultiplayer) && !menus && R32(slots::kObjects) && !menu;
    std::optional<scoreboard::Board> lobby = LanLobbyBoard();
    if (!lobby) {
        const X86Context before = ctx;
        lobby = LocalLobbyBoard(ctx);
        ctx = before;
    }
    if (lobby) {
        LoadFaces(ctx);
        return scoreboard::Show(std::move(*lobby));
    }
    if (!results && !(match && input::Held("scoreboard"))) return scoreboard::Hide();
    const X86Context before = ctx;
    scoreboard::Board board = Standing(ctx);
    ctx = before;
    if (results) {
        board.results = true;
        board.time.clear();
        board.own = OwnStats(ctx);
        ClearColumns(page);
    }
    scoreboard::Show(std::move(board));
}
