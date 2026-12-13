// Made as cheats_screen.cpp makes its page: a list whose first rows host a match and join one by its code, and whose
// others are the games found on the network, looked for while the page is up. A row starts the session and goes on to the
// game's own page for joining. A code is typed on the game's codename keyboard.
#include "game/lan_screen.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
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
#include "game/lan_lobby.h"
#include "game/menu_images.h"
#include "game/menu_widgets.h"
#include "game/pc_content.h"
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
enum Action : uint32_t { kHostHere, kHostOnline, kJoinByCode, kHideAddress, kPcContent, kActions };  // the first rows
constexpr size_t kMostGames = 4;
constexpr char kLessLag[] = "If you trust who you play with, turn it off to play much better.";
constexpr char kAbout[] = "Arena and Team Arena are the modes made for this.";
constexpr Place kListAt = {50, 84, 540, 232, 25};

// on the multiplayer screen, under the four places
constexpr uint32_t kOptionId = 0x10000A41;
constexpr Place kOptionAt = {220, 388, 200, 21, 26};
constexpr uint32_t kPointedAt = 0x7F7F7FFF;

// the codename keyboard (name_entry.cpp): its page, its title and what is typed there
constexpr uint32_t kKeyboardPage = 0x40000020;
constexpr uint32_t kKeyboardTitle = 0x10000242;
constexpr uint32_t kTyped = 0x245200, kTypedSize = 9;

constexpr uint32_t kTextSize = 160;
enum Slot { kKeyboard, kOption, kTitle, kSubtitle, kLegend, kStatus, kHow, kCell, kSlots };

struct Screen {
    uint32_t page = 0;
    uint32_t list = 0;
    uint32_t status = 0, how = 0;  // the lines under the list
    std::vector<lan::Game> games;  // by row, after the actions
};
Screen g_screen;
bool g_joining = false;     // an online match is being opened or joined, the page waits for it
DWORD g_joining_since = 0;  // ms
uint32_t g_row = 0;         // the one selected
bool g_failed = false;      // the page says why it did not work, until something else is picked
bool g_code_shown = false;  // on the page where players join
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
    text(kTitle, {50, 34, 376, 17, 26}, game::GameText("LAN and online"), false);
    text(kSubtitle, {50, 51, 376, 17, 26}, game::GameText("Play with other PCs."), false);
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
    s.how = text(kHow, {50, 352, 540, 34, 26}, game::GameText(kAbout), true);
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

void ShowHiding(X86Context& ctx) {
    Row(ctx, kHideAddress, game::GameText("Hide my IP address"), game::GameText(game::Opt().hide_address ? "ON" : "OFF"), " ");
}

void ShowPcContent(X86Context& ctx) {
    const char* state = !(game::PcContentHere() & ~game::kFamasToo) ? "Not installed" : game::Opt().host_pc_content ? "ON" : "OFF";
    Row(ctx, kPcContent, game::GameText("PC content when I host"), game::GameText(state), " ");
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
    for (size_t row = 0; row < kActions + kMostGames; row++) Post(ctx, s.list, kAddRow);
    Row(ctx, kHostHere, game::GameText("Host on this network"), " ", " ");
    Row(ctx, kHostOnline, game::GameText("Host online"), " ", " ");
    Row(ctx, kJoinByCode, game::GameText("Join with a code"), " ", " ");
    ShowHiding(ctx);
    ShowPcContent(ctx);
}

void Say(X86Context& ctx, const char* english, const char* more = kAbout) {
    Post(ctx, g_screen.status, kSetLabel, Put(kStatus, game::GameText(english)));
    Post(ctx, g_screen.how, kSetLabel, Put(kHow, game::GameText(more)));
}

void SayHiding(X86Context& ctx) {
    if (game::Opt().hide_address) return Say(ctx, "Other players do not see your IP address, but this can add lag.", kLessLag);
    Say(ctx, "Players with the same setting see your IP address.", "Less lag if they have it off too. Play with people you trust.");
}

// the rows stay as they are made: a list on screen that is cleared leaves its selected row behind
void Fill(X86Context& ctx) {
    Screen& s = g_screen;
    for (size_t i = 0; i < kMostGames; i++) {
        uint32_t row = kActions + uint32_t(i);
        if (i >= s.games.size()) {
            Row(ctx, row, " ", " ", " ");
            continue;
        }
        const lan::Game& game = s.games[i];
        Row(ctx, row, game::GameText("Join") + " " + game.host, game.map,
            std::to_string(game.players) + " " + game::GameText(game.players == 1 ? "player" : "players"));
    }
    if (!g_failed && g_row != kHideAddress) Say(ctx, s.games.empty() ? "Looking for games on this network..." : "Choose a game to join it.");
}

void Open(X86Context& ctx, uint32_t record) {
    game::LoadMenuImages(ctx, {kLogo, kCorner});
    uint32_t page = Find(record);
    if (!page || page != g_screen.page) {
        if (!Build(ctx, record)) return;
        MakeRows(ctx);
    }
    g_screen.games.clear();
    g_failed = false;
    g_row = 0;
    Fill(ctx);
    Post(ctx, g_screen.list, kSelectRow, 0);
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, game::kLanPage, 0});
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
    constexpr uint32_t kRecordPort = 0x1CC;   // u16
    constexpr uint32_t kReadAction = 0x72E20;  // (port, action, state bits)
    constexpr uint32_t kMenuY = 32, kPressedNow = 4;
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
    if (kernel::CallGuest(ctx, kReadAction, {G<uint16_t>(record + kRecordPort), kMenuY, kPressedNow}) & 0xFFFF) {
        Open(ctx, record);
    }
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
    if (!lan::On()) return Say(ctx, "The network could not be opened.");
    g_joining = true;
    g_joining_since = GetTickCount();
    Say(ctx, english);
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
        if (!(rules.pc_content & ~game::PcContentHere())) return GoOn(ctx, record);
        LOGR("lan: the host's PC content is not here: %X of %X", game::PcContentHere(), rules.pc_content);
        g_joining = false;
        g_failed = true;
        lan::Leave();
        return Say(ctx, "This game uses content from the PC version that is not installed here.",
                   "To join, install it, or ask the host to turn PC content off.");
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

bool game::PointAtLanOption(X86Context& ctx, uint32_t page, int x, int y, bool click) {
    if (!page || !Offered(page)) return false;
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
    uint32_t page = R32(record + kRecordPage);
    uint32_t id = page ? R32(page + kId) : 0;
    bool up = page && page == g_screen.page && id == kLanPage;
    bool coded = lan::Hosting() && lan::Online();
    if (id == kJoinPage && (coded || g_code_shown)) {
        PutLanNote(ctx, record, page);
        g_code_shown = coded;
    }
    UpdateTyping(ctx, record, id);
    if (g_joining && up) return UpdateJoining(ctx, record);
    if (lan::On() && (up || g_joining)) lan::Leave();  // back from its match's pages or from waiting for one
    g_joining = false;
    lan::Search(up);
    if (id == kJoinPage) UpdateOption(ctx, record, page);
    if (!up) return;
    if (uint32_t row = Post(ctx, g_screen.list, kSelectedRow); row != g_row) {
        bool hiding = std::exchange(g_row, row) == kHideAddress;
        if (row == kHideAddress) SayHiding(ctx);
        else if (hiding) Fill(ctx);
    }
    std::vector<lan::Game> games = lan::Games();
    if (games.size() > kMostGames) games.resize(kMostGames);
    if (Same(games, g_screen.games)) return;
    g_screen.games = std::move(games);
    Fill(ctx);
}

void game::PickLanGame(X86Context& ctx, uint32_t page, uint32_t widget) {
    Screen& s = g_screen;
    if (page != s.page || widget != s.list || R32(page + kId) != kLanPage || g_joining) return;
    uint32_t row = Post(ctx, s.list, kSelectedRow);
    if (row >= kActions + s.games.size()) return;
    constexpr uint32_t kParent = 0x0C;
    uint32_t record = R32(page + kParent);
    g_failed = false;
    if (row == kHideAddress) {
        bool& hide = game::Opt().hide_address;
        hide = !hide;
        app::Save();
        ShowHiding(ctx);
        return SayHiding(ctx);
    }
    if (row == kPcContent) {
        bool& on = game::Opt().host_pc_content;
        g_failed = true;
        if (!game::PcContentHere()) return Say(ctx, "There is no content from the PC version on this PC.");
        on = !on;
        app::Save();
        ShowPcContent(ctx);
        return on ? Say(ctx, "Your games have the PC version's maps, characters and guns.", "Only players who have them too can join.")
                  : Say(ctx, "Your games leave out the PC version's maps, characters and guns.", "Everyone can join.");
    }
    lan::Search(false);
    if (row == kJoinByCode) return TypeCode(ctx, record);
    if (row == kHostOnline) {
        lan::HostOnline();
        return WaitFor(ctx, "Opening an online game...");
    }
    if (row != kHostHere) {
        lan::Join(s.games[row - kActions].ip, s.games[row - kActions].port);
        return WaitFor(ctx, "Joining...");
    }
    lan::Host();
    if (!lan::On()) return Say(ctx, "The network could not be opened.");
    GoOn(ctx, record);
}
