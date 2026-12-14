#include "game/lan_lobby.h"

#include <windows.h>

#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "common/lan.h"
#include "common/match_slots.h"
#include "common/online.h"
#include "common/translations.h"
#include "common/ui_atlas.h"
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
constexpr uint32_t kHumans = 0x260044, kTimeLimit = 0x260038, kNoLimit = 0xFFFFFFFF, kMinute = 60;
constexpr uint32_t kJoined = 0x245240, kJoinSize = 0x10;
constexpr uint32_t kPorts = 4;
constexpr uint32_t kNames = match_slots::kRecords, kSlotSize = match_slots::kSize, kNameSize = 16;

constexpr DWORD kLostFor = 5000, kAwayFor = 500;  // ms

uint32_t g_player = 0, g_page = 0;  // the lobby's, as it was opened
std::string g_shown;                // what it shows, to fill it again when that changes
bool g_refill = false;
bool g_told = false;       // a message is up
uint32_t g_played = 0;     // the host's match last started here
DWORD g_connected = 0;     // when the host was last there
uint32_t g_minutes = 0;    // the time limit of the match last started, until it is put back
DWORD g_there = 0;         // and when a page of the session was last shown

// The lobby's A turns the time limit's minutes into seconds, which the results' page needs to play again. The menus take
// them for minutes: the match after ran sixty times as long.
void PutMinutesBack() {
    uint32_t minutes = std::exchange(g_minutes, 0);
    if (minutes && R32(kTimeLimit) == minutes * kMinute) W32(kTimeLimit, minutes);
}

void Press(X86Context& ctx, uint8_t* base, void (*page)(X86Context&, uint8_t*)) {
    uint32_t minutes = R32(kTimeLimit);
    page(ctx, base);
    if (minutes != kNoLimit && R32(kTimeLimit) == minutes * kMinute) g_minutes = minutes;
}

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

// the page is the game's for who plays here; everyone is listed over it (LanLobbyBoard)
void Fill(X86Context& ctx, uint8_t* base, void (*page)(X86Context&, uint8_t*)) {
    std::vector<lan::Player> players = lan::Players();
    const X86Context before = ctx;
    lan::Rules rules;
    if (lan::Guest() && lan::HostRules(rules)) {
        bool taken = game::TakeLanRules(rules);  // nor is it before the host has chosen a map
        if (!taken && rules.pc_map && !g_told) Tell(ctx, "You are missing the PC maps. Add the PC version's files to play them.");
        game::ShowLanBots(players);
    }
    ctx = before;
    g_shown = Shown();
    NameOwn(players);
    page(ctx, base);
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

std::optional<scoreboard::Board> game::LanLobbyBoard() {
    if (!lan::On() || g_told || !InLobby()) return {};
    scoreboard::Board board;
    board.lobby = true;
    board.teams = Teams();
    for (bool bots : {false, true}) {
        for (const lan::Player& p : lan::Players()) {
            if ((p.local >= match_slots::kPeople) != bots) continue;
            scoreboard::Row row;
            row.name = ui::Utf8({p.name, strnlen(p.name, sizeof p.name)});
            row.character = p.character;
            row.team = p.team == 1;
            row.bot = bots;
            row.own = !bots && p.peer == lan::Me();
            board.rows.push_back(std::move(row));
        }
    }
    return board;
}

void game::LanLobby(X86Context& ctx, uint8_t* base, void (*page)(X86Context&, uint8_t*)) {
    uint32_t message = R32(ctx.esp + 0x10);
    if (message == kOpened) PutMinutesBack();
    if (!lan::On()) return message == kPressed ? Press(ctx, base, page) : page(ctx, base);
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
    if (R32(ctx.esp + 0x10) == kPressed) return Press(ctx, base, page);
    page(ctx, base);
}

void game::LanLobbyFrame(X86Context& ctx) {
    for (uint32_t i = 0; g_minutes && i < kRecordCount; i++) {
        uint32_t page = R32(kRecords + i * kRecordSize + kRecordPage);
        if (page && (R32(page + kId) == kModePage || R32(page + kId) == kOptionsPage)) PutMinutesBack();
    }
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
