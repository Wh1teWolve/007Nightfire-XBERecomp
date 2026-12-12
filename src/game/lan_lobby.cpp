#include "game/lan_lobby.h"

#include <windows.h>

#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "common/lan.h"
#include "common/online.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/lan_match.h"
#include "game/lan_screen.h"
#include "game/menu_widgets.h"
#include "game/weapon_sets.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kMainMenu = 0x40000002, kModePage = 0x4000001A, kCharacterPage = 0x40000051;
constexpr uint32_t kOptionsPage = 0x40000012, kLobbyPage = 0x40000049;

// menu records, one a player
constexpr uint32_t kRecords = 0x25F1D0, kRecordSize = 0x1D8, kRecordCount = 4;
constexpr uint32_t kRecordPage = 0x1BC;  // the page shown
constexpr uint32_t kId = 0x18;
constexpr uint32_t kTellRecord = 0x92C40;  // (record, message, a, b)
constexpr uint32_t kShowPage = 0x44;
// a page's messages
constexpr uint32_t kPressed = 0x4B, kOpened = 0x4C, kUpdate = 0x50;
constexpr uint32_t kAsk = 0x75FB0;         // (player, text, value, with a choice, alternate choice)
constexpr uint32_t kTakeAnswer = 0x761A0;  // (0): 0 while none

constexpr uint32_t kOptions = 0x26003C, kTeams = 0x20000000;
constexpr uint32_t kHumans = 0x260044;
constexpr uint32_t kJoined = 0x245240, kJoinSize = 0x10;
constexpr uint32_t kPorts = 4;
constexpr uint32_t kNames = 0x25FE38, kSlotSize = 0x30, kNameSize = 16;

// the page's two lists of people, the first team's and the other's: their columns, four rows each, and the rows in use
struct List {
    uint32_t name, face, score, used;
};
constexpr List kLists[2] = {{0x10000237, 0x10000235, 0x10000238, 0x25E95B}, {0x10000239, 0x10000236, 0x1000023A, 0x25E95A}};
constexpr uint32_t kListRows = 4;
constexpr uint32_t kTellRow = 0x728F0;  // (player, id, row, message, a, b)
constexpr uint32_t kSetText = 0x18, kSetPicture = 0x24, kSetState = 0x2B;
constexpr uint32_t kShown = 2;

constexpr DWORD kLostFor = 5000, kAwayFor = 500;  // ms

uint32_t g_player = 0, g_page = 0;  // the lobby's, as it was opened
std::string g_shown;                // what it shows, to fill it again when that changes
bool g_refill = false;
bool g_told = false;       // a message is up
uint32_t g_played = 0;     // the host's match last started here
DWORD g_connected = 0;     // when the host was last there
DWORD g_there = 0;         // and when a page of the session was last shown

uint32_t Text(const std::string& english) {
    static std::map<std::string, uint32_t> texts;
    uint32_t& at = texts[english];
    if (at) return at;
    std::string text = game::GameText(english);
    at = mem::AllocSystem(uint32_t(text.size()) + 1);
    std::memcpy(&G<char>(at), text.c_str(), text.size() + 1);
    return at;
}

bool Teams() { return R32(kOptions) & kTeams; }

uint32_t ShownPage(uint32_t record) {
    uint32_t page = R32(record + kRecordPage);
    return page ? R32(page + kId) : 0;
}

bool InLobby() { return g_page && ShownPage(kRecords + g_player * kRecordSize) == kLobbyPage; }

void Tell(X86Context& ctx, const char* english) {
    g_told = true;
    kernel::CallGuest(ctx, kAsk, {g_player, Text(english), 0, 0, 0});
}

std::string Shown() {
    std::string all;
    for (const lan::Player& p : lan::Players()) all.append(reinterpret_cast<const char*>(&p), sizeof p);
    lan::Rules rules;
    if (lan::Guest() && lan::HostRules(rules)) all.append(reinterpret_cast<const char*>(&rules), sizeof rules);
    return all;
}

void NameOwn(const std::vector<lan::Player>& players) {
    uint8_t local = 0;
    for (uint32_t port = 0; port < kPorts; port++) {
        if (!G<uint8_t>(kJoined + port * kJoinSize)) continue;
        for (const lan::Player& p : players) {
            if (lan::Key(p) != lan::Key(lan::Me(), local)) continue;
            std::memcpy(&G<char>(kNames + port * kSlotSize), p.name, kNameSize);
        }
        local++;
    }
}

void AddRow(X86Context& ctx, const lan::Player& p) {
    constexpr uint32_t kRow = 0x7CF70, kCharacters = 0x17CB98, kCharacterCount = 0x1D, kSecondHeader = 0x1000023E;
    constexpr uint32_t kTellWidget = 0x72820;  // (player, id, message, a, b)
    static const uint32_t names = mem::AllocSystem(lan::kMostPlayers * kNameSize);
    static uint32_t next = 0;
    size_t list = Teams() ? p.team != 1 : G<uint8_t>(kLists[0].used) >= kListRows;
    uint32_t row = G<uint8_t>(kLists[list].used);
    if (row >= kListRows) return;
    G<uint8_t>(kLists[list].used) = uint8_t(row + 1);
    uint32_t name = names + next++ % lan::kMostPlayers * kNameSize;
    std::memcpy(&G<char>(name), p.name, kNameSize);
    auto tell = [&](uint32_t id, uint32_t message, uint32_t a) {
        kernel::CallGuest(ctx, kTellRow, {g_player, id, row, message, a, 0});
    };
    uint32_t character = kernel::CallGuest(ctx, kRow, {kCharacters, p.character, kCharacterCount});
    for (uint32_t id : {kLists[list].name, kLists[list].score, kLists[list].face}) tell(id, kSetState, kShown);
    tell(kLists[list].name, kSetText, name);
    tell(kLists[list].score, kSetText, Text("+0"));
    if (character) tell(kLists[list].face, kSetPicture, R32(character));
    if (list && !Teams()) kernel::CallGuest(ctx, kTellWidget, {g_player, kSecondHeader, kSetState, kShown, 0});
}

// the page says who plays here; the others' people go under them, the host's computer players where its bots go
void Fill(X86Context& ctx, uint8_t* base, void (*page)(X86Context&, uint8_t*)) {
    std::vector<lan::Player> players = lan::Players();
    const X86Context before = ctx;
    lan::Rules rules;
    if (lan::Guest() && lan::HostRules(rules)) {
        if (!game::TakeLanRules(rules) && !g_told) Tell(ctx, "The host's map is not installed on this PC.");
        game::ShowLanBots(players);
    }
    ctx = before;
    g_shown = Shown();
    NameOwn(players);
    page(ctx, base);
    const X86Context after = ctx;
    constexpr uint8_t kFirstComputer = 4;
    for (const lan::Player& p : players)
        if (p.peer != lan::Me() && p.local < kFirstComputer) AddRow(ctx, p);
    ctx = after;
}

const char* WhyNot() {
    size_t everyone = 0, first = 0;
    for (const lan::Player& p : lan::Players()) {
        everyone++;
        first += p.team == 1;
    }
    if (everyone < 2) return "Waiting for another player to join.";
    return Teams() && (!first || first == everyone) ? "Both teams need a player." : nullptr;
}

bool StartAsHost(X86Context& ctx) {
    if (const char* why = WhyNot()) {
        Tell(ctx, why);
        return false;
    }
    lan::Rules rules = game::LanRules();
    rules.weapons = game::PickMatchWeapons(ctx);
    lan::StartMatch(rules);
    game::SetUpLanMatch(lan::LastMatch());
    return true;
}

// the host has started a match with us in it
bool StartAsGuest() {
    lan::Match match = lan::LastMatch();
    bool with_us = false;
    for (const lan::Player& p : match.players) with_us |= p.peer == lan::Me();
    if (match.number == g_played || !with_us) return false;
    g_played = match.number;
    if (!game::TakeLanRules(match.rules)) return false;
    game::SetUpLanMatch(match);
    return true;
}

// the host's, for the others to join by
uint32_t CodeNote() {
    constexpr uint32_t kSize = 64;
    static const uint32_t at = mem::AllocSystem(kSize);
    std::string note = lan::Hosting() && lan::Online() ? game::GameText("Code:") + " " + online::Code() : " ";
    std::snprintf(&G<char>(at), kSize, "%s", note.c_str());
    return at;
}

void ToMainMenu(X86Context& ctx) {
    const X86Context before = ctx;
    kernel::CallGuest(ctx, kTellRecord, {kRecords + g_player * kRecordSize, kShowPage, kMainMenu, 0});
    ctx = before;
}

// the session ends on the pages it is begun from
bool Away() {
    bool away = true;
    for (uint32_t i = 0; i < kRecordCount; i++) {
        uint32_t id = ShownPage(kRecords + i * kRecordSize);
        away &= !id || id == kMainMenu || id == game::kLanPage;
    }
    if (!away) g_there = GetTickCount();
    return GetTickCount() - g_there > kAwayFor;
}

}  // namespace

// a guest's A starts nothing, as the lobby says it does
void game::PutLanNote(X86Context& ctx, uint32_t record, uint32_t page) {
    using namespace game::widgets;
    constexpr uint32_t kNoteId = 0x10000A50, kPageWidgets = 0x94, kPageLink = 0xA0;
    constexpr Place kNoteAt = {50, 419, 185, 21, 26};  // left of the buttons
    uint32_t widget = R32(page + kPageWidgets);
    if (widget) widget -= R32(page + kPageLink) * 4;
    while (widget && R32(widget + kId) != kNoteId) widget = R32(widget);
    uint32_t note = lan::Guest() && R32(page + kId) == kLobbyPage ? Text("Waiting for the host...") : CodeNote();
    if (widget) {
        Post(ctx, widget, kSetLabel, note);
    } else {
        MakeText(ctx, record, kNoteId, kNoteAt, note, false);
    }
}

void game::LanLobby(X86Context& ctx, uint8_t* base, void (*page)(X86Context&, uint8_t*)) {
    if (!lan::On()) return page(ctx, base);
    uint32_t message = R32(ctx.esp + 0x10);
    const X86Context before = ctx;
    if (message == kOpened) {
        g_refill = true;  // once it is shown
        g_player = R32(ctx.esp + 4) & 0xFF;
        g_page = R32(ctx.esp + 8);
        return Fill(ctx, base, page);
    }
    if (message == kUpdate) {
        if (g_told && kernel::CallGuest(ctx, kTakeAnswer, {0})) g_told = false;
        ctx = before;
        g_refill |= Shown() != g_shown;
        if (lan::Guest() && StartAsGuest()) W32(ctx.esp + 0x10, kPressed);
    }
    if (message == kPressed && lan::Guest()) return kernel::Return(ctx, 1, 0);
    if (message == kPressed) {
        bool starts = StartAsHost(ctx);
        ctx = before;
        if (!starts) return kernel::Return(ctx, 1, 0);
    }
    page(ctx, base);
}

void game::LanLobbyFrame(X86Context& ctx) {
    if (!lan::On()) {
        g_page = 0;
        g_played = 0;
        g_connected = 0;
        g_there = GetTickCount();
        return;
    }
    if (LanMatchOn()) return;
    if (LanJoining()) {
        g_there = GetTickCount();
        return;
    }
    if (Away()) return lan::Leave();
    DWORD now = GetTickCount();
    if (lan::Connected() || !g_connected) g_connected = now;
    if (now - g_connected > kLostFor) {
        LOGR("lan: the host is gone");
        lan::Leave();
        return ToMainMenu(ctx);
    }
    if (!g_refill || !InLobby()) return;
    g_refill = false;
    const X86Context before = ctx;
    PutLanNote(ctx, kRecords + g_player * kRecordSize, g_page);
    kernel::CallGuest(ctx, 0x891E0, {g_player, g_page, kLobbyPage, kOpened, 0, 0});
    ctx = before;
}

uint32_t game::LanPage(uint32_t id) {
    if (!lan::Guest()) return id;
    lan::Rules rules;
    if (id == kModePage && lan::HostRules(rules)) TakeLanRules(rules);  // that page asks for a team too, if there are
    return id == kModePage ? kCharacterPage : id == kOptionsPage ? kLobbyPage : id;
}

// the results' page after a match, cdecl (player, page, id, message, a, b). Its Y plays the match again at once, which
// for a session is the lobby's to start.
X86_EXTERN_FUNC(__imp__sub_0008BDD0);
X86_FUNC(sub_0008BDD0) {
    constexpr uint32_t kAgain = 0x5D, kForgetBack = 1;
    constexpr uint32_t kLeaveResults = 0x7EB30;
    if (!lan::On() || R32(ctx.esp + 0x10) != kAgain) return __imp__sub_0008BDD0(ctx, base);
    uint32_t record = kRecords + (R32(ctx.esp + 4) & 0xFF) * kRecordSize;
    const X86Context before = ctx;
    kernel::CallGuest(ctx, kLeaveResults, {});
    kernel::CallGuest(ctx, kTellRecord, {record, kShowPage, kLobbyPage, kForgetBack});
    ctx = before;
    kernel::Return(ctx, 1, 0);
}

// the options page before it, cdecl (player, page, id, message, a, b). Its A wants enough players and both teams, which
// are still to come here: the lobby asks for them.
X86_EXTERN_FUNC(__imp__sub_00088EA0);
X86_FUNC(sub_00088EA0) {
    if (!lan::Hosting() || R32(ctx.esp + 0x10) != kPressed) return __imp__sub_00088EA0(ctx, base);
    constexpr uint32_t kCountBots = 0x75DD0;                      // puts those set up together
    constexpr uint32_t kTell = 0x72630, kAskRow = 0x40;           // (widget, message, a, b)
    uint32_t record = kRecords + (R32(ctx.esp + 4) & 0xFF) * kRecordSize;
    const X86Context before = ctx;
    bool goes_on = !(kernel::CallGuest(ctx, kTell, {R32(ctx.esp + 8), kAskRow, 0, 0}) & 0xFF);  // the first row
    ctx = before;
    if (!goes_on) return __imp__sub_00088EA0(ctx, base);
    kernel::CallGuest(ctx, kCountBots, {});
    uint32_t humans = 0;
    for (uint32_t port = 0; port < kPorts; port++) humans += G<uint8_t>(kJoined + port * kJoinSize) != 0;
    W32(kHumans, humans);
    kernel::CallGuest(ctx, kTellRecord, {record, kShowPage, kLobbyPage, 0});
    ctx = before;
    kernel::Return(ctx, 1, 0);
}
