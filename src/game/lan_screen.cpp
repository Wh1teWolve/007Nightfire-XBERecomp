// Made as cheats_screen.cpp makes its page: a list whose first row hosts and whose others are the games found, looked
// for while the page is up. A row starts the session and goes on to the game's own page for joining.
#include "game/lan_screen.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "common/lan.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/menu_images.h"
#include "game/menu_widgets.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using namespace game::widgets;

constexpr uint32_t kJoinPage = 0x40000019;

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
constexpr uint32_t kQuietly = 0x19;  // not to go back from, and no page told
// the list's, as options_menu.cpp has them
constexpr uint32_t kAddRow = 0x10;
constexpr uint32_t kSetCell = 0x19;
constexpr uint32_t kAddColumn = 0x0E;
constexpr uint32_t kColumnWidth = 0x28;
constexpr uint32_t kRowHeight = 0x75;
constexpr uint32_t kSelectRow = 0x1D;
constexpr uint32_t kSelectedRow = 0x34;
constexpr uint32_t kListWraps = 0x569;
constexpr uint32_t kListRowHeight = 0x530;  // float

constexpr uint32_t kListId = 0x10000A40;
constexpr uint32_t kShade = 0xB0000000;  // ARGB, behind the list
constexpr uint32_t kLogo = 0x0300016D;
constexpr uint32_t kCorner = 0x0300014C;

// layout, 640x480
constexpr int kRowTall = 24;
constexpr size_t kMostGames = 8;
constexpr Place kListAt = {50, 84, 540, 232, 25};

constexpr uint32_t kTextSize = 160;
enum Slot { kTitle, kSubtitle, kLegend, kStatus, kHow, kCell, kSlots };

struct Screen {
    uint32_t page = 0;
    uint32_t list = 0;
    uint32_t status = 0;
    std::vector<lan::Game> games;  // by row, from the second
};
Screen g_screen;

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

// the list's own panel is light, which its text is hard to read on
void MakeShade(X86Context& ctx, uint32_t record) {
    constexpr int kSide = 8;
    static const game::KeyPicture shade = game::MakePicture(kSide, kSide, std::vector<uint32_t>(kSide * kSide, kShade));
    Place behind = kListAt;
    behind.z = 40;
    MakeImage(ctx, record, kPlainId, behind, &shade);
}

bool Build(X86Context& ctx, uint32_t record) {
    uint32_t from = R32(R32(record + kRecordPage) + kId);
    uint32_t page = kernel::CallGuest(ctx, kRecordMessage, {record, kMakePage, game::kLanPage, 0});
    if (!page) return false;
    kernel::W32(page + kPageMovie, kSubPageMovie);
    Finish(ctx, record, Make(ctx, record, game::kLanPage, kRegion, {0, 0, 640, 480, 0}, 0));
    Screen s;
    s.page = page;
    auto text = [&](Slot slot, Place at, const std::string& what, bool centered) {
        return MakeText(ctx, record, kPlainId, at, Put(slot, what), centered);
    };
    text(kTitle, {50, 34, 376, 17, 26}, game::GameText("LAN Game"), false);
    text(kSubtitle, {50, 51, 376, 17, 26}, game::GameText("Play with others on your local network."), false);
    text(kLegend, {50, 419, 540, 21, 26},
         "~V " + game::GameText("Scroll") + "  ~A " + game::GameText("Select") + "  ~B " + game::GameText("Back"), true);
    MakeImage(ctx, record, kPlainId, {434, 34, 156, 43, 26}, game::MenuImage(kLogo));
    MakeImage(ctx, record, kPlainId, {0x181, 0xE2, 255, 255, 45}, game::MenuImage(kCorner));
    MakeShade(ctx, record);
    s.list = Make(ctx, record, kListId, kList, kListAt, 3, 1);
    Post(ctx, s.list, kColumnWidth, 0, 100);
    Colour(ctx, s.list, kSand);
    Post(ctx, s.list, kSetFlags, kSelectable);
    Finish(ctx, record, s.list);
    s.status = text(kStatus, {50, 328, 540, 17, 26}, " ", true);
    text(kHow, {50, 352, 540, 34, 26}, game::GameText("Arena and Team Arena are the modes made for this."), true);
    kernel::W32(page + kPageNav, 2);
    kernel::W32(page + kPageFocus, s.list);
    g_screen = std::move(s);
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, from, kQuietly});
    return true;
}

bool Same(const std::vector<lan::Game>& a, const std::vector<lan::Game>& b) {
    return std::ranges::equal(a, b, [](const lan::Game& x, const lan::Game& y) {
        return x.host == y.host && x.map == y.map && x.players == y.players && x.ip == y.ip && x.port == y.port;
    });
}

void Row(X86Context& ctx, uint32_t row, const std::string& name, const std::string& map, const std::string& players) {
    uint32_t list = g_screen.list, column = 0;
    for (const std::string& cell : {name, map, players}) Post(ctx, list, kSetCell, row << 16 | column++, Put(kCell, cell));
}

void MakeRows(X86Context& ctx) {
    Screen& s = g_screen;
    G<uint8_t>(s.list + kListWraps) = 0;
    Post(ctx, s.list, kRowHeight, 100);
    float line = G<float>(s.list + kListRowHeight);
    if (line > 0) Post(ctx, s.list, kRowHeight, uint32_t(float(kRowTall) / line * 100.0f + 0.5f));
    Post(ctx, s.list, kColumnWidth, 0, 45);
    Post(ctx, s.list, kAddColumn, 37, 0);
    Post(ctx, s.list, kAddColumn, 16, 2);
    for (size_t row = 0; row <= kMostGames; row++) Post(ctx, s.list, kAddRow);
    Row(ctx, 0, game::GameText("Host a game"), " ", " ");
}

// the rows stay as they are made: a list on screen that is cleared leaves its selected row behind
void Fill(X86Context& ctx) {
    Screen& s = g_screen;
    for (size_t i = 0; i < kMostGames; i++) {
        uint32_t row = uint32_t(i + 1);
        if (i >= s.games.size()) {
            Row(ctx, row, " ", " ", " ");
            continue;
        }
        const lan::Game& game = s.games[i];
        Row(ctx, row, game::GameText("Join") + " " + game.host, game.map,
            std::to_string(game.players) + " " + game::GameText(game.players == 1 ? "player" : "players"));
    }
    Post(ctx, s.status, kSetLabel,
         Put(kStatus, game::GameText(s.games.empty() ? "Looking for games..." : "Choose a game to join it.")));
}

}  // namespace

void game::OpenLanScreen(X86Context& ctx, uint32_t record) {
    LoadMenuImages(ctx, {kLogo, kCorner});
    uint32_t page = Find(record);
    if (!page || page != g_screen.page) {
        if (!Build(ctx, record)) return;
        MakeRows(ctx);
    }
    g_screen.games.clear();
    Fill(ctx);
    Post(ctx, g_screen.list, kSelectRow, 0);
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, kLanPage, 0});
}

void game::UpdateLanScreen(X86Context& ctx, uint32_t record) {
    uint32_t page = R32(record + kRecordPage);
    bool up = page && page == g_screen.page && R32(page + kId) == kLanPage;
    lan::Search(up);
    if (!up) return;
    std::vector<lan::Game> games = lan::Games();
    if (games.size() > kMostGames) games.resize(kMostGames);
    if (Same(games, g_screen.games)) return;
    g_screen.games = std::move(games);
    Fill(ctx);
}

void game::PickLanGame(X86Context& ctx, uint32_t page, uint32_t widget) {
    Screen& s = g_screen;
    if (page != s.page || widget != s.list || R32(page + kId) != kLanPage) return;
    uint32_t row = Post(ctx, s.list, kSelectedRow);
    if (row > s.games.size()) return;
    lan::Search(false);
    if (row) {
        lan::Join(s.games[row - 1].ip, s.games[row - 1].port);
    } else {
        lan::Host();
    }
    if (!lan::On()) {
        Post(ctx, s.status, kSetLabel, Put(kStatus, GameText("The network could not be opened.")));
        return;
    }
    constexpr uint32_t kParent = 0x0C;
    kernel::CallGuest(ctx, kRecordMessage, {R32(page + kParent), kShowPage, kJoinPage, 0});
}
