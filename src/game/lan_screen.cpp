// Made as cheats_screen.cpp makes its page: nine rows, which are the list's only for what is selected and pressed, as
// their cards, icons and most texts lie over it. The first host a match and join one by its code, the next four show the
// matches found on the network and in the online list, with a scrollbar beside them when there are more, and the last are
// settings.
// At the side is more about the row selected. A match picked or hosted starts the session and goes on to the game's own
// page for joining. A code is typed on the game's codename keyboard.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "game/lan_screen.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "app/app.h"
#include "common/lan.h"
#include "common/menu.h"
#include "common/online.h"
#include "common/options.h"
#include "common/translations.h"
#include "core/log.h"
#include "common/match_slots.h"
#include "game/lan_art.h"
#include "game/lan_lobby.h"
#include "game/lan_match.h"
#include "game/menu_images.h"
#include "game/menu_widgets.h"
#include "game/panel_art.h"
#include "game/pc_content.h"
#include "game/pc_maps.h"
#include "game/xray.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using namespace game::widgets;

constexpr uint32_t kJoinPage = 0x40000019;  // the multiplayer screen: four places, each player joins one

// menu records and pages
constexpr uint32_t kRecordPages = 0x98;  // the first page's link, which is at the page's +0xA4
constexpr uint32_t kRecordPage = 0x1BC;
constexpr uint32_t kId = 0x18;
constexpr uint32_t kPageLink = 0xA4;
constexpr uint32_t kPageFocus = 0xAC;
constexpr uint32_t kPageNav = 0xC0;  // 2 up and down
constexpr uint32_t kPageMovie = 0xC4;
constexpr uint32_t kSubPageMovie = 0x07350048;
constexpr uint32_t kRecordMessage = 0x92C40;  // (record, message, a, b)
constexpr uint32_t kMakePage = 0x43;
constexpr uint32_t kShowPage = 0x44;
constexpr uint32_t kGoBack = 0x5F;
constexpr uint32_t kQuietly = 0x19;  // not to go back from, and no page told
// the list's, as options_menu.cpp has them
constexpr uint32_t kAddRow = 0x10;
constexpr uint32_t kColumnWidth = 0x28;
constexpr uint32_t kRowHeight = 0x75;
constexpr uint32_t kSelectRow = 0x1D;
constexpr uint32_t kSelectedRow = 0x34;
constexpr uint32_t kListWraps = 0x569;
constexpr uint32_t kListLoops = 0x26C;
constexpr uint32_t kListRowHeight = 0x530;  // float

constexpr uint32_t kListId = 0x10000A40;
constexpr uint32_t kLogo = 0x0300016D;
constexpr uint32_t kCorner = 0x0300014C;
constexpr uint32_t kHostPicture = 0x030000A4, kCodePicture = 0x030000E1, kHidePicture = 0x03000124, kPcPicture = 0x0300019B;
constexpr uint32_t kBright = 0x7F7F7FFF, kOrange = 0x7F6030FF, kGreen = 0x4A7341FF, kRed = 0x7F4830FF;  // RGBA, 0x80 whole
constexpr uint32_t kRect = 0x70;  // a widget's, s16: x, y, width, height

// layout, 640x480
constexpr int kRows = 9, kRowTall = 30, kRowsAt = 4;
constexpr int kListX = 50, kListY = 78, kListW = 412, kListH = kRowsAt + kRows * kRowTall + 4;
constexpr int kCardW = kListW - 28, kCardH = kRowTall - 3;
constexpr int kTextAt = 5;  // of a row's texts, down from its top
constexpr int kIcon = 22, kIconX = kListX + 6, kNameX = kListX + 35, kNameW = 122;
constexpr int kMapX = kListX + 159, kMapW = 136, kPlayersX = kListX + 287, kPlayersW = 58, kBadgeX = kListX + kCardW - 26;
constexpr int kValueW = 170, kValueX = kListX + kCardW - kValueW - 14, kArrow = 12;
constexpr int kSideX = 468, kSideW = 124, kBig = 116, kBoxTall = 44, kBoxX = 458, kBoxW = 144;
constexpr int kBigY = 86, kSideTextY = kBigY + kBig + 4, kBoxY = kSideTextY + 3 * 17 + 8;

enum Row : int {
    kHostRow,
    kCodeRow,
    kGamesHeading,
    kFirstSlot,
    kLastSlot = kFirstSlot + 3,
    kHideRow,
    kPcRow
};
static_assert(kPcRow + 1 == kRows);
constexpr int kGameSlots = kLastSlot - kFirstSlot + 1;
// the games' scrollbar, an arrow at each end
constexpr int kBarX = kListX + kCardW + 5, kBarW = 8, kBarY = kListY + kRowsAt + kFirstSlot * kRowTall + 1;
constexpr int kBarH = kGameSlots * kRowTall - 3, kBarArrow = 14, kTrackY = kBarY + kBarArrow + 2, kTrackH = kBarH - 2 * (kBarArrow + 2);
enum class HostFor : uint32_t { Everyone, Code, Network };
constexpr const char* kHostFor[] = {"Everyone online", "Friends with a code", "This network"};
constexpr const char* kHostForHow[] = {"Everyone online finds your game in this list.",
                                       "Only players you give the code to can join.", "Only PCs on this network can join."};
constexpr char kHiddenLag[] = "IP addresses stay hidden in these games, which can add lag.";
constexpr char kAbout[] = "Arena and Team Arena are the modes made for this.";

// on the multiplayer screen, under the four places
constexpr uint32_t kOptionId = 0x10000A41;
constexpr Place kOptionAt = {220, 388, 200, 21, 26};
constexpr uint32_t kPointedAt = 0x7F7F7FFF;

// the codename keyboard (name_entry.cpp): its page, its title and what is typed there
constexpr uint32_t kKeyboardPage = 0x40000020;
constexpr uint32_t kKeyboardTitle = 0x10000242;
constexpr uint32_t kTyped = 0x245200, kTypedSize = 9;

constexpr uint32_t kTextSize = 160;
enum Slot {
    kKeyboard,
    kOption,
    kTitle,
    kSubtitle,
    kLegend,
    kStatus,
    kHow,
    kLabels,  // one a row
    kValues = kLabels + kRows,
    kMaps = kValues + kRows,
    kMapLabel = kMaps + kRows,
    kPlayersLabel,
    kNoGames,
    kNoGamesHow,
    kSideName,
    kSideMode,
    kSideState,
    kBoxTitle,
    kBoxState,
    kSlots
};

struct Screen {
    uint32_t page = 0;
    uint32_t list = 0;
    uint32_t subtitle = 0, legend = 0, status = 0, how = 0;  // the last two under the list
    uint32_t cards[kRows] = {}, icons[kRows] = {}, badges[kGameSlots][2] = {}, names[kRows] = {}, values[kRows] = {}, maps[kRows] = {};
    uint32_t outline = 0, heading = 0;
    uint32_t track = 0, thumb = 0, arrows[2] = {};
    uint32_t nothing = 0, no_games = 0, no_games_how = 0;  // in the games' place while there are none
    uint32_t big = 0, side_name = 0, side_mode = 0, side_state = 0, box = 0, box_title = 0, box_state = 0;
    std::vector<lan::Game> games;
    int first = 0;  // of the games, the one in the first slot
    int row = -1;   // the one selected
    bool dragged = false;  // the thumb, held this far down it
    int held_at = 0;
    int arrow = 0;  // held: -1 the upper, 1 the lower
    DWORD again = 0;  // when it goes on, ms
};
Screen g_screen;
bool g_joining = false;     // an online match is being opened or joined, the page waits for it
DWORD g_joining_since = 0;  // ms
bool g_failed = false;      // the page says why it did not work, until something else is picked
bool g_code_shown = false;  // on a page since the start, which may be shown again
constexpr uint32_t kCodeless[] = {0x40000002, 0x40000033, 0x40000049, game::kLanPage};  // the main menu, the results, the lobby, ours
enum class Typing { No, Opening, Yes };
Typing g_typing = Typing::No;  // a code, on the codename keyboard
bool g_option_gone = false, g_option_pointed = false;

uint32_t Put(int slot, const std::string& text) {
    static const uint32_t base = mem::AllocSystem(kTextSize * kSlots);
    uint32_t at = base + uint32_t(slot) * kTextSize;
    size_t length = std::min<size_t>(text.size(), kTextSize - 1);
    std::memcpy(kernel::HostPtr(at), text.data(), length);
    G<char>(at + uint32_t(length)) = 0;
    return at;
}

// our page in the player's menus, 0 when they have none
uint32_t Find(uint32_t record) {
    uint32_t link = R32(record + kRecordPages);
    if (!link) return 0;
    for (uint32_t page = link - R32(record + kRecordPages + 0xC) * 4; page;) {
        if (R32(page + kId) == game::kLanPage) return page;
        uint32_t next = R32(page + kPageLink);
        page = next ? next - kPageLink : 0;
    }
    return 0;
}

int RowY(int row) { return kListY + kRowsAt + row * kRowTall; }
bool IsHeading(int row) { return row == kGamesHeading; }
bool IsSlot(int row) { return row >= kFirstSlot && row <= kLastSlot; }

// null for a slot without one
const lan::Game* GameAt(int row) {
    const Screen& s = g_screen;
    size_t i = size_t(s.first + row - kFirstSlot);
    return IsSlot(row) && i < s.games.size() ? &s.games[i] : nullptr;
}

bool Passed(int row) { return IsHeading(row) || (IsSlot(row) && !GameAt(row)); }

// which match it is, whatever has changed about it
bool SameGame(const lan::Game& a, const lan::Game& b) { return a.code == b.code && a.ip == b.ip && a.port == b.port && a.host == b.host; }

bool HasPcContent(const lan::Game& g) { return g.about.pc_content & game::kAllOfPc; }
bool HasRetroWars(const lan::Game& g) { return g.about.pc_content & game::kRetroParts; }
bool LacksOwnMap(uint32_t map) { return (map & lan::kOwnMap) && !game::PcMapHere(map); }  // the online list does not tell which
bool CanPlay(const lan::Game& g) { return !game::MissingOf(g.about.pc_content).Any() && !LacksOwnMap(g.about.pc_map); }

// The extra content the games hosted here have: a bit for the PC version's and one for RetroWars's, and the row's words
// for each sum of them. Only what is here is offered.
constexpr uint32_t kPcExtra = 1, kRetroExtra = 2;
constexpr const char* kExtras[] = {"None", "PC", "RetroWars", "PC and RetroWars"};
uint32_t ExtrasHere() {
    return (game::PcContentHere() & game::kAllOfPc ? kPcExtra : 0) | (game::RetroWarsWhole() ? kRetroExtra : 0);
}
uint32_t Extras() {
    const game::Options& o = game::Opt();
    return ExtrasHere() & ((o.host_pc_content ? kPcExtra : 0) | (o.host_retrowars ? kRetroExtra : 0));
}
bool IsFull(const lan::Game& g) { return g.about.players >= match_slots::kMostHumans; }

std::string GuestText(X86Context& ctx, uint32_t id) {
    constexpr uint32_t kTextOf = 0x6D460;  // (id, 0)
    uint32_t at = id ? kernel::CallGuest(ctx, kTextOf, {id, 0}) : 0;
    return at ? std::string(&G<char>(at), strnlen(&G<char>(at), 48)) : std::string();
}

// the game's tables of maps and modes: a picture, the name's text, and the level or mode itself at the fourth word
constexpr uint32_t kMapRows = 0x17C6A0, kMapCount = 8, kModeRows = 0x17C7A8, kModeCount = 13, kTableRow = 0x18;
uint32_t TableRow(uint32_t rows, uint32_t count, uint32_t value) {
    for (uint32_t i = 0; value && i < count; i++)
        if (R32(rows + i * kTableRow + 12) == value) return rows + i * kTableRow;
    return 0;
}

std::string MapOf(X86Context& ctx, const lan::Game& g) {
    uint32_t row = TableRow(kMapRows, kMapCount, g.about.level);
    uint32_t text = g.about.pc_map ? game::PcMapOf(g.about.pc_map).name : row ? R32(row + 4) : 0;
    if (g.about.pc_map == lan::kSomeOwnMap || LacksOwnMap(g.about.pc_map)) return g.map.empty() ? game::GameText("Custom map") : g.map;
    if (text) return GuestText(ctx, text);
    return g.about.level || !g.map.empty() ? g.map : game::GameText("Not chosen yet");
}

// one of ours, from its file and cut round as the game's own are; null without it
const game::KeyPicture* OurMapPicture(uint32_t number) {
    static std::map<uint32_t, game::KeyPicture> made;
    auto [it, fresh] = made.try_emplace(number);
    if (fresh) {
        uint32_t side = 0;
        std::vector<uint32_t> pixels = game::RoundPixels(game::PcMapPicture(game::PcMapOf(number).picture).c_str(), side);
        if (!pixels.empty()) it->second = game::MakePicture(int(side), int(side), std::move(pixels));
    }
    return it->second.texture ? &it->second : nullptr;
}

void ShowMap(X86Context& ctx, uint32_t widget, const lan::Game& g) {
    uint32_t row = TableRow(kMapRows, kMapCount, g.about.level);
    uint32_t pc = game::PcMapOf(g.about.pc_map).picture;
    const bool unknown = !pc && g.about.pc_map;  // the level is only what it is played in
    uint32_t own = pc ? game::PcMapHostPicture() : row && !unknown ? R32(row) : kHostPicture;
    game::LoadMenuImages(ctx, {own});
    const game::KeyPicture* ours = pc ? OurMapPicture(g.about.pc_map) : nullptr;
    ShowPicture(ctx, widget, ours ? ours : game::MenuImage(own));
}

void Label(X86Context& ctx, uint32_t widget, int slot, const std::string& text) { Post(ctx, widget, kSetLabel, Put(slot, text)); }

std::string Legend(int row = kHostRow) {
    return "~V " + game::GameText("Scroll") + "  ~H " + game::GameText(row == kPcRow ? "Change" : "Who can join") + "  ~A " + game::GameText("Select") + "  ~B " +
           game::GameText("Back");
}

bool Build(X86Context& ctx, uint32_t record) {
    uint32_t from = R32(R32(record + kRecordPage) + kId);
    uint32_t page = kernel::CallGuest(ctx, kRecordMessage, {record, kMakePage, game::kLanPage, 0});
    if (!page) return false;
    kernel::W32(page + kPageMovie, kSubPageMovie);
    Finish(ctx, record, Make(ctx, record, game::kLanPage, kRegion, {0, 0, 640, 480, 0}, 0));
    Screen s;
    s.page = page;
    auto text = [&](int slot, Place at, const std::string& what, bool centered) {
        return MakeText(ctx, record, kPlainId, at, Put(slot, what), centered);
    };
    auto image = [&](Place at, const game::KeyPicture* picture) { return MakeImage(ctx, record, kPlainId, at, picture); };
    text(kTitle, {50, 34, 376, 17, 26}, game::GameText("LAN and online"), false);
    s.subtitle = text(kSubtitle, {50, 51, 376, 17, 26}, " ", false);
    s.legend = text(kLegend, {50, 419, 540, 21, 26}, Legend(), true);
    image({434, 34, 156, 43, 26}, game::MenuImage(kLogo));
    image({0x181, 0xE2, 255, 255, 45}, game::MenuImage(kCorner));

    for (int i = 0; i < kRows; i++) {
        const game::KeyPicture* card = IsHeading(i) ? game::HeadingLine(kCardW, kCardH) : game::RowCard(kCardW, kCardH, i == kHostRow);
        s.cards[i] = image({kListX, RowY(i) + 1, kCardW, kCardH, 41}, card);
        uint32_t own = i == kHostRow ? kHostPicture : i == kCodeRow ? kCodePicture : i == kHideRow ? kHidePicture : kPcPicture;
        if (!IsHeading(i))
            s.icons[i] = image({kIconX, RowY(i) + (kRowTall - kIcon) / 2, kIcon, kIcon, 24}, IsSlot(i) ? nullptr : game::MenuImage(own));
        for (int last : {0, 1})
            if (IsSlot(i))
                s.badges[i - kFirstSlot][last] = image({kBadgeX - (last ? 0 : game::kBadgeWide + 1), RowY(i) + (kRowTall - game::kBadgeTall) / 2,
                                                        game::kBadgeWide, game::kBadgeTall, 24}, nullptr);
    }
    s.outline = image({kListX, RowY(0) + 1, kCardW, kCardH, 40}, game::SelectedOutline(kCardW, kCardH));
    s.nothing = image({kListX, RowY(kFirstSlot) + 1, kCardW, kGameSlots * kRowTall - 2, 42}, game::RowCard(kCardW, kGameSlots * kRowTall - 2, false));

    s.list = Make(ctx, record, kListId, kList, {kListX, kListY, kListW, kListH, 25}, 3, 1);
    Post(ctx, s.list, kColumnWidth, 0, 100);
    Colour(ctx, s.list, kSand);
    Post(ctx, s.list, kSetFlags, kSelectable);
    Finish(ctx, record, s.list);

    constexpr std::pair<int, const char*> kRowLabels[] = {
        {kHostRow, "Host a game"}, {kCodeRow, "Join with a code"}, {kGamesHeading, "Active games"},
        {kHideRow, "Obfuscate my IP"}, {kPcRow, "Extra content"}};
    for (const auto& [row, label] : kRowLabels) {
        bool heading = IsHeading(row);
        uint32_t widget = text(kLabels + row, {heading ? kListX + 4 : kNameX, RowY(row) + kTextAt, 210, 17, 24}, game::GameText(label), false);
        if (heading || row == kHostRow) Colour(ctx, widget, heading ? kOrange : kBright);
    }
    s.heading = text(kMapLabel, {kMapX, RowY(kGamesHeading) + kTextAt, 130, 17, 24}, game::GameText("Map"), false);
    Colour(ctx, s.heading, kOrange);
    Colour(ctx, text(kPlayersLabel, {kPlayersX - 10, RowY(kGamesHeading) + kTextAt, kPlayersW + 20, 17, 24}, game::GameText("Players"), true), kOrange);
    for (int row : {int(kHostRow), int(kHideRow), int(kPcRow)})
        s.values[row] = text(kValues + row, {kValueX, RowY(row) + kTextAt, kValueW, 17, 24}, " ", true);
    for (int row = kFirstSlot; row <= kLastSlot; row++) {
        s.names[row] = text(kLabels + row, {kNameX, RowY(row) + kTextAt, kNameW, 17, 24}, " ", false);
        s.maps[row] = text(kMaps + row, {kMapX, RowY(row) + kTextAt, kMapW, 17, 24}, " ", false);
        s.values[row] = text(kValues + row, {kPlayersX - 10, RowY(row) + kTextAt, kPlayersW + 20, 17, 24}, " ", true);
    }
    s.track = image({kBarX, kTrackY, kBarW, kTrackH, 24}, nullptr);
    s.thumb = image({kBarX, kTrackY, kBarW, kTrackH, 23}, nullptr);
    for (bool down : {false, true})
        s.arrows[down] = image({kBarX + (kBarW - kBarArrow) / 2, down ? kBarY + kBarH - kBarArrow : kBarY, kBarArrow, kBarArrow, 24}, nullptr);
    for (int row : {int(kHostRow), int(kPcRow)})
        for (bool right : {false, true})
            if (row == kHostRow || ExtrasHere())
                image({right ? kValueX + kValueW : kValueX - kArrow, RowY(row) + (kRowTall - kArrow) / 2, kArrow, kArrow, 24}, game::ChoiceArrow(right));
    s.no_games = text(kNoGames, {kListX, RowY(kFirstSlot + 1) + 8, kCardW, 17, 24}, " ", true);
    s.no_games_how = text(kNoGamesHow, {kListX, RowY(kFirstSlot + 2) + 1, kCardW, 17, 24}, " ", true);

    s.big = image({kSideX + (kSideW - kBig) / 2, kBigY, kBig, kBig, 26}, game::MenuImage(kHostPicture));
    s.side_name = text(kSideName, {kBoxX, kSideTextY, kBoxW, 17, 26}, " ", true);
    s.side_mode = text(kSideMode, {kBoxX, kSideTextY + 17, kBoxW, 17, 26}, " ", true);
    s.side_state = text(kSideState, {kBoxX, kSideTextY + 34, kBoxW, 17, 26}, " ", true);
    s.box = image({kBoxX, kBoxY, kBoxW, kBoxTall, 41}, nullptr);
    s.box_title = text(kBoxTitle, {kBoxX, kBoxY + 5, kBoxW, 17, 24}, " ", true);
    s.box_state = text(kBoxState, {kBoxX, kBoxY + 22, kBoxW, 17, 24}, " ", true);
    s.status = text(kStatus, {50, 357, 540, 17, 26}, " ", true);
    s.how = text(kHow, {50, 375, 540, 17, 26}, " ", true);
    kernel::W32(page + kPageNav, 2);
    kernel::W32(page + kPageFocus, s.list);
    g_screen = std::move(s);
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, from, kQuietly});
    return true;
}

void MakeRows(X86Context& ctx) {
    Screen& s = g_screen;
    G<uint8_t>(s.list + kListWraps) = 0;
    Post(ctx, s.list, kRowHeight, 100);
    float line = G<float>(s.list + kListRowHeight);
    if (line > 0) Post(ctx, s.list, kRowHeight, uint32_t(float(kRowTall) / line * 100.0f + 0.5f));
    for (int row = 0; row < kRows; row++) Post(ctx, s.list, kAddRow);
    G<uint8_t>(s.list + kListLoops) = 1;
}

void Say(X86Context& ctx, const char* english, const char* more = kAbout) {
    Label(ctx, g_screen.status, kStatus, game::GameText(english));
    Label(ctx, g_screen.how, kHow, game::GameText(more));
}

void ShowSettings(X86Context& ctx) {
    Screen& s = g_screen;
    const game::Options& o = game::Opt();
    Label(ctx, s.values[kHostRow], kValues + int(kHostRow), game::GameText(kHostFor[o.host_for]));
    Colour(ctx, s.values[kHideRow], o.hide_address ? kOrange : kSand);
    Label(ctx, s.values[kHideRow], kValues + int(kHideRow), game::GameText(o.hide_address ? "ON" : "OFF"));
    Label(ctx, s.values[kPcRow], kValues + int(kPcRow), game::GameText(ExtrasHere() ? kExtras[Extras()] : "Not installed"));
}

int LastFirst() { return std::max(int(g_screen.games.size()) - kGameSlots, 0); }
int ThumbTall() { return std::max(kTrackH * kGameSlots / std::max(int(g_screen.games.size()), 1), 16); }

// only while there are more games than slots
void ShowBar(X86Context& ctx) {
    Screen& s = g_screen;
    int last = LastFirst(), tall = ThumbTall();
    ShowPicture(ctx, s.track, last ? game::BarTrack(kBarW, kTrackH) : nullptr);
    ShowPicture(ctx, s.thumb, last ? game::BarThumb(kBarW, tall) : nullptr);
    for (bool down : {false, true}) ShowPicture(ctx, s.arrows[down], last ? game::ScrollArrow(down) : nullptr);
    if (!last) return;
    G<int16_t>(s.thumb + kRect + 2) = int16_t(kTrackY + (kTrackH - tall) * s.first / last);
    G<int16_t>(s.thumb + kRect + 6) = int16_t(tall);
}

void ShowGames(X86Context& ctx) {
    Screen& s = g_screen;
    int count = int(s.games.size());
    for (int row = kFirstSlot; row <= kLastSlot; row++) {
        const lan::Game* g = GameAt(row);
        ShowPicture(ctx, s.cards[row], g ? game::RowCard(kCardW, kCardH, false) : nullptr);
        ShowPicture(ctx, s.icons[row], g ? game::PlaceIcon(!g->code.empty()) : nullptr);
        game::Missing missing = game::MissingOf(g ? g->about.pc_content : 0);
        const game::KeyPicture* pc = g && HasPcContent(*g) ? game::PcBadge(!missing.pc) : nullptr;
        const game::KeyPicture* retro = g && HasRetroWars(*g) ? game::RetroBadge(!missing.retro && !missing.retro_other && !missing.retro_map) : nullptr;
        ShowPicture(ctx, s.badges[row - kFirstSlot][0], retro ? pc : nullptr);  // at the end where it is the only one
        ShowPicture(ctx, s.badges[row - kFirstSlot][1], retro ? retro : pc);
        Label(ctx, s.names[row], kLabels + row, g ? g->host : " ");
        Label(ctx, s.maps[row], kMaps + row, g ? MapOf(ctx, *g) : " ");
        Label(ctx, s.values[row], kValues + row, g ? std::to_string(g->about.players) + " / " + std::to_string(match_slots::kMostHumans) : " ");
    }
    ShowBar(ctx);
    ShowPicture(ctx, s.nothing, count ? nullptr : game::RowCard(kCardW, kGameSlots * kRowTall - 2, false));
    Label(ctx, s.no_games, kNoGames, count ? " " : game::GameText("No games yet."));
    Label(ctx, s.no_games_how, kNoGamesHow, count ? " " : game::GameText("Host your own and others will find it here."));
    std::string shown = game::GameText("Active games") + ": " + std::to_string(count);
    if (count > kGameSlots) shown += " (" + std::to_string(s.first + 1) + "-" + std::to_string(std::min(count, s.first + kGameSlots)) + ")";
    Label(ctx, s.subtitle, kSubtitle, count ? shown : game::GameText("Looking for games..."));
}

void ShowBox(X86Context& ctx, const lan::Game* g) {
    Screen& s = g_screen;
    bool pc = g && HasPcContent(*g), retro = g && HasRetroWars(*g), uses = pc || retro;
    game::Missing missing = game::MissingOf(g ? g->about.pc_content : 0);
    const char* what = pc && retro ? "PC, RetroWars" : pc ? "PC content" : retro ? "RetroWars content" : "No extra content";
    const bool map = g && LacksOwnMap(g->about.pc_map);
    const char* state = !missing.Any() && map         ? "Map missing"
                        : !missing.Any()              ? (uses ? "You have it" : "Everyone can join.")
                        : missing.pc && missing.retro ? "Not installed"
                        : missing.pc                  ? "PC content missing"
                        : missing.retro               ? "RetroWars missing"
                        : missing.retro_map           ? "Map missing"
                                                      : "Another version";
    ShowPicture(ctx, s.box, g ? game::RowCard(kBoxW, kBoxTall, false) : nullptr);
    Colour(ctx, s.box_title, uses ? kOrange : kSand);
    Label(ctx, s.box_title, kBoxTitle, !g ? " " : game::GameText(what));
    Colour(ctx, s.box_state, missing.Any() || map ? kRed : uses ? kGreen : kSand);
    Label(ctx, s.box_state, kBoxState, !g ? " " : game::GameText(state));
}

// why a game that asks for that cannot be joined
void SayMissing(X86Context& ctx, uint32_t asked, uint32_t map) {
    game::Missing missing = game::MissingOf(asked);
    if (!missing.Any() && LacksOwnMap(map))
        return Say(ctx, "The host's custom map is not here, or its files are not the same.", "You need the host's own files in the custom_maps folder.");
    constexpr char kInstall[] = "To join, install it, or ask the host to leave it out.";
    if (missing.pc && missing.retro) return Say(ctx, "This game uses PC and RetroWars content that is not installed here.", kInstall);
    if (missing.pc) return Say(ctx, "This game uses content from the PC version that is not installed here.", kInstall);
    if (missing.retro)
        return Say(ctx, "This game uses RetroWars content that is not installed here.", "To join, import it, or ask the host to leave it out.");
    if (missing.retro_map) return Say(ctx, "The host has chosen a map that is not installed here.", "You can join when another map is chosen.");
    // made as other numbers: one of the two did not make them again after an update, which needs the installer still there
    if (game::RetroMadeAs() != game::kRetroMadeNow)
        return Say(ctx, "Your RetroWars files are from an older import.", "Put RetroWar_Installer_Beta.exe in the assets folder and run setup.bat.");
    Say(ctx, "The host's RetroWars files are from another import.", "The host puts RetroWar_Installer_Beta.exe in the assets folder and runs setup.bat.");
}

void DescribeExtras(X86Context& ctx) {
    constexpr char kNone[] = "Your games have only Nightfire's own content.";
    constexpr char kPc[] = "Your games have the PC version's maps, characters and guns.";
    constexpr char kWhoToo[] = "Only players who have them too can join.";
    uint32_t extras = Extras();
    // from before online games had it, only a part, or not made again since an update
    if ((!game::RetroWarsWhole() || game::RetroMadeAs() != game::kRetroMadeNow) && (game::PcContentHere() & game::kRetroParts))
        return Say(ctx, extras ? kPc : kNone, "To host with RetroWars, import all of it again with this version.");
    if (!ExtrasHere()) return Say(ctx, "No extra content is installed on this PC.", " ");
    if (extras == (kPcExtra | kRetroExtra))
        return Say(ctx, "Your games have the maps, characters and weapons of both.", "Only players who have both installed can join.");
    if (extras == kRetroExtra) return Say(ctx, "Your games have RetroWars's maps, characters and weapons.", kWhoToo);
    extras ? Say(ctx, kPc, kWhoToo) : Say(ctx, kNone, "Everyone can join.");
}

void Describe(X86Context& ctx) {
    Screen& s = g_screen;
    const game::Options& o = game::Opt();
    const lan::Game* g = GameAt(s.row);
    bool hidden = HostFor(o.host_for) == HostFor::Everyone || (HostFor(o.host_for) == HostFor::Code && o.hide_address);
    ShowBox(ctx, g);
    Label(ctx, s.legend, kLegend, Legend(s.row));
    auto side = [&](const std::string& name, const std::string& mode, const std::string& state) {
        Label(ctx, s.side_name, kSideName, name);
        Label(ctx, s.side_mode, kSideMode, mode);
        Label(ctx, s.side_state, kSideState, state);
    };
    if (g) {
        uint32_t mode = TableRow(kModeRows, kModeCount, g->about.mode);
        ShowMap(ctx, s.big, *g);
        const char* ours = g->about.mode == lan::kGunGame          ? "Gun Game"
                           : g->about.mode == lan::kInfection        ? "Infection"
                           : g->about.mode == lan::kOneInTheChamber ? "One in the Chamber"
                           : g->about.mode == lan::kBombDefusal     ? "Bomb Defusal"
                           : g->about.mode == lan::kSharpshooter    ? "Sharpshooter"
                                                                     : nullptr;
        side(MapOf(ctx, *g), ours ? game::GameText(ours) : mode ? GuestText(ctx, R32(mode + 4)) : " ",
             game::GameText(IsFull(*g) ? "Full" : g->about.playing ? "Match under way" : "In the lobby"));
        if (g_failed) return;
        if (!CanPlay(*g)) return SayMissing(ctx, g->about.pc_content, g->about.pc_map);
        return g->code.empty() ? Say(ctx, "This game is on your network.") : Say(ctx, "This game is online.", kHiddenLag);
    }
    switch (s.row) {
        case kCodeRow:
            ShowPicture(ctx, s.big, game::MenuImage(kCodePicture));
            side(game::GameText("Join with a code"), " ", " ");
            if (!g_failed) Say(ctx, "Type the eight letters that the host gave you.", " ");
            return;
        case kHideRow:
            ShowPicture(ctx, s.big, game::MenuImage(kHidePicture));
            side(game::GameText(o.hide_address ? "ON" : "OFF"), o.hide_address ? game::GameText("Adds lag") : " ", " ");
            if (g_failed) return;
            if (o.hide_address) return Say(ctx, "Warning: this can make your online games lag.", "Other players do not see your IP address. Turn it off to play better.");
            return Say(ctx, "Players with the same setting see your IP address.", "Less lag if they have it off too. Play with people you trust.");
        case kPcRow:
            ShowPicture(ctx, s.big, game::MenuImage(kPcPicture));
            side(" ", " ", " ");
            if (!g_failed) DescribeExtras(ctx);
            return;
        default:
            ShowPicture(ctx, s.big, game::MenuImage(kHostPicture));
            side(game::GameText("Host a game"), " ", " ");
            if (!g_failed) Say(ctx, kHostForHow[o.host_for], hidden ? kHiddenLag : kAbout);
    }
}

void Select(X86Context& ctx, int row) {
    Screen& s = g_screen;
    s.row = row;
    Post(ctx, s.list, kSelectRow, uint32_t(row));
    G<int16_t>(s.outline + kRect + 2) = int16_t(RowY(row) + 1);
}

// The selection went to row by itself: past the headings and the slots without a match, the way it was going, and at the
// last slots on through the matches that have none.
void MoveTo(X86Context& ctx, int row) {
    Screen& s = g_screen;
    bool up = row == s.row - 1 || (s.row == 0 && row == kRows - 1);
    if (s.row == kLastSlot && row == kLastSlot + 1 && s.first + kGameSlots < int(s.games.size())) {
        s.first++;
        row = kLastSlot;
        ShowGames(ctx);
    } else if (s.row == kFirstSlot && row == kFirstSlot - 1 && s.first > 0) {
        s.first--;
        row = kFirstSlot;
        ShowGames(ctx);
    }
    while (Passed(row)) row = (row + (up ? kRows - 1 : 1)) % kRows;
    g_failed = false;
    Select(ctx, row);
    Describe(ctx);
}

// the match selected stays so wherever it goes, and where it has ended the one after it is
void TakeGames(X86Context& ctx, std::vector<lan::Game> games) {
    Screen& s = g_screen;
    const lan::Game* at = GameAt(s.row);
    int was = at ? s.first + s.row - kFirstSlot : -1, now = was;
    if (at) {
        auto found = std::ranges::find_if(games, [&](const lan::Game& g) { return SameGame(g, *at); });
        if (found != games.end()) now = int(found - games.begin());
    }
    int count = int(games.size());
    s.games = std::move(games);
    if (was >= 0) {
        now = std::min(now, count - 1);
        s.first = std::clamp(now - (s.row - kFirstSlot), 0, std::max(0, count - kGameSlots));
        Select(ctx, now < 0 ? int(kHostRow) : kFirstSlot + now - s.first);
    } else {
        s.first = std::clamp(s.first, 0, std::max(0, count - kGameSlots));
    }
    ShowGames(ctx);
    Describe(ctx);
}

void ScrollGames(X86Context& ctx, int first) {
    constexpr uint32_t kPlaySound = 0x730F0, kSoundLower = 3, kSoundHigher = 4;
    Screen& s = g_screen;
    first = std::clamp(first, 0, LastFirst());
    if (first == s.first) return;
    kernel::CallGuest(ctx, kPlaySound, {first < s.first ? kSoundLower : kSoundHigher});
    s.first = first;
    if (IsSlot(s.row)) g_failed = false;
    ShowGames(ctx);
    Describe(ctx);
}

// the mouse at x, y, its button down or just pressed: true while it is on the bar or holds a part of it
bool PointAtBar(X86Context& ctx, int x, int y, bool down, bool click) {
    constexpr DWORD kHeldFor = 350, kRowEvery = 90;  // ms: before an arrow goes on, and from game to game
    constexpr int kReach = 5;
    Screen& s = g_screen;
    if (!down) s.dragged = false, s.arrow = 0;
    int last = LastFirst();
    if (!last) return s.dragged = false;
    bool over = x >= kBarX - kReach && x < kBarX + kBarW + kReach && y >= kBarY && y < kBarY + kBarH;
    int tall = ThumbTall(), room = std::max(kTrackH - tall, 1);
    int arrow = !over ? 0 : y < kTrackY ? -1 : y >= kTrackY + kTrackH ? 1 : 0;
    if (click && arrow) s.arrow = arrow;
    if (s.arrow) {
        if (arrow == s.arrow && (click || int32_t(GetTickCount() - s.again) >= 0)) {
            s.again = GetTickCount() + (click ? kHeldFor : kRowEvery);
            ScrollGames(ctx, s.first + arrow);
        }
        return true;
    }
    if (click && over) {
        int at = G<int16_t>(s.thumb + kRect + 2);
        s.dragged = true;
        s.held_at = y >= at && y < at + tall ? y - at : tall / 2;
    }
    if (s.dragged) ScrollGames(ctx, (std::clamp(y - s.held_at - kTrackY, 0, room) * last + room / 2) / room);
    return over || s.dragged;
}

bool Same(const std::vector<lan::Game>& a, const std::vector<lan::Game>& b) {
    return std::ranges::equal(a, b, [](const lan::Game& x, const lan::Game& y) {
        return SameGame(x, y) && x.map == y.map && !std::memcmp(&x.about, &y.about, sizeof x.about);
    });
}

void ChangeHostFor(X86Context& ctx, bool next) {
    constexpr uint32_t kPlaySound = 0x730F0, kSoundLower = 3, kSoundHigher = 4;
    uint32_t& who = game::Opt().host_for;
    who = (who + (next ? 1 : uint32_t(std::size(kHostFor)) - 1)) % uint32_t(std::size(kHostFor));
    app::Save();
    g_failed = false;
    ShowSettings(ctx);
    Describe(ctx);
    kernel::CallGuest(ctx, kPlaySound, {next ? kSoundHigher : kSoundLower});
}

// to the next sum of kExtras that can be had here
void ChangeExtras(X86Context& ctx, bool next) {
    constexpr uint32_t kPlaySound = 0x730F0, kSoundLower = 3, kSoundHigher = 4;
    uint32_t here = ExtrasHere(), now = Extras();
    if (!here) return;
    do now = (now + (next ? 1 : 3)) % 4;
    while (now & ~here);
    game::Options& o = game::Opt();
    if (here & kPcExtra) o.host_pc_content = now & kPcExtra;
    if (here & kRetroExtra) o.host_retrowars = now & kRetroExtra;
    app::Save();
    g_failed = false;
    ShowSettings(ctx);
    Describe(ctx);
    kernel::CallGuest(ctx, kPlaySound, {next ? kSoundHigher : kSoundLower});
}

void Open(X86Context& ctx, uint32_t record) {
    game::LoadMenuImages(ctx, {kLogo, kCorner, kHostPicture, kCodePicture, kHidePicture, kPcPicture});
    uint32_t page = Find(record);
    if (!page || page != g_screen.page) {
        if (!Build(ctx, record)) return;
        MakeRows(ctx);
    }
    g_screen.games.clear();
    g_screen.first = 0;
    g_failed = false;
    ShowSettings(ctx);
    ShowGames(ctx);
    Select(ctx, kHostRow);
    Describe(ctx);
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, game::kLanPage, 0});
}

constexpr uint32_t kMenuLeft = 28, kMenuRight = 29, kMenuY = 32;
bool Pressed(X86Context& ctx, uint32_t record, uint32_t action) {
    constexpr uint32_t kRecordPort = 0x1CC;    // u16
    constexpr uint32_t kReadAction = 0x72E20;  // (port, action, state bits)
    constexpr uint32_t kPressedNow = 4;
    return kernel::CallGuest(ctx, kReadAction, {G<uint16_t>(record + kRecordPort), action, kPressedNow}) & 0xFFFF;
}

uint32_t FindOption(uint32_t page) {
    constexpr uint32_t kPageWidgets = 0x94, kWidgetLink = 0xA0;
    uint32_t w = R32(page + kPageWidgets);
    if (w) w -= R32(page + kWidgetLink) * 4;
    while (w && R32(w + kId) != kOptionId) w = R32(w);
    return w;
}

bool Offered(uint32_t page) { return R32(page + kId) == kJoinPage && !lan::On() && !app::MenuOpen(); }

// LAN GAME on the multiplayer screen, which is for local players until it is picked
void UpdateOption(X86Context& ctx, uint32_t record, uint32_t page) {
    uint32_t option = FindOption(page);
    bool on = lan::On();
    if (!option || on != g_option_gone) {
        uint32_t text = Put(kOption, on ? " " : "~Y " + game::GameText("LAN and online"));
        if (option) Post(ctx, option, kSetLabel, text);
        if (!option) MakeText(ctx, record, kOptionId, kOptionAt, text, true);
        g_option_gone = on;
        g_option_pointed = false;
    }
    if (!Offered(page)) return;
    if (Pressed(ctx, record, kMenuY)) Open(ctx, record);
}

// ---- online ----

// what the clipboard holds if it is a code, for the one to join by is mostly sent in a chat
std::string CopiedCode() {
    std::string text;
    if (!OpenClipboard(nullptr)) return text;
    if (HANDLE held = GetClipboardData(CF_TEXT)) {
        if (const char* at = static_cast<const char*>(GlobalLock(held))) {
            text.assign(at, strnlen(at, 32));
            GlobalUnlock(held);
        }
    }
    CloseClipboard();
    return online::CleanCode(text).value_or("");
}

void CopyCode(const std::string& code) {
    if (!OpenClipboard(nullptr)) return;
    EmptyClipboard();
    if (HGLOBAL copy = GlobalAlloc(GMEM_MOVEABLE, code.size() + 1)) {
        std::memcpy(GlobalLock(copy), code.c_str(), code.size() + 1);
        GlobalUnlock(copy);
        if (!SetClipboardData(CF_TEXT, copy)) GlobalFree(copy);
    }
    CloseClipboard();
}

void WaitFor(X86Context& ctx, const char* english) {
    g_failed = !lan::On();
    if (g_failed) return Say(ctx, "The network could not be opened.");
    g_joining = true;
    g_joining_since = GetTickCount();
    Say(ctx, english, " ");
}

void GoOn(X86Context& ctx, uint32_t record) {
    g_joining = false;
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, kJoinPage, 0});
}

const char* WhyNot() {
    switch (online::Why()) {
        case online::Problem::NoGame: return "There is no game with that code.";
        case online::Problem::Full: return "That game is full.";
        case online::Problem::OtherVersion: return "The host has another version of the game.";
        default: return "The online server could not be reached.";
    }
}

void UpdateJoining(X86Context& ctx, uint32_t record) {
    constexpr DWORD kAnswersWithin = 20000;  // ms
    bool there = (!lan::Online() || online::Now() == online::State::Ready) && lan::Connected();
    if (there && lan::Hosting()) {
        CopyCode(online::Code());
        return GoOn(ctx, record);
    }
    if (lan::Rules rules; there && lan::HostRules(rules)) {
        if ((rules.pc_map & lan::kOwnMap) && !game::OwnMapsRead()) return;
        if (!game::MissingOf(rules.pc_content).Any() && !LacksOwnMap(rules.pc_map)) return GoOn(ctx, record);
        LOGR("lan: the host's extra content is not here: %X of %X, map %X", game::PcContentHere(), rules.pc_content, rules.pc_map);
        g_joining = false;
        g_failed = true;
        lan::Leave();
        return SayMissing(ctx, rules.pc_content, rules.pc_map);
    }
    bool failed = online::Now() == online::State::Failed;
    if (!failed && GetTickCount() - g_joining_since < kAnswersWithin) return;
    const char* why = failed ? WhyNot() : "The host did not answer.";
    g_joining = false;
    g_failed = true;
    lan::Leave();
    Say(ctx, why);
}

void TypeCode(X86Context& ctx, uint32_t record) {
    g_typing = Typing::Opening;
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, kKeyboardPage, 0});
}

void TitleKeyboard(X86Context& ctx, uint32_t record, const char* english) {
    constexpr uint32_t kTellWidget = 0x72820;  // (player, id, message, a, b)
    constexpr uint32_t kRecords = 0x25F1D0, kRecordSize = 0x1D8;
    uint32_t player = (record - kRecords) / kRecordSize;
    kernel::CallGuest(ctx, kTellWidget, {player, kKeyboardTitle, kSetLabel, Put(kKeyboard, game::GameText(english)), 0});
}

// the keyboard has just come up for a code, or gone
void UpdateTyping(X86Context& ctx, uint32_t record, uint32_t page_id) {
    if (page_id != kKeyboardPage) {
        if (g_typing == Typing::Yes || page_id != game::kLanPage) g_typing = Typing::No;
        return;
    }
    if (g_typing != Typing::Opening) return;
    g_typing = Typing::Yes;
    std::string code = CopiedCode();
    std::memcpy(&G<char>(kTyped), code.c_str(), code.size() + 1);
    TitleKeyboard(ctx, record, "Type the host's code");
}

}  // namespace

// a key of the codename keyboard, cdecl (player, key, id, message, ...): done with a code joins its game
X86_EXTERN_FUNC(__imp__sub_0008CC50);
X86_FUNC(sub_0008CC50) {
    constexpr uint32_t kSub = 0x20, kDoneKey = 0x3EA, kPressed = 0x4B, kAccepted = 0x61, kParent = 0x0C;
    uint32_t key = R32(ctx.esp + 8), message = R32(ctx.esp + 0x10);
    bool done = g_typing == Typing::Yes && (message == kPressed || message == kAccepted) && R32(key + kSub) == kDoneKey;
    if (!done) return __imp__sub_0008CC50(ctx, base);
    const X86Context before = ctx;
    uint32_t record = R32(R32(key + kParent) + kParent);
    const char* typed = &G<char>(kTyped);
    if (auto code = online::CleanCode({typed, strnlen(typed, kTypedSize)})) {
        g_typing = Typing::No;
        kernel::CallGuest(ctx, kRecordMessage, {record, kGoBack, 0, 0});
        lan::Search(false);
        lan::JoinOnline(*code);
        WaitFor(ctx, "Joining...");
    } else {
        TitleKeyboard(ctx, record, "That is not a code");
    }
    ctx = before;
    kernel::Return(ctx, 1, 0);
}

bool game::LanJoining() { return g_joining; }

bool game::LanList(uint32_t widget) { return widget && widget == g_screen.list && R32(widget + kId) == kListId; }
bool game::LanPassed(uint32_t list, int row) { return LanList(list) && (row < 0 || row >= kRows || Passed(row)); }

bool game::LanListBar(uint32_t widget) {
    constexpr uint32_t kListBar = 0x128, kBarSecond = 0x94;  // inside the list, of two widgets
    uint32_t bar = g_screen.list + kListBar;
    return (widget == bar || widget == bar + kBarSecond) && LanList(g_screen.list);
}

bool game::PointAtLanOption(X86Context& ctx, uint32_t page, int x, int y, bool down, bool click) {
    if (!page) return false;
    if (page == g_screen.page && R32(page + kId) == kLanPage) {
        if (!g_joining && PointAtBar(ctx, x, y, down, click)) return true;
        // the arrows beside who can join and the extra content
        bool left = x >= kValueX - kArrow - 4 && x < kValueX + 6, right = x >= kValueX + kValueW - 6 && x < kValueX + kValueW + kArrow + 4;
        auto on = [&](int row) { return y >= RowY(row) && y < RowY(row + 1); };
        if (!click || g_joining || (!on(kHostRow) && !on(kPcRow)) || (!left && !right)) return false;
        int row = on(kHostRow) ? kHostRow : kPcRow;
        if (g_screen.row != row) MoveTo(ctx, row);
        row == kHostRow ? ChangeHostFor(ctx, right) : ChangeExtras(ctx, right);
        return true;
    }
    if (!Offered(page)) return false;
    uint32_t option = FindOption(page);
    if (!option) return false;
    bool over = x >= kOptionAt.x && x < kOptionAt.x + kOptionAt.w && y >= kOptionAt.y && y < kOptionAt.y + kOptionAt.h;
    if (over != g_option_pointed) Colour(ctx, option, over ? kPointedAt : kSand);
    g_option_pointed = over;
    constexpr uint32_t kParent = 0x0C;
    if (over && click) Open(ctx, R32(page + kParent));
    return over;
}

void game::UpdateLanScreen(X86Context& ctx, uint32_t record) {
    if (static bool ruled = false; !std::exchange(ruled, true)) kernel::W32(kGrappleRule, 1);  // as the menus start
    uint32_t page = R32(record + kRecordPage);
    uint32_t id = page ? R32(page + kId) : 0;
    bool up = page && page == g_screen.page && id == kLanPage;
    bool coded = (lan::Hosting() && lan::Online());
    // on each page the match is set up on, and off them once it is not online any more; the lobby has it from lan_lobby.cpp
    g_code_shown |= coded;
    if (g_code_shown && page && !LanMatchOn() && std::ranges::find(kCodeless, id) == std::end(kCodeless)) PutLanNote(ctx, record, page);
    UpdateTyping(ctx, record, id);
    if (g_joining && up) {
        if (int(Post(ctx, g_screen.list, kSelectedRow)) != g_screen.row) Select(ctx, g_screen.row);  // the mouse went over another
        return UpdateJoining(ctx, record);
    }
    if (lan::On() && (up || g_joining)) lan::Leave();  // back from its match's pages or from waiting for one
    g_joining = false;
    lan::Search(up);
    if (up) game::LookAtOwnMaps();
    if (id == kJoinPage) UpdateOption(ctx, record, page);
    if (!up) return;
    if (int row = int(Post(ctx, g_screen.list, kSelectedRow)); row != g_screen.row && row >= 0 && row < kRows) MoveTo(ctx, row);
    if (g_screen.row == kHostRow || g_screen.row == kPcRow) {
        auto change = g_screen.row == kHostRow ? ChangeHostFor : ChangeExtras;
        if (Pressed(ctx, record, kMenuLeft)) change(ctx, false);
        if (Pressed(ctx, record, kMenuRight)) change(ctx, true);
    }
    std::vector<lan::Game> games = lan::Games();
    std::ranges::stable_partition(games, [](const lan::Game& g) { return !IsFull(g); });
    if (!Same(games, g_screen.games)) TakeGames(ctx, std::move(games));
}

void game::PickLanGame(X86Context& ctx, uint32_t page, uint32_t widget) {
    Screen& s = g_screen;
    if (page != s.page || widget != s.list || R32(page + kId) != kLanPage || g_joining) return;
    constexpr uint32_t kParent = 0x0C;
    uint32_t record = R32(page + kParent);
    int row = int(Post(ctx, s.list, kSelectedRow));
    if (row != s.row || Passed(row)) return;
    g_failed = false;
    if (row == kPcRow) return ChangeExtras(ctx, true);
    if (row == kHideRow) {
        Opt().hide_address = !Opt().hide_address;
        app::Save();
        ShowSettings(ctx);
        return Describe(ctx);
    }
    if (const lan::Game* found = GameAt(row)) {
        const lan::Game g = *found;
        g_failed = IsFull(g) || !CanPlay(g);
        if (!CanPlay(g)) return SayMissing(ctx, g.about.pc_content, g.about.pc_map);
        if (IsFull(g)) return Say(ctx, "That game is full.", " ");
        lan::Search(false);
        g.code.empty() ? lan::Join(g.ip, g.port) : lan::JoinOnline(g.code);
        return WaitFor(ctx, "Joining...");
    }
    lan::Search(false);
    if (row == kCodeRow) return TypeCode(ctx, record);
    HostFor who = HostFor(Opt().host_for);
    if (who != HostFor::Network) {
        lan::HostOnline(who == HostFor::Everyone);
        return WaitFor(ctx, "Opening an online game...");
    }
    lan::Host();
    if (!lan::On()) return WaitFor(ctx, " ");
    GoOn(ctx, record);
}
